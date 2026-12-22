#include "ui/gfx/linux/client_native_pixmap_factory_dmabuf.h"

namespace ui {

// Named by the list of platforms that //ui/ozone generates.
gfx::ClientNativePixmapFactory* CreateClientNativePixmapFactoryRikka() {
  return gfx::CreateClientNativePixmapFactoryDmabuf();
}

}  // namespace ui
