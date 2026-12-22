#include "rikka/browser/install.h"

#include <stdlib.h>

#include <memory>

#include "chrome/browser/chrome_browser_main.h"
#include "rikka/browser/hosted_window.h"
#include "rikka/browser/main_parts.h"
#include "rikka/channel/host_connection.h"
#include "rikka/hooks/hooks.h"

namespace rikka {

void InstallHooks() {
  if (!HostConnection::IsOffered()) {
    return;
  }
  GetHooks().create_window = [](BrowserWindowInterface* browser) -> BrowserWindow* {
    return new HostedWindow(*browser);
  };
  GetHooks().add_main_parts = [](ChromeBrowserMainParts* parts) {
    parts->AddParts(std::make_unique<MainParts>());
  };
}

}  // namespace rikka
