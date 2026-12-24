#include "rikka/browser/tab_messages.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/media/webrtc/media_capture_devices_dispatcher.h"
#include "chrome/browser/media/webrtc/media_stream_capture_indicator.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/find_in_page/find_tab_helper.h"
#include "components/find_in_page/find_types.h"
#include "components/zoom/zoom_controller.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "rikka/browser/hosted_window.h"
#include "rikka/browser/page_scripts.h"
#include "rikka/browser/saved_tab.h"
#include "rikka/browser/tab_page.h"
#include "rikka/browser/tab_status.h"
#include "rikka/channel/host_connection.h"
#include "services/media_session/public/mojom/media_session.mojom.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace rikka {

namespace {

using SuspendType = media_session::mojom::MediaSession::SuspendType;

GURL ToUrl(const std::string& url) {
  return url.empty() ? GURL(url::kAboutBlankURL) : GURL(url);
}

void OpenTab(const engine::OpenTab& request) {
  HostedWindow* window = HostedWindow::Open(request.window_key(), request.incognito());
  if (!window) {
    engine::FromEngine message;
    message.mutable_tab_refused()->set_request(request.request());
    HostConnection::Get().Send(message);
    return;
  }
  TabStripModel& strip = *window->browser().GetTabStripModel();
  const int index = request.has_index()
                        ? std::min(static_cast<int>(request.index()), strip.count())
                        : strip.count();
  HostedWindow::ScopedRequest scoped_request(request.request());
  if (request.saved().empty() ||
      !RestoreTab(window->browser(), request.saved(), index, request.active())) {
    NavigateParams params(&window->browser(), ToUrl(request.url()),
                          ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
    params.disposition = request.active()
                             ? ui::mojom::WindowOpenDisposition::kNewForegroundTab
                             : ui::mojom::WindowOpenDisposition::kNewBackgroundTab;
    params.tabstrip_index = index;
    ::Navigate(&params);
  }
  if (content::WebContents* contents = strip.GetWebContentsAt(index)) {
    if (TabPage* page = TabPage::Showing(contents)) {
      page->set_asks_navigation(request.asks_navigation());
    }
  }
}

void MoveTab(TabPage& page, const engine::MoveTab& request) {
  HostedWindow* target =
      HostedWindow::Open(request.window_key(), page.contents().GetBrowserContext()->IsOffTheRecord());
  if (!target) {
    return;
  }
  TabStripModel& from = *page.window().GetTabStripModel();
  TabStripModel& to = *target->browser().GetTabStripModel();
  const int index = static_cast<int>(request.index());
  if (&from == &to) {
    from.MoveWebContentsAt(page.IndexInWindow(), std::min(index, from.count() - 1),
                           /*select_after_move=*/false);
    return;
  }
  std::unique_ptr<tabs::TabModel> tab = from.DetachTabAtForInsertion(page.IndexInWindow());
  to.InsertDetachedTabAt(std::min(index, to.count()), std::move(tab), AddTabTypes::ADD_NONE);
}

void Navigate(content::WebContents& contents, const engine::Navigate& request) {
  content::NavigationController& controller = contents.GetController();
  content::NavigationController::LoadURLParams load(ToUrl(request.url()));
  // The empty page that a tab opens with leaves no trace in its history.
  load.should_replace_current_entry =
      controller.GetEntryCount() == 1 && contents.GetLastCommittedURL().IsAboutBlank();
  load.transition_type =
      request.link() ? ui::PAGE_TRANSITION_LINK
                     : ui::PageTransitionFromInt(ui::PAGE_TRANSITION_TYPED |
                                                 ui::PAGE_TRANSITION_FROM_ADDRESS_BAR);
  if (!request.referrer().empty()) {
    load.referrer = content::Referrer(GURL(request.referrer()),
                                      network::mojom::ReferrerPolicy::kDefault);
  }
  for (const engine::Navigate::Header& header : request.headers()) {
    base::StrAppend(&load.extra_headers, {header.name(), ": ", header.value(), "\r\n"});
  }
  controller.LoadURLWithParams(load);
}

void Find(content::WebContents& contents, const engine::Find& request) {
  auto* find = find_in_page::FindTabHelper::FromWebContents(&contents);
  if (!find) {
    return;
  }
  if (request.text().empty()) {
    find->StopFinding(find_in_page::SelectionAction::kClear);
    return;
  }
  find->StartFinding(base::UTF8ToUTF16(request.text()), !request.backward(), request.match_case(),
                     /*find_match=*/true);
}

void StopCapture(content::WebContents& contents) {
  using Indicator = MediaStreamCaptureIndicator;
  MediaCaptureDevicesDispatcher::GetInstance()->GetMediaStreamCaptureIndicator()->StopMediaCapturing(
      &contents,
      Indicator::kUserMedia | Indicator::kDisplayMedia | Indicator::kAllScreensMedia);
}

void ToggleDevtools(TabPage& page, const DevToolsToggleAction& action) {
  page.Activate();
  DevToolsWindow::ToggleDevToolsWindow(&page.window(), action);
}

void Command(TabPage& page, engine::CommandTab::Command command) {
  using Tab = engine::CommandTab;
  content::WebContents& contents = page.contents();
  content::NavigationController& controller = contents.GetController();
  switch (command) {
    case Tab::COMMAND_BACK:
      if (controller.CanGoBack()) {
        controller.GoBack();
      }
      break;
    case Tab::COMMAND_FORWARD:
      if (controller.CanGoForward()) {
        controller.GoForward();
      }
      break;
    case Tab::COMMAND_RELOAD:
      controller.Reload(content::ReloadType::NORMAL, /*check_for_repost=*/true);
      break;
    case Tab::COMMAND_RELOAD_BYPASSING_CACHE:
      controller.Reload(content::ReloadType::BYPASSING_CACHE, /*check_for_repost=*/true);
      break;
    case Tab::COMMAND_STOP:
      contents.Stop();
      break;
    case Tab::COMMAND_EXIT_FULLSCREEN:
      // The view keeps its size when the host was in fullscreen before the page.
      contents.ExitFullscreen(/*will_cause_resize=*/false);
      break;
    case Tab::COMMAND_MUTE:
      contents.SetAudioMuted(true);
      break;
    case Tab::COMMAND_UNMUTE:
      contents.SetAudioMuted(false);
      break;
    case Tab::COMMAND_PLAY:
      content::MediaSession::Get(&contents)->Resume(SuspendType::kUI);
      break;
    case Tab::COMMAND_PAUSE:
      content::MediaSession::Get(&contents)->Suspend(SuspendType::kUI);
      break;
    case Tab::COMMAND_STOP_CAPTURE:
      StopCapture(contents);
      break;
    case Tab::COMMAND_TOGGLE_DEVTOOLS:
      ToggleDevtools(page, DevToolsToggleAction::Toggle());
      break;
    case Tab::COMMAND_SHOW_CONSOLE:
      ToggleDevtools(page, DevToolsToggleAction::ShowConsolePanel());
      break;
    case Tab::COMMAND_PICK_ELEMENT:
      ToggleDevtools(page, DevToolsToggleAction::Inspect());
      break;
    case Tab::COMMAND_CLEAR_HISTORY:
      if (controller.CanPruneAllButLastCommitted()) {
        controller.PruneAllButLastCommitted();
      }
      break;
    case Tab::COMMAND_UNDO:
      contents.Undo();
      break;
    case Tab::COMMAND_REDO:
      contents.Redo();
      break;
    case Tab::COMMAND_CUT:
      contents.Cut();
      break;
    case Tab::COMMAND_COPY:
      contents.Copy();
      break;
    case Tab::COMMAND_PASTE:
      contents.Paste();
      break;
    case Tab::COMMAND_PASTE_PLAIN:
      contents.PasteAndMatchStyle();
      break;
    case Tab::COMMAND_DELETE:
      contents.Delete();
      break;
    case Tab::COMMAND_SELECT_ALL:
      contents.SelectAll();
      break;
    case Tab::COMMAND_OPEN_BLOCKED_POPUPS:
      page.status().OpenBlockedPopups();
      break;
    default:
      break;
  }
}

// Runs the action on the page of the tab, which may be gone by the time a message about it arrives.
template <typename Action>
void With(int32_t tab, Action action) {
  if (TabPage* page = TabPage::Find(tab)) {
    action(*page);
  }
}

}  // namespace

void HandleTabMessage(const engine::ToEngine& message) {
  const HostedWindow::ScopedHostAction acting;
  switch (message.message_case()) {
    case engine::ToEngine::kOpenTab:
      OpenTab(message.open_tab());
      break;
    case engine::ToEngine::kCloseTab:
      With(message.close_tab().tab(),
           [&](TabPage& page) { page.Close(message.close_tab().force()); });
      break;
    case engine::ToEngine::kActivateTab:
      With(message.activate_tab().tab(), [](TabPage& page) { page.Activate(); });
      break;
    case engine::ToEngine::kMoveTab:
      With(message.move_tab().tab(), [&](TabPage& page) { MoveTab(page, message.move_tab()); });
      break;
    case engine::ToEngine::kConfigureTab:
      With(message.configure_tab().tab(), [&](TabPage& page) {
        page.set_asks_navigation(message.configure_tab().asks_navigation());
      });
      break;
    case engine::ToEngine::kNavigate:
      With(message.navigate().tab(),
           [&](TabPage& page) { Navigate(page.contents(), message.navigate()); });
      break;
    case engine::ToEngine::kGoToEntry:
      With(message.go_to_entry().tab(), [&](TabPage& page) {
        content::NavigationController& controller = page.contents().GetController();
        const int index = static_cast<int>(message.go_to_entry().index());
        if (index < controller.GetEntryCount()) {
          controller.GoToIndex(index);
        }
      });
      break;
    case engine::ToEngine::kCommandTab:
      With(message.command_tab().tab(),
           [&](TabPage& page) { Command(page, message.command_tab().command()); });
      break;
    case engine::ToEngine::kSetZoom:
      With(message.set_zoom().tab(), [&](TabPage& page) {
        if (auto* zoom = zoom::ZoomController::FromWebContents(&page.contents())) {
          zoom->SetZoomLevel(blink::ZoomFactorToZoomLevel(message.set_zoom().factor()));
        }
      });
      break;
    case engine::ToEngine::kFind:
      With(message.find().tab(), [&](TabPage& page) { Find(page.contents(), message.find()); });
      break;
    case engine::ToEngine::kSaveTab:
      With(message.save_tab().tab(), [](TabPage& page) { page.Save(); });
      break;
    case engine::ToEngine::kSetUserContent:
      With(message.set_user_content().tab(), [&](TabPage& page) {
        page.scripts().SetContent(message.set_user_content().content());
      });
      break;
    case engine::ToEngine::kEvaluate:
      PageScripts::Evaluate(message.evaluate());
      break;
    case engine::ToEngine::kAnswerScript:
      PageScripts::Deliver(message.answer_script());
      break;
    case engine::ToEngine::kClickExtension:
      With(message.click_extension().tab(), [&](TabPage& page) {
        page.Activate();
        HostedWindow::Of(page.window()).extensions().Click(message.click_extension().extension());
      });
      break;
    default:
      break;
  }
}

}  // namespace rikka
