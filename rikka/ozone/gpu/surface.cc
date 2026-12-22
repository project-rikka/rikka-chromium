#include "rikka/ozone/gpu/surface.h"

#include <atomic>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "rikka/channel/packet.h"
#include "rikka/ozone/gpu/surface_connector.h"

namespace rikka {

uint32_t Surface::NextBufferId() {
  static std::atomic<uint32_t> last = 0;
  return ++last;
}

Surface::Pending::Pending(uint32_t frame,
                          LatchedCallback on_latched,
                          PresentedCallback on_presented)
    : frame(frame), on_latched(std::move(on_latched)), on_presented(std::move(on_presented)) {}
Surface::Pending::Pending(Pending&&) = default;
Surface::Pending& Surface::Pending::operator=(Pending&&) = default;
Surface::Pending::~Pending() = default;

Surface::Surface(SurfaceConnector& connector, gfx::AcceleratedWidget widget) {
  std::optional<SocketPair> sockets = CreateSocketPair();
  if (!sockets) {
    return;
  }
  channel_ = std::make_unique<Channel>(
      std::move(sockets->ours),
      base::BindRepeating(&Surface::OnPacket, base::Unretained(this)),
      base::BindOnce(&Surface::OnClosed, base::Unretained(this)));
  connector.OpenSurface(static_cast<uint32_t>(widget), std::move(sockets->theirs));
}

Surface::~Surface() = default;

void Surface::Register(const engine::FromSurface& buffer, Packet packet) {
  if (channel_) {
    packet.body = buffer.SerializeAsString();
    channel_->Send(std::move(packet));
  }
}

void Surface::Drop(uint32_t buffer) {
  if (channel_) {
    engine::FromSurface message;
    message.mutable_buffer_dropped()->set_buffer(buffer);
    channel_->Send(Packet(message));
  }
}

void Surface::Show(engine::FromSurface frame,
                   gfx::GpuFenceHandle fence,
                   LatchedCallback on_latched,
                   PresentedCallback on_presented) {
  if (!channel_) {
    std::move(on_latched).Run(false, gfx::GpuFenceHandle());
    std::move(on_presented).Run(gfx::PresentationFeedback::Failure());
    return;
  }
  frame.mutable_frame()->set_frame(++last_frame_);
  Packet packet;
  if (!fence.is_null()) {
    frame.mutable_frame()->set_fence_fd(packet.Attach(fence.Release()));
  }
  packet.body = frame.SerializeAsString();
  pending_.emplace_back(last_frame_, std::move(on_latched), std::move(on_presented));
  channel_->Send(std::move(packet));
}

void Surface::OnPacket(Packet packet) {
  engine::ToSurface message;
  if (!message.ParseFromString(packet.body)) {
    LOG(ERROR) << "failed to parse a message about a surface";
    return;
  }
  if (message.has_latched()) {
    for (Pending& pending : pending_) {
      if (pending.frame == message.latched().frame() && pending.on_latched) {
        gfx::GpuFenceHandle release;
        if (message.latched().has_release_fd()) {
          release.Adopt(packet.Take(message.latched().release_fd()));
        }
        std::move(pending.on_latched).Run(true, std::move(release));
        break;
      }
    }
    return;
  }
  if (!message.has_presented()) {
    return;
  }
  while (!pending_.empty() && pending_.front().frame <= message.presented().frame()) {
    Pending pending = std::move(pending_.front());
    pending_.pop_front();
    const bool shown = pending.frame == message.presented().frame() && message.presented().time();
    if (pending.on_latched) {
      std::move(pending.on_latched).Run(true, gfx::GpuFenceHandle());
    }
    std::move(pending.on_presented)
        .Run(shown ? gfx::PresentationFeedback(
                         base::TimeTicks() + base::Nanoseconds(static_cast<int64_t>(
                                                 message.presented().time())),
                         base::Nanoseconds(static_cast<int64_t>(message.presented().refresh())),
                         gfx::PresentationFeedback::kVSync |
                             gfx::PresentationFeedback::kHWClock)
                   : gfx::PresentationFeedback::Failure());
  }
}

void Surface::OnClosed() {
  channel_.reset();
  for (Pending& pending : std::exchange(pending_, {})) {
    if (pending.on_latched) {
      std::move(pending.on_latched).Run(false, gfx::GpuFenceHandle());
    }
    std::move(pending.on_presented).Run(gfx::PresentationFeedback::Failure());
  }
}

}  // namespace rikka
