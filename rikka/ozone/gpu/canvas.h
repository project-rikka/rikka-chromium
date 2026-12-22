#ifndef RIKKA_OZONE_GPU_CANVAS_H_
#define RIKKA_OZONE_GPU_CANVAS_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "rikka/ozone/gpu/surface.h"
#include "third_party/skia/include/core/SkRefCnt.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/ozone/public/surface_ozone_canvas.h"

class SkSurface;

namespace rikka {

class SurfaceConnector;

// Shows what the processor drew for a view when no GPU is used.
class Canvas : public ui::SurfaceOzoneCanvas {
 public:
  Canvas(SurfaceConnector& connector, gfx::AcceleratedWidget widget);
  Canvas(const Canvas&) = delete;
  Canvas& operator=(const Canvas&) = delete;
  ~Canvas() override;

  // ui::SurfaceOzoneCanvas:
  SkCanvas* GetCanvas() override;
  void ResizeCanvas(const gfx::Size& viewport_size, float scale) override;
  void PresentCanvas(const gfx::Rect& damage) override;
  std::unique_ptr<gfx::VSyncProvider> CreateVSyncProvider() override;
  bool SupportsAsyncBufferSwap() const override;
  void OnSwapBuffers(SwapBuffersCallback swap_ack_callback, gfx::FrameData data) override;
  int MaxFramesPending() const override;

 private:
  class Buffer;

  void OnLatched(size_t buffer, bool taken, gfx::GpuFenceHandle release);

  Surface surface_;
  gfx::Size size_;
  // The picture that Chromium repaints in parts; buffers take over what changed since they were last shown.
  sk_sp<SkSurface> picture_;
  std::vector<std::unique_ptr<Buffer>> buffers_;
  std::optional<size_t> drawn_;
  std::optional<size_t> latched_;
  gfx::Rect damage_;
  SwapBuffersCallback on_swapped_;
  base::WeakPtrFactory<Canvas> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_CANVAS_H_
