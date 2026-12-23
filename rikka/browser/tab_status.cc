#include "rikka/browser/tab_status.h"

#include <algorithm>
#include <string_view>

#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/media/webrtc/media_capture_devices_dispatcher.h"
#include "chrome/browser/ssl/chrome_security_state_util.h"
#include "components/blocked_content/popup_blocker_tab_helper.h"
#include "components/find_in_page/find_notification_details.h"
#include "components/security_state/core/security_state.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/ssl_status.h"
#include "content/public/browser/web_contents.h"
#include "net/cert/cert_status_flags.h"
#include "net/cert/x509_certificate.h"
#include "net/cert/x509_util.h"
#include "rikka/channel/host_connection.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/blink/public/mojom/favicon/favicon_url.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace rikka {

namespace {

constexpr base::TimeDelta kBlockedInterval = base::Milliseconds(200);

engine::NavigationFinished::Cause CauseOf(content::NavigationHandle& navigation) {
  using Finished = engine::NavigationFinished;
  const ui::PageTransition transition = navigation.GetPageTransition();
  if (navigation.IsHistory()) {
    return Finished::CAUSE_HISTORY;
  }
  if (navigation.GetReloadType() != content::ReloadType::NONE) {
    return Finished::CAUSE_RELOAD;
  }
  if (ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_TYPED)) {
    return Finished::CAUSE_TYPED;
  }
  if (ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_FORM_SUBMIT)) {
    return Finished::CAUSE_FORM;
  }
  if (ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_LINK)) {
    return Finished::CAUSE_LINK;
  }
  return Finished::CAUSE_OTHER;
}

}  // namespace

TabStatus::TabStatus(int32_t tab, content::WebContents& contents)
    : WebContentsObserver(&contents),
      tab_(tab),
      capture_(MediaCaptureDevicesDispatcher::GetInstance()->GetMediaStreamCaptureIndicator()) {
  capture_->AddObserver(this);
  if (auto* find = find_in_page::FindTabHelper::FromWebContents(&contents)) {
    find_observation_.Observe(find);
  }
  if (auto* zoom = zoom::ZoomController::FromWebContents(&contents)) {
    zoom_observation_.Observe(zoom);
  }
  if (auto* popups = blocked_content::PopupBlockerTabHelper::FromWebContents(&contents)) {
    popup_observation_.Observe(popups->manager());
  }
  if (content::MediaSession* session = content::MediaSession::GetIfExists(&contents)) {
    ObserveMedia(*session);
  }
  SendState();
  SendSecurity();
  SendHistory();
  SendIcons();
}

TabStatus::~TabStatus() {
  capture_->RemoveObserver(this);
}

template <typename Part, typename Fill>
void TabStatus::SendPart(const Part& part, std::optional<std::string>& sent, Fill fill) {
  std::string serialized = part.SerializeAsString();
  if (sent == serialized) {
    return;
  }
  sent = std::move(serialized);
  engine::FromEngine message;
  message.mutable_tab_changed()->set_tab(tab_);
  fill(*message.mutable_tab_changed());
  HostConnection::Get().Send(message);
}

void TabStatus::SendState() {
  const engine::TabState state = State();
  SendPart(state, sent_state_,
           [&](engine::TabChanged& changed) { *changed.mutable_state() = state; });
}

void TabStatus::SendSecurity() {
  const engine::TabSecurity security = Security();
  SendPart(security, sent_security_,
           [&](engine::TabChanged& changed) { *changed.mutable_security() = security; });
}

void TabStatus::SendHistory() {
  const engine::TabHistory history = History();
  SendPart(history, sent_history_,
           [&](engine::TabChanged& changed) { *changed.mutable_history() = history; });
}

void TabStatus::SendIcons() {
  const engine::TabIcons icons = Icons();
  SendPart(icons, sent_icons_,
           [&](engine::TabChanged& changed) { *changed.mutable_icons() = icons; });
}

engine::TabState TabStatus::State() const {
  content::WebContents& page = *web_contents();
  engine::TabState state;
  state.set_url(page.GetVisibleURL().spec());
  state.set_title(base::UTF16ToUTF8(page.GetTitle()));
  state.set_loading(page.IsLoading());
  state.set_progress(progress_);
  state.set_can_go_back(page.GetController().CanGoBack());
  state.set_can_go_forward(page.GetController().CanGoForward());
  state.set_crashed(page.IsCrashed());
  state.set_fullscreen(page.IsFullscreen());
  const zoom::ZoomController* zoom = zoom::ZoomController::FromWebContents(web_contents());
  state.set_zoom(zoom ? blink::ZoomLevelToZoomFactor(zoom->GetZoomLevel()) : 1);
  state.set_hovered_link(hovered_link_);
  state.set_audible(page.IsCurrentlyAudible());
  state.set_muted(page.IsAudioMuted());
  state.set_playback(playback_);
  state.set_blocked(blocked_);
  if (popup_observation_.IsObserving()) {
    state.set_blocked_popups(static_cast<uint32_t>(
        blocked_content::PopupBlockerTabHelper::FromWebContents(web_contents())
            ->GetBlockedPopupsCount()));
  }
  state.set_captures_camera(capture_->IsCapturingVideo(web_contents()));
  state.set_captures_microphone(capture_->IsCapturingAudio(web_contents()));
  state.set_captures_screen(capture_->IsCapturingTab(web_contents()) ||
                            capture_->IsCapturingWindow(web_contents()) ||
                            capture_->IsCapturingDisplay(web_contents()));
  return state;
}

engine::TabIcons TabStatus::Icons() const {
  engine::TabIcons icons;
  for (const blink::mojom::FaviconURLPtr& candidate : web_contents()->GetFaviconURLs()) {
    if (candidate->icon_type == blink::mojom::FaviconIconType::kInvalid) {
      continue;
    }
    engine::TabIcons::Icon* icon = icons.add_icons();
    icon->set_url(candidate->icon_url.spec());
    icon->set_kind(candidate->icon_type == blink::mojom::FaviconIconType::kFavicon
                       ? engine::TabIcons::Icon::KIND_FAVICON
                       : engine::TabIcons::Icon::KIND_TOUCH);
    for (const gfx::Size& size : candidate->icon_sizes) {
      icon->add_sizes(static_cast<uint32_t>(std::max(size.width(), size.height())));
    }
  }
  return icons;
}

engine::TabSecurity TabStatus::Security() const {
  engine::TabSecurity security;
  switch (chrome_security_state::GetSecurityLevel(web_contents())) {
    case security_state::SECURE:
      security.set_level(engine::TabSecurity::LEVEL_SECURE);
      break;
    case security_state::WARNING:
      security.set_level(engine::TabSecurity::LEVEL_WARNING);
      break;
    case security_state::DANGEROUS:
      security.set_level(engine::TabSecurity::LEVEL_DANGEROUS);
      break;
    default:
      break;
  }
  content::NavigationEntry* entry = web_contents()->GetController().GetVisibleEntry();
  if (!entry) {
    return security;
  }
  const content::SSLStatus& ssl = entry->GetSSL();
  if (ssl.certificate) {
    security.set_certificate(
        std::string(net::x509_util::CryptoBufferAsStringPiece(ssl.certificate->cert_buffer())));
  }
  security.set_certificate_overridden(net::IsCertStatusError(ssl.cert_status));
  security.set_mixed_display(ssl.content_status & content::SSLStatus::DISPLAYED_INSECURE_CONTENT);
  security.set_mixed_active(ssl.content_status & content::SSLStatus::RAN_INSECURE_CONTENT);
  return security;
}

engine::TabHistory TabStatus::History() const {
  content::NavigationController& controller = web_contents()->GetController();
  engine::TabHistory history;
  for (int i = 0; i < controller.GetEntryCount(); ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    engine::TabHistory::Entry* listed = history.add_entries();
    listed->set_url(entry->GetVirtualURL().spec());
    listed->set_title(base::UTF16ToUTF8(entry->GetTitle()));
  }
  history.set_index(static_cast<uint32_t>(std::max(controller.GetLastCommittedEntryIndex(), 0)));
  return history;
}

void TabStatus::SetHoveredLink(const GURL& link) {
  hovered_link_ = link.possibly_invalid_spec();
  SendState();
}

void TabStatus::CountBlocked() {
  ++blocked_;
  // Pages lose dozens of requests at once.
  if (!blocked_timer_.IsRunning()) {
    blocked_timer_.Start(FROM_HERE, kBlockedInterval, this, &TabStatus::SendState);
  }
}

void TabStatus::OpenBlockedPopups() {
  if (popup_observation_.IsObserving()) {
    blocked_content::PopupBlockerTabHelper::FromWebContents(web_contents())->ShowAllBlockedPopups();
    SendState();
  }
}

void TabStatus::BlockedUrlAdded(int32_t id, const GURL& url) {
  SendState();
}

void TabStatus::OnUrlListManagerDestroying(blocked_content::UrlListManager* manager) {
  popup_observation_.Reset();
}

void TabStatus::DidStartNavigation(content::NavigationHandle* navigation) {
  if (!navigation->IsInPrimaryMainFrame()) {
    return;
  }
  engine::FromEngine message;
  engine::NavigationStarted* started = message.mutable_navigation_started();
  started->set_tab(tab_);
  started->set_navigation(navigation->GetNavigationId());
  started->set_url(navigation->GetURL().spec());
  started->set_same_document(navigation->IsSameDocument());
  HostConnection::Get().Send(message);
  SendState();
}

void TabStatus::ReadyToCommitNavigation(content::NavigationHandle* navigation) {
  // The new page may lose requests before the browser hears that it is there.
  if (navigation->IsInPrimaryMainFrame()) {
    blocked_ = 0;
  }
}

void TabStatus::DidFinishNavigation(content::NavigationHandle* navigation) {
  if (!navigation->IsInPrimaryMainFrame()) {
    return;
  }
  if (navigation->HasCommitted() && !navigation->IsSameDocument()) {
    hovered_link_.clear();
  }
  // The host learns where the page is before it learns that it arrived.
  SendState();
  SendSecurity();
  SendHistory();
  SendIcons();

  engine::FromEngine message;
  engine::NavigationFinished* finished = message.mutable_navigation_finished();
  finished->set_tab(tab_);
  finished->set_navigation(navigation->GetNavigationId());
  finished->set_url(navigation->GetURL().spec());
  finished->set_same_document(navigation->IsSameDocument());
  finished->set_error(navigation->GetNetErrorCode());
  finished->set_cause(CauseOf(*navigation));
  for (const GURL& url : navigation->GetRedirectChain()) {
    finished->add_redirects(url.spec());
  }
  finished->set_listed(navigation->HasCommitted() && !navigation->IsErrorPage() &&
                       navigation->ShouldUpdateHistory());
  HostConnection::Get().Send(message);
}

void TabStatus::LoadProgressChanged(double progress) {
  progress_ = progress;
  SendState();
}

void TabStatus::DidStartLoading() {
  progress_ = 0;
  SendState();
}

void TabStatus::DidStopLoading() {
  SendState();
}

void TabStatus::DidChangeVisibleSecurityState() {
  SendSecurity();
}

void TabStatus::NavigationListPruned(const content::PrunedDetails& details) {
  SendState();
  SendHistory();
}

void TabStatus::NavigationEntriesDeleted() {
  SendState();
  SendHistory();
}

void TabStatus::TitleWasSet(content::NavigationEntry* entry) {
  SendState();
  SendHistory();
}

void TabStatus::PrimaryMainFrameRenderProcessGone(base::TerminationStatus status) {
  SendState();
}

void TabStatus::OnAudioStateChanged(bool audible) {
  SendState();
}

void TabStatus::DidUpdateAudioMutingState(bool muted) {
  SendState();
}

void TabStatus::DidToggleFullscreenModeForTab(bool entered_fullscreen, bool will_cause_resize) {
  SendState();
}

void TabStatus::DidUpdateFaviconURL(content::RenderFrameHost* frame,
                                    const std::vector<blink::mojom::FaviconURLPtr>& candidates,
                                    blink::mojom::FaviconUpdateReason reason) {
  SendIcons();
}

void TabStatus::MediaSessionCreated(content::MediaSession* session) {
  ObserveMedia(*session);
}

void TabStatus::ObserveMedia(content::MediaSession& session) {
  media_receiver_.reset();
  session.AddObserver(media_receiver_.BindNewPipeAndPassRemote());
}

void TabStatus::OnFindResultAvailable(content::WebContents* contents) {
  const find_in_page::FindNotificationDetails& found =
      find_in_page::FindTabHelper::FromWebContents(contents)->find_result();
  engine::FromEngine message;
  engine::FindResult* result = message.mutable_find_result();
  result->set_tab(tab_);
  result->set_matches(static_cast<uint32_t>(std::max(found.number_of_matches(), 0)));
  result->set_active(static_cast<uint32_t>(std::max(found.active_match_ordinal(), 0)));
  result->set_final(found.final_update());
  HostConnection::Get().Send(message);
}

void TabStatus::OnFindTabHelperDestroyed(find_in_page::FindTabHelper* helper) {
  find_observation_.Reset();
}

void TabStatus::OnZoomControllerDestroyed(zoom::ZoomController* controller) {
  zoom_observation_.Reset();
}

void TabStatus::OnZoomChanged(const zoom::ZoomController::ZoomChangedEventData& data) {
  SendState();
}

void TabStatus::MediaSessionInfoChanged(media_session::mojom::MediaSessionInfoPtr info) {
  using State = media_session::mojom::MediaSessionInfo::SessionState;
  if (!info || info->state == State::kInactive) {
    playback_ = engine::TabState::PLAYBACK_NONE;
  } else if (info->playback_state == media_session::mojom::MediaPlaybackState::kPlaying) {
    playback_ = engine::TabState::PLAYBACK_PLAYING;
  } else {
    playback_ = engine::TabState::PLAYBACK_PAUSED;
  }
  SendState();
}

void TabStatus::MediaSessionMetadataChanged(
    const std::optional<media_session::MediaMetadata>& metadata) {}
void TabStatus::MediaSessionActionsChanged(
    const std::vector<media_session::mojom::MediaSessionAction>& actions) {}
void TabStatus::MediaSessionImagesChanged(
    const base::flat_map<media_session::mojom::MediaSessionImageType,
                         std::vector<media_session::MediaImage>>& images) {}
void TabStatus::MediaSessionPositionChanged(
    const std::optional<media_session::MediaPosition>& position) {}

void TabStatus::SendCapture(content::WebContents* contents) {
  if (contents == web_contents()) {
    SendState();
  }
}

void TabStatus::OnIsCapturingVideoChanged(content::WebContents* contents, bool capturing) {
  SendCapture(contents);
}

void TabStatus::OnIsCapturingAudioChanged(content::WebContents* contents, bool capturing) {
  SendCapture(contents);
}

void TabStatus::OnIsCapturingTabChanged(content::WebContents* contents, bool capturing) {
  SendCapture(contents);
}

void TabStatus::OnIsCapturingWindowChanged(content::WebContents* contents, bool capturing) {
  SendCapture(contents);
}

void TabStatus::OnIsCapturingDisplayChanged(content::WebContents* contents, bool capturing) {
  SendCapture(contents);
}

}  // namespace rikka
