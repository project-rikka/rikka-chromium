#include "rikka/browser/host_messages.h"

#include "base/functional/bind.h"
#include "base/logging.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "rikka/browser/hosted_window.h"
#include "rikka/browser/tab_page.h"
#include "rikka/channel/host_connection.h"
#include "ui/base/base_window.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace rikka {

namespace {

BrowserWindowInterface* FindWindow(int32_t id) {
  return BrowserWindowInterface::FromSessionID(SessionID::FromSerializedValue(id));
}

GURL ToUrl(const std::string& url) {
  return url.empty() ? GURL(url::kAboutBlankURL) : GURL(url);
}

}  // namespace

HostMessages::HostMessages() {
  HostConnection::Get().SetBrowserHandler(base::BindRepeating(
      [](HostMessages* messages, const engine::ToEngine& message, Packet& packet) {
        messages->Handle(message);
      },
      base::Unretained(this)));
}

HostMessages::~HostMessages() {
  HostConnection::Get().SetBrowserHandler({});
}

void HostMessages::Handle(const engine::ToEngine& message) {
  // A window or tab may be gone by the time a message about it arrives.
  switch (message.message_case()) {
    case engine::ToEngine::kOpenWindow:
      OpenWindow(message.open_window());
      break;
    case engine::ToEngine::kCloseWindow:
      if (BrowserWindowInterface* window = FindWindow(message.close_window().window())) {
        window->GetWindow()->Close();
      }
      break;
    case engine::ToEngine::kOpenTab:
      OpenTab(message.open_tab());
      break;
    case engine::ToEngine::kCloseTab:
      if (TabPage* page = TabPage::Find(message.close_tab().tab())) {
        page->Close();
      }
      break;
    case engine::ToEngine::kActivateTab:
      if (TabPage* page = TabPage::Find(message.activate_tab().tab())) {
        page->Activate();
      }
      break;
    case engine::ToEngine::kNavigate:
      if (TabPage* page = TabPage::Find(message.navigate().tab())) {
        content::NavigationController::LoadURLParams load(ToUrl(message.navigate().url()));
        load.transition_type = ui::PageTransitionFromInt(ui::PAGE_TRANSITION_TYPED |
                                                         ui::PAGE_TRANSITION_FROM_ADDRESS_BAR);
        page->contents().GetController().LoadURLWithParams(load);
      }
      break;
    case engine::ToEngine::kCommandTab:
      Command(message.command_tab());
      break;
    default:
      break;
  }
}

void HostMessages::OpenWindow(const engine::OpenWindow& request) {
  Profile* profile = ProfileManager::GetLastUsedProfile();
  if (request.incognito()) {
    profile = profile->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  }
  HostedWindow::ScopedRequest scoped_request(request.request());
  BrowserWindowInterface* window =
      CreateBrowserWindow(BrowserWindowCreateParams(*profile, /*from_user_gesture=*/true));
  if (!window) {
    LOG(ERROR) << "failed to open a window";
    return;
  }
  NavigateParams params(window, ToUrl(request.url()), ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  ::Navigate(&params);
  window->GetWindow()->Show();
}

void HostMessages::OpenTab(const engine::OpenTab& request) {
  BrowserWindowInterface* window = FindWindow(request.window());
  if (!window) {
    return;
  }
  NavigateParams params(window, ToUrl(request.url()), ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = request.active()
                           ? ui::mojom::WindowOpenDisposition::kNewForegroundTab
                           : ui::mojom::WindowOpenDisposition::kNewBackgroundTab;
  if (request.has_index()) {
    params.tabstrip_index = static_cast<int>(request.index());
  }
  ::Navigate(&params);
}

void HostMessages::Command(const engine::CommandTab& request) {
  TabPage* page = TabPage::Find(request.tab());
  if (!page) {
    return;
  }
  content::NavigationController& controller = page->contents().GetController();
  switch (request.command()) {
    case engine::CommandTab::COMMAND_BACK:
      if (controller.CanGoBack()) {
        controller.GoBack();
      }
      break;
    case engine::CommandTab::COMMAND_FORWARD:
      if (controller.CanGoForward()) {
        controller.GoForward();
      }
      break;
    case engine::CommandTab::COMMAND_RELOAD:
      controller.Reload(content::ReloadType::NORMAL, /*check_for_repost=*/true);
      break;
    case engine::CommandTab::COMMAND_RELOAD_BYPASSING_CACHE:
      controller.Reload(content::ReloadType::BYPASSING_CACHE, /*check_for_repost=*/true);
      break;
    case engine::CommandTab::COMMAND_STOP:
      page->contents().Stop();
      break;
    default:
      break;
  }
}

}  // namespace rikka
