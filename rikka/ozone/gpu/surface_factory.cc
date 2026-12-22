#include "rikka/ozone/gpu/surface_factory.h"

#include <utility>

#include "rikka/ozone/gpu/canvas.h"
#include "rikka/ozone/gpu/pixmap.h"
#include "rikka/ozone/gpu/presenter.h"
#include "rikka/ozone/gpu/render_device.h"
#include "ui/gfx/linux/gbm_buffer.h"
#include "ui/gfx/linux/gbm_util.h"
#include "ui/gfx/native_pixmap_handle.h"
#include "ui/gl/gl_bindings.h"
#include "ui/gl/gl_display.h"
#include "ui/gl/gl_surface_egl.h"
#include "ui/ozone/common/egl_util.h"
#include "ui/ozone/common/gl_ozone_egl.h"
#include "ui/ozone/common/native_pixmap_egl_binding.h"
#include "ui/ozone/public/native_pixmap_usage_utils.h"

namespace rikka {

namespace {

class GlPlatform : public ui::GLOzoneEGL {
 public:
  explicit GlPlatform(SurfaceConnector& connector) : connector_(connector) {}

  // ui::GLOzoneEGL:
  bool CanImportNativePixmap(viz::SharedImageFormat format) override {
    return gl::GLSurfaceEGL::GetGLDisplayEGL()->ext->b_EGL_EXT_image_dma_buf_import &&
           ui::NativePixmapEGLBinding::IsSharedImageFormatSupported(format);
  }
  std::unique_ptr<ui::NativePixmapGLBinding> ImportNativePixmap(
      scoped_refptr<gfx::NativePixmap> pixmap,
      viz::SharedImageFormat format,
      std::optional<int> plane_index,
      gfx::Size size,
      const gfx::ColorSpace& color_space,
      GLenum target,
      GLuint texture_id) override {
    return ui::NativePixmapEGLBinding::Create(std::move(pixmap), format, plane_index, size,
                                              color_space, target, texture_id);
  }
  // Views are shown by presenters alone.
  scoped_refptr<gl::GLSurface> CreateViewGLSurface(gl::GLDisplay* display,
                                                   gfx::AcceleratedWidget window) override {
    return nullptr;
  }
  scoped_refptr<gl::Presenter> CreateSurfacelessViewGLSurface(
      gl::GLDisplay* display,
      gfx::AcceleratedWidget window) override {
    if (!RenderDevice::Get().gbm()) {
      return nullptr;
    }
    return base::MakeRefCounted<Presenter>(*connector_, window);
  }
  scoped_refptr<gl::GLSurface> CreateOffscreenGLSurface(gl::GLDisplay* display,
                                                        const gfx::Size& size) override {
    auto* egl = display->GetAs<gl::GLDisplayEGL>();
    if (egl->IsEGLSurfacelessContextSupported() && size.IsEmpty()) {
      return gl::InitializeGLSurface(base::MakeRefCounted<gl::SurfacelessEGL>(egl, size));
    }
    return gl::InitializeGLSurface(base::MakeRefCounted<gl::PbufferGLSurfaceEGL>(egl, size));
  }

 protected:
  gl::EGLDisplayPlatform GetNativeDisplay() override {
    return gl::EGLDisplayPlatform(EGL_DEFAULT_DISPLAY);
  }
  bool LoadGLES2Bindings(const gl::GLImplementationParts& implementation) override {
    return ui::LoadDefaultEGLGLES2Bindings(implementation);
  }

 private:
  const raw_ref<SurfaceConnector> connector_;
};

}  // namespace

SurfaceFactory::SurfaceFactory(SurfaceConnector& connector)
    : connector_(connector), gl_(std::make_unique<GlPlatform>(connector)) {}

SurfaceFactory::~SurfaceFactory() = default;

std::vector<gl::GLImplementationParts> SurfaceFactory::GetAllowedGLImplementations() {
  // Vulkan needs no window system, and every driver that the host supports offers it.
  return {gl::GLImplementationParts(gl::ANGLEImplementation::kVulkan)};
}

ui::GLOzone* SurfaceFactory::GetGLOzone(const gl::GLImplementationParts& implementation) {
  return implementation.gl == gl::kGLImplementationEGLANGLE ? gl_.get() : nullptr;
}

std::unique_ptr<ui::SurfaceOzoneCanvas> SurfaceFactory::CreateCanvasForWidget(
    gfx::AcceleratedWidget widget) {
  return std::make_unique<Canvas>(*connector_, widget);
}

scoped_refptr<gfx::NativePixmap> SurfaceFactory::CreateNativePixmap(
    gfx::AcceleratedWidget widget,
    gpu::VulkanDeviceQueue* device_queue,
    gfx::Size size,
    viz::SharedImageFormat format,
    gfx::BufferUsage usage,
    std::optional<gfx::Size> framebuffer_size) {
  std::unique_ptr<ui::GbmBuffer> buffer = RenderDevice::Get().Allocate(
      size, format,
      ui::NativePixmapUsageToGbmFlags(ui::BufferUsageToNativePixmapUsage(usage)));
  if (!buffer) {
    return nullptr;
  }
  return base::MakeRefCounted<Pixmap>(size, format, buffer->ExportHandle());
}

bool SurfaceFactory::CanCreateNativePixmapForFormat(viz::SharedImageFormat format) {
  return RenderDevice::Get().gbm() && RenderDevice::Get().Supports(format);
}

scoped_refptr<gfx::NativePixmap> SurfaceFactory::CreateNativePixmapFromHandle(
    gfx::AcceleratedWidget widget,
    gfx::Size size,
    viz::SharedImageFormat format,
    gfx::NativePixmapHandle handle) {
  return base::MakeRefCounted<Pixmap>(size, format, std::move(handle));
}

}  // namespace rikka
