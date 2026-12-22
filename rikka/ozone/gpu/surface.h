#ifndef RIKKA_OZONE_GPU_SURFACE_H_
#define RIKKA_OZONE_GPU_SURFACE_H_

#include <cstdint>
#include <memory>

#include "base/containers/circular_deque.h"
#include "base/files/scoped_file.h"
#include "base/functional/callback.h"
#include "rikka/channel/channel.h"
#include "rikka/protocol/surface.pb.h"
#include "ui/gfx/gpu_fence_handle.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/gfx/presentation_feedback.h"

namespace rikka {

class SurfaceConnector;

// The frames of one view on their way to the host. A surface belongs to the sequence that creates it.
class Surface {
 public:
  // The host took up the frame; the buffer of the one before is free once the fence passes. A host that has gone
  // takes up nothing.
  using LatchedCallback = base::OnceCallback<void(bool taken, gfx::GpuFenceHandle release)>;
  using PresentedCallback = base::OnceCallback<void(const gfx::PresentationFeedback&)>;

  static uint32_t NextBufferId();

  Surface(SurfaceConnector& connector, gfx::AcceleratedWidget widget);
  Surface(const Surface&) = delete;
  Surface& operator=(const Surface&) = delete;
  ~Surface();

  void Register(const engine::FromSurface& buffer, Packet packet);
  void Drop(uint32_t buffer);

  // Shows a frame whose number the surface fills in.
  void Show(engine::FromSurface frame,
            gfx::GpuFenceHandle fence,
            LatchedCallback on_latched,
            PresentedCallback on_presented);

 private:
  struct Pending {
    Pending(uint32_t frame, LatchedCallback on_latched, PresentedCallback on_presented);
    Pending(Pending&&);
    Pending& operator=(Pending&&);
    ~Pending();

    uint32_t frame;
    LatchedCallback on_latched;
    PresentedCallback on_presented;
  };

  void OnPacket(Packet packet);
  void OnClosed();

  uint32_t last_frame_ = 0;
  std::unique_ptr<Channel> channel_;
  // Oldest first. A frame leaves when it was presented, or a later one was.
  base::circular_deque<Pending> pending_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_SURFACE_H_
