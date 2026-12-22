#include "rikka/ozone/surface_host.h"

#include <utility>

#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "rikka/channel/host_connection.h"

namespace rikka {

SurfaceHost::SurfaceHost() = default;
SurfaceHost::~SurfaceHost() = default;

void SurfaceHost::OnChannelDestroyed(int host_id) {
  if (host_id == host_id_) {
    receiver_.reset();
  }
}

void SurfaceHost::OnGpuServiceLaunched(int host_id,
                                       GpuHostBindInterfaceCallback binder,
                                       GpuHostTerminateCallback terminate_callback) {
  host_id_ = host_id;
  receiver_.reset();
  mojo::Remote<mojom::SurfaceConnector> connector;
  binder.Run(mojom::SurfaceConnector::Name_,
             connector.BindNewPipeAndPassReceiver().PassPipe());
  connector->Connect(receiver_.BindNewPipeAndPassRemote());
}

void SurfaceHost::OpenSurface(uint32_t view, mojo::PlatformHandle socket) {
  if (!socket.is_valid_fd()) {
    return;
  }
  engine::FromEngine message;
  message.mutable_surface_opened()->set_view(view);
  message.mutable_surface_opened()->set_fd(0);
  Packet packet(message);
  packet.Attach(socket.TakeFD());
  HostConnection::Get().Send(std::move(packet));
}

}  // namespace rikka
