#ifndef RIKKA_CHANNEL_HOST_CONNECTION_H_
#define RIKKA_CHANNEL_HOST_CONNECTION_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "rikka/channel/channel.h"
#include "rikka/protocol/engine.pb.h"

namespace rikka {

// The browser process's connection to the host that started the engine. It lives on the UI thread.
class HostConnection {
 public:
  // Handles a message of the host; the packet holds the descriptors that the message names.
  using MessageHandler = base::RepeatingCallback<void(const engine::ToEngine&, Packet&)>;

  // Whether a host started this process and waits for it to connect.
  static bool IsOffered();

  // Connects on the first call, which waits for the host's Start.
  static HostConnection& Get();

  HostConnection(const HostConnection&) = delete;
  HostConnection& operator=(const HostConnection&) = delete;

  const engine::Start& start() const { return start_; }

  // Each handler sees every message and leaves alone what it does not know.
  void SetViewHandler(MessageHandler handler);
  void SetBrowserHandler(MessageHandler handler);

  // Runs once the host is gone. Without a handler the process ends at once.
  void SetClosedHandler(base::OnceClosure handler);

  void Send(const engine::FromEngine& message);
  void Send(Packet packet);

 private:
  friend class base::NoDestructor<HostConnection>;

  HostConnection();
  ~HostConnection();

  void OnPacket(Packet packet);
  void OnClosed();

  engine::Start start_;
  std::unique_ptr<Channel> channel_;
  MessageHandler view_handler_;
  MessageHandler browser_handler_;
  base::OnceClosure closed_handler_;
};

}  // namespace rikka

#endif  // RIKKA_CHANNEL_HOST_CONNECTION_H_
