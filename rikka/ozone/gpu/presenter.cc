#include "rikka/ozone/gpu/presenter.h"

#include <unistd.h>

#include <utility>

#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"
#include "rikka/ozone/gpu/pixmap.h"
#include "ui/gfx/frame_data.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/linux/drm_util_linux.h"
#include "ui/gfx/swap_result.h"

namespace rikka {

namespace {

void ToMessage(const gfx::Rect& rect, engine::Rect& message) {
  message.set_x(rect.x());
  message.set_y(rect.y());
  message.set_width(static_cast<uint32_t>(rect.width()));
  message.set_height(static_cast<uint32_t>(rect.height()));
}

}  // namespace

Presenter::Plane::Plane(scoped_refptr<Pixmap> pixmap,
                        gfx::GpuFenceHandle fence,
                        const gfx::OverlayPlaneData& data)
    : pixmap(std::move(pixmap)), fence(std::move(fence)), data(data) {}
Presenter::Plane::Plane(Plane&&) = default;
Presenter::Plane& Presenter::Plane::operator=(Plane&&) = default;
Presenter::Plane::~Plane() = default;

Presenter::Presenter(SurfaceConnector& connector, gfx::AcceleratedWidget widget)
    : surface_(connector, widget) {}

Presenter::~Presenter() = default;

bool Presenter::SupportsPlaneGpuFences() const {
  return true;
}

bool Presenter::Resize(const gfx::Size& size,
                       float scale_factor,
                       const gfx::ColorSpace& color_space,
                       bool has_alpha) {
  return true;
}

bool Presenter::ScheduleOverlayPlane(gl::OverlayImage image,
                                     gfx::GpuFenceHandle gpu_fence,
                                     const gfx::OverlayPlaneData& overlay_plane_data) {
  // The overlay manager offers no candidates, so a frame is the one plane that Chromium composed.
  if (!image || plane_) {
    return false;
  }
  // Every pixmap comes from SurfaceFactory.
  plane_.emplace(base::WrapRefCounted(static_cast<Pixmap*>(image.get())), std::move(gpu_fence),
                 overlay_plane_data);
  return true;
}

void Presenter::Present(SwapCompletionCallback completion_callback,
                        PresentationCallback presentation_callback,
                        gfx::FrameData data) {
  std::optional<Plane> plane = std::exchange(plane_, std::nullopt);
  if (!plane || !Register(*plane->pixmap)) {
    std::move(completion_callback).Run(gfx::SwapCompletionResult(gfx::SwapResult::SWAP_FAILED));
    std::move(presentation_callback).Run(gfx::PresentationFeedback::Failure());
    return;
  }

  engine::FromSurface message;
  engine::SurfaceFrame* frame = message.mutable_frame();
  frame->set_buffer(plane->pixmap->id());
  ToMessage(plane->data.damage_rect, *frame->mutable_damage());

  surface_.Show(std::move(message), std::move(plane->fence),
                base::BindOnce(
                    [](SwapCompletionCallback callback, bool taken, gfx::GpuFenceHandle release) {
                      std::move(callback).Run(gfx::SwapCompletionResult(
                          taken ? gfx::SwapResult::SWAP_ACK : gfx::SwapResult::SWAP_FAILED,
                          std::move(release)));
                    },
                    std::move(completion_callback)),
                std::move(presentation_callback));
}

bool Presenter::Register(Pixmap& pixmap) {
  if (registered_.contains(pixmap.id())) {
    return true;
  }
  engine::FromSurface message;
  engine::SurfaceBuffer* buffer = message.mutable_buffer();
  buffer->set_buffer(pixmap.id());
  buffer->set_width(static_cast<uint32_t>(pixmap.GetBufferSize().width()));
  buffer->set_height(static_cast<uint32_t>(pixmap.GetBufferSize().height()));
  engine::SurfaceBuffer::Dmabuf* dmabuf = buffer->mutable_dmabuf();
  dmabuf->set_format(static_cast<uint32_t>(
      ui::GetFourCCFormatFromSharedImageFormat(pixmap.GetSharedImageFormat())));
  dmabuf->set_modifier(pixmap.GetFormatModifier());
  Packet packet;
  for (size_t index = 0; index < pixmap.GetNumberOfPlanes(); ++index) {
    base::ScopedFD fd(HANDLE_EINTR(dup(pixmap.GetDmaBufFd(index))));
    if (!fd.is_valid()) {
      PLOG(ERROR) << "failed to share a buffer";
      return false;
    }
    engine::SurfaceBuffer::Plane* plane = dmabuf->add_planes();
    plane->set_fd(packet.Attach(std::move(fd)));
    plane->set_offset(static_cast<uint32_t>(pixmap.GetDmaBufOffset(index)));
    plane->set_stride(pixmap.GetDmaBufPitch(index));
  }
  surface_.Register(message, std::move(packet));
  registered_.emplace(pixmap.id(),
                      pixmap.OnDestroyed(base::BindOnce(&Presenter::OnPixmapDestroyed,
                                                        weak_factory_.GetWeakPtr())));
  return true;
}

void Presenter::OnPixmapDestroyed(uint32_t buffer) {
  registered_.erase(buffer);
  surface_.Drop(buffer);
}

}  // namespace rikka
