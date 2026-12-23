#ifndef RIKKA_HOOKS_HOOKS_H_
#define RIKKA_HOOKS_HOOKS_H_

#include <memory>

#include "base/functional/callback_forward.h"
#include "components/permissions/permission_prompt.h"
#include "content/public/browser/login_delegate.h"

class BrowserWindow;
class BrowserWindowInterface;
class ChromeBrowserMainParts;
class GURL;
class LoginHandler;
class RenderViewContextMenuBase;

namespace component_updater {
class ComponentUpdateService;
}  // namespace component_updater

namespace content {
class JavaScriptDialogManager;
class NavigationThrottleRegistry;
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace net {
class AuthChallengeInfo;
}  // namespace net

namespace network {
class URLLoaderFactoryBuilder;
}  // namespace network

namespace url {
class Origin;
}  // namespace url

namespace rikka {

// Where //chrome calls //rikka/browser, which depends on //chrome itself. Empty hooks leave Chromium as it is.
struct Hooks {
  // The window of a new browser.
  BrowserWindow* (*create_window)(BrowserWindowInterface* browser) = nullptr;
  // Adds a part to the start and end of the browser process.
  void (*add_main_parts)(ChromeBrowserMainParts* parts) = nullptr;
  // Registers the components that are downloaded and kept up to date.
  void (*register_components)(component_updater::ComponentUpdateService* updater) = nullptr;
  // Adds what decides about navigations.
  void (*add_throttles)(content::NavigationThrottleRegistry& registry) = nullptr;

  // Puts itself between a frame and the network. A navigation is about the frame's own document; the initiator is the
  // origin of who loads.
  void (*proxy_loads)(content::RenderFrameHost* frame,
                      bool navigation,
                      const url::Origin& initiator,
                      network::URLLoaderFactoryBuilder& builder) = nullptr;
  // Hears of a request of the page that was kept back.
  void (*count_blocked)(content::WebContents* contents) = nullptr;

  // Hears of the link under the pointer, which is empty when there is none.
  void (*set_hovered_link)(content::WebContents* contents, const GURL& link) = nullptr;

  // What shows the dialogs of pages, the prompts for permissions and passwords, and the context menus.
  content::JavaScriptDialogManager* (*javascript_dialogs)() = nullptr;
  std::unique_ptr<permissions::PermissionPrompt> (*create_permission_prompt)(
      content::WebContents* contents,
      permissions::PermissionPrompt::Delegate* delegate) = nullptr;
  std::unique_ptr<LoginHandler> (*create_login_handler)(
      const net::AuthChallengeInfo& challenge,
      content::WebContents* contents,
      content::LoginDelegate::LoginAuthRequiredCallback callback) = nullptr;
  // Takes the menu and returns true, unless Chromium has to show it itself.
  bool (*show_menu)(std::unique_ptr<RenderViewContextMenuBase>& menu) = nullptr;
};

Hooks& GetHooks();

}  // namespace rikka

#endif  // RIKKA_HOOKS_HOOKS_H_
