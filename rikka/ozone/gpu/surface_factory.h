#ifndef RIKKA_OZONE_GPU_SURFACE_FACTORY_H_
#define RIKKA_OZONE_GPU_SURFACE_FACTORY_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/memory/raw_ref.h"
#include "ui/ozone/public/surface_factory_ozone.h"

namespace rikka {

class SurfaceConnector;

// What Chromium draws into: buffers of the host's GPU, or memory without one.
class SurfaceFactory : public ui::SurfaceFactoryOzone {
 public:
  explicit SurfaceFactory(SurfaceConnector& connector);
  SurfaceFactory(const SurfaceFactory&) = delete;
  SurfaceFactory& operator=(const SurfaceFactory&) = delete;
  ~SurfaceFactory() override;

  // ui::SurfaceFactoryOzone:
  std::vector<gl::GLImplementationParts> GetAllowedGLImplementations() override;
  ui::GLOzone* GetGLOzone(const gl::GLImplementationParts& implementation) override;
  std::unique_ptr<ui::SurfaceOzoneCanvas> CreateCanvasForWidget(
      gfx::AcceleratedWidget widget) override;
  scoped_refptr<gfx::NativePixmap> CreateNativePixmap(
      gfx::AcceleratedWidget widget,
      gpu::VulkanDeviceQueue* device_queue,
      gfx::Size size,
      viz::SharedImageFormat format,
      gfx::BufferUsage usage,
      std::optional<gfx::Size> framebuffer_size) override;
  bool CanCreateNativePixmapForFormat(viz::SharedImageFormat format) override;
  scoped_refptr<gfx::NativePixmap> CreateNativePixmapFromHandle(
      gfx::AcceleratedWidget widget,
      gfx::Size size,
      viz::SharedImageFormat format,
      gfx::NativePixmapHandle handle) override;

 private:
  const raw_ref<SurfaceConnector> connector_;
  std::unique_ptr<ui::GLOzone> gl_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_SURFACE_FACTORY_H_
