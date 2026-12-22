#include "rikka/ozone/gpu/surface_connector.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace rikka {

SurfaceConnector::SurfaceConnector()
    : runner_(base::SingleThreadTaskRunner::GetCurrentDefault()) {
  weak_this_ = weak_factory_.GetWeakPtr();
}

SurfaceConnector::~SurfaceConnector() = default;

void SurfaceConnector::Bind(mojo::PendingReceiver<mojom::SurfaceConnector> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void SurfaceConnector::Connect(mojo::PendingRemote<mojom::SurfaceHost> host) {
  host_.reset();
  host_.Bind(std::move(host));
  for (Opened& opened : std::exchange(waiting_, {})) {
    Forward(std::move(opened));
  }
}

void SurfaceConnector::OpenSurface(uint32_t view, base::ScopedFD socket) {
  runner_->PostTask(FROM_HERE, base::BindOnce(&SurfaceConnector::Forward, weak_this_,
                                              Opened{view, std::move(socket)}));
}

void SurfaceConnector::Forward(Opened opened) {
  if (!host_) {
    waiting_.push_back(std::move(opened));
    return;
  }
  host_->OpenSurface(opened.view, mojo::PlatformHandle(std::move(opened.socket)));
}

}  // namespace rikka
