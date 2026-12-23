#include "rikka/browser/install.h"

#include <stdlib.h>

#include <memory>
#include <utility>

#include "chrome/browser/chrome_browser_main.h"
#include "components/renderer_context_menu/render_view_context_menu_base.h"
#include "rikka/blocking/blocking_factory.h"
#include "rikka/browser/components.h"
#include "rikka/browser/hosted_login.h"
#include "rikka/browser/hosted_permission_prompt.h"
#include "rikka/browser/hosted_window.h"
#include "rikka/browser/main_parts.h"
#include "rikka/browser/navigation_gate.h"
#include "rikka/browser/page_dialogs.h"
#include "rikka/browser/page_menu.h"
#include "rikka/browser/tab_page.h"
#include "rikka/browser/tab_status.h"
#include "rikka/channel/host_connection.h"
#include "rikka/hooks/hooks.h"

namespace rikka {

void InstallHooks() {
  if (!HostConnection::IsOffered()) {
    return;
  }
  Hooks& hooks = GetHooks();
  hooks.create_window = [](BrowserWindowInterface* browser) -> BrowserWindow* {
    return new HostedWindow(*browser);
  };
  hooks.add_main_parts = [](ChromeBrowserMainParts* parts) {
    parts->AddParts(std::make_unique<MainParts>());
  };
  hooks.register_components = &RegisterComponents;
  hooks.add_throttles = &NavigationGate::Add;
  hooks.set_hovered_link = [](content::WebContents* contents, const GURL& link) {
    if (TabPage* page = TabPage::Showing(contents)) {
      page->status().SetHoveredLink(link);
    }
  };
  hooks.javascript_dialogs = []() -> content::JavaScriptDialogManager* {
    return &PageDialogs::Get();
  };
  hooks.create_permission_prompt = [](content::WebContents* contents,
                                      permissions::PermissionPrompt::Delegate* delegate)
      -> std::unique_ptr<permissions::PermissionPrompt> {
    return std::make_unique<HostedPermissionPrompt>(contents, delegate);
  };
  hooks.create_login_handler = [](const net::AuthChallengeInfo& challenge,
                                  content::WebContents* contents,
                                  content::LoginDelegate::LoginAuthRequiredCallback callback)
      -> std::unique_ptr<LoginHandler> {
    return std::make_unique<HostedLogin>(challenge, contents, std::move(callback));
  };
  hooks.show_menu = &ShowPageMenu;
  hooks.proxy_loads = &BlockingFactory::Install;
  hooks.count_blocked = [](content::WebContents* contents) {
    if (TabPage* page = TabPage::Showing(contents)) {
      page->status().CountBlocked();
    }
  };
}

}  // namespace rikka
