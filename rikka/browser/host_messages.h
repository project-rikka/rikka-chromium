#ifndef RIKKA_BROWSER_HOST_MESSAGES_H_
#define RIKKA_BROWSER_HOST_MESSAGES_H_

#include "rikka/protocol/engine.pb.h"

namespace rikka {

// Carries out what the host asks of windows and tabs.
class HostMessages {
 public:
  HostMessages();
  HostMessages(const HostMessages&) = delete;
  HostMessages& operator=(const HostMessages&) = delete;
  ~HostMessages();

 private:
  void Handle(const engine::ToEngine& message);
  void OpenWindow(const engine::OpenWindow& request);
  void OpenTab(const engine::OpenTab& request);
  void Command(const engine::CommandTab& request);
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOST_MESSAGES_H_
