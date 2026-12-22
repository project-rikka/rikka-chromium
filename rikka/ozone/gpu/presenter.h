#ifndef RIKKA_OZONE_GPU_PRESENTER_H_
#define RIKKA_OZONE_GPU_PRESENTER_H_

#include <cstdint>
#include <map>
#include <optional>

#include "base/callback_list.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "rikka/ozone/gpu/surface.h"
#include "ui/gfx/overlay_plane_data.h"
#include "ui/gl/presenter.h"

namespace rikka {

class Pixmap;
class SurfaceConnector;

// Shows what the GPU drew for a view.
class Presenter : public gl::Presenter {
 public:
  Presenter(SurfaceConnector& connector, gfx::AcceleratedWidget widget);
  Presenter(const Presenter&) = delete;
  Presenter& operator=(const Presenter&) = delete;

  // gl::Presenter:
  bool SupportsPlaneGpuFences() const override;
  bool Resize(const gfx::Size& size,
              float scale_factor,
              const gfx::ColorSpace& color_space,
              bool has_alpha) override;
  bool ScheduleOverlayPlane(gl::OverlayImage image,
                            gfx::GpuFenceHandle gpu_fence,
                            const gfx::OverlayPlaneData& overlay_plane_data) override;
  void Present(SwapCompletionCallback completion_callback,
               PresentationCallback presentation_callback,
               gfx::FrameData data) override;

 private:
  struct Plane {
    Plane(scoped_refptr<Pixmap> pixmap,
          gfx::GpuFenceHandle fence,
          const gfx::OverlayPlaneData& data);
    Plane(Plane&&);
    Plane& operator=(Plane&&);
    ~Plane();

    scoped_refptr<Pixmap> pixmap;
    gfx::GpuFenceHandle fence;
    gfx::OverlayPlaneData data;
  };

  ~Presenter() override;

  // Tells the host of the buffer once, and of its end.
  bool Register(Pixmap& pixmap);
  void OnPixmapDestroyed(uint32_t buffer);

  Surface surface_;
  std::optional<Plane> plane_;
  std::map<uint32_t, base::CallbackListSubscription> registered_;
  base::WeakPtrFactory<Presenter> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_PRESENTER_H_
