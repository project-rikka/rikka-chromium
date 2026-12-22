#ifndef RIKKA_BLOCKING_BLOCKING_FACTORY_H_
#define RIKKA_BLOCKING_BLOCKING_FACTORY_H_

#include <cstdint>
#include <string>

#include "base/functional/callback.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace network {
class URLLoaderFactoryBuilder;
}  // namespace network

namespace url {
class Origin;
}  // namespace url

namespace rikka {

// Stands before the network for one document and keeps back what the rules name. It works off the UI thread and
// lasts as long as anyone may load through it.
class BlockingFactory : public network::mojom::URLLoaderFactory {
 public:
  // Puts a factory in the way of what the frame loads, or of its own document if `navigation`, unless blocking does
  // not apply. The initiator is the origin of who loads.
  static void Install(content::RenderFrameHost* frame,
                      bool navigation,
                      const url::Origin& initiator,
                      network::URLLoaderFactoryBuilder& builder);

  BlockingFactory(std::string source,
                  base::RepeatingClosure on_blocked,
                  mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
                  mojo::PendingRemote<network::mojom::URLLoaderFactory> target);
  BlockingFactory(const BlockingFactory&) = delete;
  BlockingFactory& operator=(const BlockingFactory&) = delete;
  ~BlockingFactory() override;

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) override;
  void Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver) override;

 private:
  void DeleteIfUnused();

  const std::string source_;
  const base::RepeatingClosure on_blocked_;
  mojo::ReceiverSet<network::mojom::URLLoaderFactory> receivers_;
  mojo::Remote<network::mojom::URLLoaderFactory> target_;
};

}  // namespace rikka

#endif  // RIKKA_BLOCKING_BLOCKING_FACTORY_H_
