#include "rikka/browser/devtools_relay.h"

#include "base/containers/span.h"
#include "base/task/single_thread_task_runner.h"
#include "content/public/browser/devtools_agent_host.h"
#include "rikka/channel/host_connection.h"
#include "rikka/protocol/engine.pb.h"

namespace rikka {

DevtoolsRelay::DevtoolsRelay() = default;

DevtoolsRelay::~DevtoolsRelay() {
  if (browser_) {
    browser_->DetachClient(this);
  }
}

void DevtoolsRelay::Dispatch(const std::string& message) {
  if (!browser_) {
    browser_ = content::DevToolsAgentHost::CreateForBrowser(nullptr, {});
    browser_->AttachClient(this);
  }
  browser_->DispatchProtocolMessage(this, base::as_byte_span(message));
}

void DevtoolsRelay::DispatchProtocolMessage(content::DevToolsAgentHost* agent_host,
                                            base::span<const uint8_t> message) {
  engine::FromEngine sent;
  sent.mutable_devtools()->mutable_message()->assign(message.begin(), message.end());
  HostConnection::Get().Send(sent);
}

void DevtoolsRelay::AgentHostClosed(content::DevToolsAgentHost* agent_host) {
  browser_ = nullptr;
}

}  // namespace rikka
