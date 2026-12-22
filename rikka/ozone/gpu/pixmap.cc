#include "rikka/ozone/gpu/pixmap.h"

#include <utility>

#include "rikka/ozone/gpu/surface.h"

namespace rikka {

Pixmap::Pixmap(const gfx::Size& size,
               viz::SharedImageFormat format,
               gfx::NativePixmapHandle handle)
    : gfx::NativePixmapDmaBuf(size, format, std::move(handle)), id_(Surface::NextBufferId()) {}

Pixmap::~Pixmap() {
  on_destroyed_.Notify(id_);
}

base::CallbackListSubscription Pixmap::OnDestroyed(
    base::OnceCallback<void(uint32_t)> callback) {
  return on_destroyed_.Add(std::move(callback));
}

uint32_t Pixmap::GetUniqueId() const {
  return id_;
}

}  // namespace rikka
