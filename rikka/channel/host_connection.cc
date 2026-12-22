#include "rikka/channel/host_connection.h"

#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>

#include <utility>

#include "base/check.h"
#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"
#include "base/process/process.h"
#include "base/strings/string_number_conversions.h"

namespace rikka {

namespace {

constexpr char kSocketVariable[] = "RIKKA_ENGINE_SOCKET";

base::ScopedFD TakeSocket() {
  const char* value = getenv(kSocketVariable);
  int descriptor = -1;
  CHECK(value && base::StringToInt(value, &descriptor))
      << kSocketVariable << " does not name the host's socket";
  unsetenv(kSocketVariable);
  CHECK_EQ(fcntl(descriptor, F_SETFD, FD_CLOEXEC), 0)
      << kSocketVariable << " names a closed descriptor";
  return base::ScopedFD(descriptor);
}

engine::Start ReceiveStart(int socket) {
  pollfd readable = {socket, POLLIN, 0};
  HANDLE_EINTR(poll(&readable, 1, -1));
  Packet packet;
  engine::ToEngine message;
  CHECK(ReceivePacket(socket, packet) == TransferResult::kDone &&
        message.ParseFromString(packet.body) && message.has_start())
      << "the host did not start the engine";
  return message.start();
}

}  // namespace

bool HostConnection::IsOffered() {
  return getenv(kSocketVariable) != nullptr;
}

HostConnection& HostConnection::Get() {
  static base::NoDestructor<HostConnection> connection;
  return *connection;
}

HostConnection::HostConnection() {
  base::ScopedFD socket = TakeSocket();
  start_ = ReceiveStart(socket.get());
  channel_ = std::make_unique<Channel>(
      std::move(socket),
      base::BindRepeating(&HostConnection::OnPacket, base::Unretained(this)),
      base::BindOnce(&HostConnection::OnClosed, base::Unretained(this)));
}

HostConnection::~HostConnection() = default;

void HostConnection::SetViewHandler(MessageHandler handler) {
  view_handler_ = std::move(handler);
}

void HostConnection::SetBrowserHandler(MessageHandler handler) {
  browser_handler_ = std::move(handler);
}

void HostConnection::SetClosedHandler(base::OnceClosure handler) {
  closed_handler_ = std::move(handler);
}

void HostConnection::Send(const engine::FromEngine& message) {
  channel_->Send(Packet(message));
}

void HostConnection::Send(Packet packet) {
  channel_->Send(std::move(packet));
}

void HostConnection::OnPacket(Packet packet) {
  engine::ToEngine message;
  if (!message.ParseFromString(packet.body)) {
    LOG(ERROR) << "failed to parse a message of the host";
    return;
  }
  if (view_handler_) {
    view_handler_.Run(message, packet);
  }
  if (browser_handler_) {
    browser_handler_.Run(message, packet);
  }
}

void HostConnection::OnClosed() {
  if (!closed_handler_) {
    base::Process::TerminateCurrentProcessImmediately(0);
  }
  std::move(closed_handler_).Run();
}

}  // namespace rikka
