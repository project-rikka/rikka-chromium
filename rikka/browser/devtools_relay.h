#ifndef RIKKA_BROWSER_DEVTOOLS_RELAY_H_
#define RIKKA_BROWSER_DEVTOOLS_RELAY_H_

#include <string>

#include "base/memory/scoped_refptr.h"
#include "content/public/browser/devtools_agent_host_client.h"

namespace content {
class DevToolsAgentHost;
}  // namespace content

namespace rikka {

// Lets the host speak the DevTools protocol without the marks that automation leaves on pages.
class DevtoolsRelay : public content::DevToolsAgentHostClient {
 public:
  DevtoolsRelay();
  DevtoolsRelay(const DevtoolsRelay&) = delete;
  DevtoolsRelay& operator=(const DevtoolsRelay&) = delete;
  ~DevtoolsRelay() override;

  void Dispatch(const std::string& message);

  // content::DevToolsAgentHostClient:
  void DispatchProtocolMessage(content::DevToolsAgentHost* agent_host,
                               base::span<const uint8_t> message) override;
  void AgentHostClosed(content::DevToolsAgentHost* agent_host) override;

 private:
  // Attached with the first message.
  scoped_refptr<content::DevToolsAgentHost> browser_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_DEVTOOLS_RELAY_H_
