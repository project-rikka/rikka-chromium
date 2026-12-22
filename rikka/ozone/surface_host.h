#ifndef RIKKA_OZONE_SURFACE_HOST_H_
#define RIKKA_OZONE_SURFACE_HOST_H_

#include "mojo/public/cpp/bindings/receiver.h"
#include "rikka/ozone/mojom/surface.mojom.h"
#include "ui/ozone/public/gpu_platform_support_host.h"

namespace rikka {

// Passes the sockets on which the GPU process draws views from there to the host.
class SurfaceHost : public ui::GpuPlatformSupportHost, public mojom::SurfaceHost {
 public:
  SurfaceHost();
  SurfaceHost(const SurfaceHost&) = delete;
  SurfaceHost& operator=(const SurfaceHost&) = delete;
  ~SurfaceHost() override;

  // ui::GpuPlatformSupportHost:
  void OnChannelDestroyed(int host_id) override;
  void OnGpuServiceLaunched(int host_id,
                            GpuHostBindInterfaceCallback binder,
                            GpuHostTerminateCallback terminate_callback) override;

  // mojom::SurfaceHost:
  void OpenSurface(uint32_t view, mojo::PlatformHandle socket) override;

 private:
  int host_id_ = -1;
  mojo::Receiver<mojom::SurfaceHost> receiver_{this};
};

}  // namespace rikka

#endif  // RIKKA_OZONE_SURFACE_HOST_H_
