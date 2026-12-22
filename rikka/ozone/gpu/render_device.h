#ifndef RIKKA_OZONE_GPU_RENDER_DEVICE_H_
#define RIKKA_OZONE_GPU_RENDER_DEVICE_H_

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/no_destructor.h"
#include "components/viz/common/resources/shared_image_format.h"
#include "ui/gfx/geometry/size.h"

namespace ui {
class GbmBuffer;
class GbmDevice;
}  // namespace ui

namespace rikka {

// The GPU on which the host shows views and the buffer formats it can show. The host names both in the environment,
// where every process of the engine finds them: RIKKA_ENGINE_RENDER_NODE is a path, RIKKA_ENGINE_FORMATS lists
// `format:modifier` in hexadecimal, separated by commas. Without them views are drawn in software.
class RenderDevice {
 public:
  static RenderDevice& Get();

  RenderDevice(const RenderDevice&) = delete;
  RenderDevice& operator=(const RenderDevice&) = delete;

  bool is_available() const { return !node_.empty() && !modifiers_.empty(); }
  bool Supports(viz::SharedImageFormat format) const;

  // Opens the device, which the GPU process does before it enters its sandbox.
  void Open();

  // The device to allocate on, or null if there is none or it is not open.
  ui::GbmDevice* gbm() const { return gbm_.get(); }

  std::unique_ptr<ui::GbmBuffer> Allocate(const gfx::Size& size,
                                          viz::SharedImageFormat format,
                                          uint32_t gbm_flags) const;

 private:
  friend class base::NoDestructor<RenderDevice>;

  RenderDevice();
  ~RenderDevice();

  std::string node_;
  std::map<uint32_t, std::vector<uint64_t>> modifiers_;
  std::unique_ptr<ui::GbmDevice> gbm_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_RENDER_DEVICE_H_
