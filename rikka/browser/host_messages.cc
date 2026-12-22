#include "rikka/browser/host_messages.h"

#include "base/functional/bind.h"
#include "rikka/blocking/blocker.h"
#include "rikka/browser/host_requests.h"
#include "rikka/browser/profile_messages.h"
#include "rikka/browser/tab_messages.h"
#include "rikka/channel/host_connection.h"

namespace rikka {

HostMessages::HostMessages() {
  HostConnection::Get().SetBrowserHandler(base::BindRepeating(
      [](HostMessages* messages, const engine::ToEngine& message, Packet& packet) {
        messages->Handle(message, packet);
      },
      base::Unretained(this)));
}

HostMessages::~HostMessages() {
  HostConnection::Get().SetBrowserHandler({});
}

void HostMessages::Handle(const engine::ToEngine& message, Packet& packet) {
  switch (message.message_case()) {
    case engine::ToEngine::kAnswer:
      HostRequest::Deliver(message.answer());
      break;
    case engine::ToEngine::kDevtools:
      devtools_.Dispatch(message.devtools().message());
      break;
    default:
      // Each leaves alone what it does not know.
      HandleTabMessage(message);
      HandleProfileMessage(message);
      Blocker::Get().Handle(message, packet);
      break;
  }
}

}  // namespace rikka
