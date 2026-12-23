#ifndef RIKKA_BROWSER_TAB_STATUS_H_
#define RIKKA_BROWSER_TAB_STATUS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/media/webrtc/media_stream_capture_indicator.h"
#include "components/blocked_content/url_list_manager.h"
#include "components/find_in_page/find_result_observer.h"
#include "components/find_in_page/find_tab_helper.h"
#include "components/zoom/zoom_controller.h"
#include "components/zoom/zoom_observer.h"
#include "content/public/browser/web_contents_observer.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "rikka/protocol/engine.pb.h"
#include "services/media_session/public/mojom/media_session.mojom.h"

class GURL;

namespace rikka {

// Tells the host how the page of a tab is and where it goes.
class TabStatus : public content::WebContentsObserver,
                  public find_in_page::FindResultObserver,
                  public zoom::ZoomObserver,
                  public blocked_content::UrlListManager::Observer,
                  public media_session::mojom::MediaSessionObserver,
                  public MediaStreamCaptureIndicator::Observer {
 public:
  TabStatus(int32_t tab, content::WebContents& contents);
  TabStatus(const TabStatus&) = delete;
  TabStatus& operator=(const TabStatus&) = delete;
  ~TabStatus() override;

  // Send what changed since the last time.
  void SendState();
  void SendSecurity();
  void SendHistory();
  void SendIcons();

  void SetHoveredLink(const GURL& link);
  void CountBlocked();
  void OpenBlockedPopups();

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* navigation) override;
  void ReadyToCommitNavigation(content::NavigationHandle* navigation) override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void LoadProgressChanged(double progress) override;
  void DidStartLoading() override;
  void DidStopLoading() override;
  void DidChangeVisibleSecurityState() override;
  void NavigationListPruned(const content::PrunedDetails& details) override;
  void NavigationEntriesDeleted() override;
  void TitleWasSet(content::NavigationEntry* entry) override;
  void PrimaryMainFrameRenderProcessGone(base::TerminationStatus status) override;
  void OnAudioStateChanged(bool audible) override;
  void DidUpdateAudioMutingState(bool muted) override;
  void DidToggleFullscreenModeForTab(bool entered_fullscreen, bool will_cause_resize) override;
  void DidUpdateFaviconURL(content::RenderFrameHost* frame,
                           const std::vector<blink::mojom::FaviconURLPtr>& candidates,
                           blink::mojom::FaviconUpdateReason reason) override;
  void MediaSessionCreated(content::MediaSession* session) override;

  // find_in_page::FindResultObserver:
  void OnFindResultAvailable(content::WebContents* contents) override;
  void OnFindTabHelperDestroyed(find_in_page::FindTabHelper* helper) override;

  // zoom::ZoomObserver:
  void OnZoomControllerDestroyed(zoom::ZoomController* controller) override;
  void OnZoomChanged(const zoom::ZoomController::ZoomChangedEventData& data) override;

  // blocked_content::UrlListManager::Observer:
  void BlockedUrlAdded(int32_t id, const GURL& url) override;
  void OnUrlListManagerDestroying(blocked_content::UrlListManager* manager) override;

  // media_session::mojom::MediaSessionObserver:
  void MediaSessionInfoChanged(media_session::mojom::MediaSessionInfoPtr info) override;
  void MediaSessionMetadataChanged(
      const std::optional<media_session::MediaMetadata>& metadata) override;
  void MediaSessionActionsChanged(
      const std::vector<media_session::mojom::MediaSessionAction>& actions) override;
  void MediaSessionImagesChanged(
      const base::flat_map<media_session::mojom::MediaSessionImageType,
                           std::vector<media_session::MediaImage>>& images) override;
  void MediaSessionPositionChanged(
      const std::optional<media_session::MediaPosition>& position) override;

  // MediaStreamCaptureIndicator::Observer:
  void OnIsCapturingVideoChanged(content::WebContents* contents, bool capturing) override;
  void OnIsCapturingAudioChanged(content::WebContents* contents, bool capturing) override;
  void OnIsCapturingTabChanged(content::WebContents* contents, bool capturing) override;
  void OnIsCapturingWindowChanged(content::WebContents* contents, bool capturing) override;
  void OnIsCapturingDisplayChanged(content::WebContents* contents, bool capturing) override;

 private:
  engine::TabState State() const;
  engine::TabSecurity Security() const;
  engine::TabHistory History() const;
  engine::TabIcons Icons() const;

  template <typename Part, typename Fill>
  void SendPart(const Part& part, std::optional<std::string>& sent, Fill fill);

  void SendCapture(content::WebContents* contents);
  void ObserveMedia(content::MediaSession& session);

  const int32_t tab_;
  double progress_ = 0;
  std::string hovered_link_;
  uint32_t blocked_ = 0;
  base::OneShotTimer blocked_timer_;
  engine::TabState::Playback playback_ = engine::TabState::PLAYBACK_NONE;

  std::optional<std::string> sent_state_;
  std::optional<std::string> sent_security_;
  std::optional<std::string> sent_history_;
  std::optional<std::string> sent_icons_;

  scoped_refptr<MediaStreamCaptureIndicator> capture_;
  mojo::Receiver<media_session::mojom::MediaSessionObserver> media_receiver_{this};
  base::ScopedObservation<find_in_page::FindTabHelper, find_in_page::FindResultObserver>
      find_observation_{this};
  base::ScopedObservation<zoom::ZoomController, zoom::ZoomObserver> zoom_observation_{this};
  base::ScopedObservation<blocked_content::UrlListManager,
                          blocked_content::UrlListManager::Observer>
      popup_observation_{this};
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_TAB_STATUS_H_
