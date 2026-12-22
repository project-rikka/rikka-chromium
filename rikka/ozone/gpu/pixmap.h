#ifndef RIKKA_OZONE_GPU_PIXMAP_H_
#define RIKKA_OZONE_GPU_PIXMAP_H_

#include <cstdint>

#include "base/callback_list.h"
#include "ui/gfx/linux/native_pixmap_dmabuf.h"

namespace rikka {

// A buffer of the GPU that surfaces can show.
class Pixmap : public gfx::NativePixmapDmaBuf {
 public:
  Pixmap(const gfx::Size& size, viz::SharedImageFormat format, gfx::NativePixmapHandle handle);

  // Unique among the buffers of the process and never zero.
  uint32_t id() const { return id_; }

  // Runs the callback when the pixmap is destroyed, for as long as the subscription is kept.
  base::CallbackListSubscription OnDestroyed(base::OnceCallback<void(uint32_t)> callback);

  // gfx::NativePixmap:
  uint32_t GetUniqueId() const override;

 private:
  ~Pixmap() override;

  const uint32_t id_;
  base::OnceCallbackList<void(uint32_t)> on_destroyed_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_PIXMAP_H_
