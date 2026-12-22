#include "rikka/browser/main_parts.h"

#include "base/functional/bind.h"
#include "chrome/browser/devtools/chrome_devtools_manager_delegate.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "rikka/channel/host_connection.h"

namespace rikka {

MainParts::MainParts() = default;
MainParts::~MainParts() = default;

void MainParts::PreProfileInit() {
  keep_alive_ = std::make_unique<ScopedKeepAlive>(KeepAliveOrigin::APP_CONTROLLER,
                                                  KeepAliveRestartOption::DISABLED);
}

void MainParts::PostBrowserStart() {
  messages_ = std::make_unique<HostMessages>();
  HostConnection::Get().SetClosedHandler(
      base::BindOnce(&MainParts::OnHostGone, base::Unretained(this)));
  engine::FromEngine message;
  message.mutable_ready();
  HostConnection::Get().Send(message);
}

void MainParts::PostMainMessageLoopRun() {
  messages_.reset();
  keep_alive_.reset();
}

void MainParts::OnHostGone() {
  keep_alive_.reset();
  // A host's DevTools connection keeps the browser running, too.
  ChromeDevToolsManagerDelegate::AllowBrowserToClose();
  chrome::ExitIgnoreUnloadHandlers();
}

}  // namespace rikka
