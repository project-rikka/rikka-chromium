#ifndef RIKKA_BROWSER_HOST_MESSAGES_H_
#define RIKKA_BROWSER_HOST_MESSAGES_H_

#include "rikka/browser/devtools_relay.h"
#include "rikka/protocol/engine.pb.h"

namespace rikka {

struct Packet;

// Carries out what the host asks of the browser.
class HostMessages {
 public:
  HostMessages();
  HostMessages(const HostMessages&) = delete;
  HostMessages& operator=(const HostMessages&) = delete;
  ~HostMessages();

 private:
  void Handle(const engine::ToEngine& message, Packet& packet);

  DevtoolsRelay devtools_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOST_MESSAGES_H_
