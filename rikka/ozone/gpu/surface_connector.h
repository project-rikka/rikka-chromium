#ifndef RIKKA_OZONE_GPU_SURFACE_CONNECTOR_H_
#define RIKKA_OZONE_GPU_SURFACE_CONNECTOR_H_

#include <cstdint>
#include <vector>

#include "base/files/scoped_file.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "rikka/ozone/mojom/surface.mojom.h"

namespace rikka {

// Brings the host's ends of surface sockets from the GPU process to the browser process.
class SurfaceConnector : public mojom::SurfaceConnector {
 public:
  SurfaceConnector();
  SurfaceConnector(const SurfaceConnector&) = delete;
  SurfaceConnector& operator=(const SurfaceConnector&) = delete;
  ~SurfaceConnector() override;

  void Bind(mojo::PendingReceiver<mojom::SurfaceConnector> receiver);

  // May be called on any thread and before the browser process connects.
  void OpenSurface(uint32_t view, base::ScopedFD socket);

  // mojom::SurfaceConnector:
  void Connect(mojo::PendingRemote<mojom::SurfaceHost> host) override;

 private:
  struct Opened {
    uint32_t view;
    base::ScopedFD socket;
  };

  void Forward(Opened opened);

  const scoped_refptr<base::SingleThreadTaskRunner> runner_;
  std::vector<Opened> waiting_;
  mojo::Receiver<mojom::SurfaceConnector> receiver_{this};
  mojo::Remote<mojom::SurfaceHost> host_;
  base::WeakPtr<SurfaceConnector> weak_this_;
  base::WeakPtrFactory<SurfaceConnector> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_OZONE_GPU_SURFACE_CONNECTOR_H_
