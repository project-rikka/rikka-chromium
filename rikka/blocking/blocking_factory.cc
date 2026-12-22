#include "rikka/blocking/blocking_factory.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "net/base/data_url.h"
#include "net/base/net_errors.h"
#include "net/base/request_priority.h"
#include "net/http/http_response_headers.h"
#include "net/url_request/redirect_info.h"
#include "rikka/blocking/blocker.h"
#include "rikka/hooks/hooks.h"
#include "services/network/public/cpp/http_request_headers_update_params.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/early_hints.mojom.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace rikka {

namespace {

// The request types of filter lists. Empty for what they do not name, which always loads.
std::string_view KindOf(network::mojom::RequestDestination destination) {
  using Destination = network::mojom::RequestDestination;
  switch (destination) {
    case Destination::kEmpty:
    case Destination::kJson:
    case Destination::kText:
      return "xmlhttprequest";
    case Destination::kAudio:
    case Destination::kTrack:
    case Destination::kVideo:
      return "media";
    case Destination::kFont:
      return "font";
    case Destination::kEmbed:
    case Destination::kObject:
      return "object";
    case Destination::kFencedframe:
    case Destination::kFrame:
    case Destination::kIframe:
      return "subdocument";
    case Destination::kImage:
      return "image";
    case Destination::kReport:
      return "ping";
    case Destination::kAudioWorklet:
    case Destination::kPaintWorklet:
    case Destination::kScript:
    case Destination::kServiceWorker:
    case Destination::kSharedWorker:
    case Destination::kWorker:
      return "script";
    case Destination::kStyle:
    case Destination::kXslt:
      return "stylesheet";
    default:
      return {};
  }
}

void Refuse(mojo::PendingRemote<network::mojom::URLLoaderClient> client) {
  network::URLLoaderCompletionStatus status(net::ERR_BLOCKED_BY_CLIENT);
  status.should_collapse_initiator = true;
  mojo::Remote<network::mojom::URLLoaderClient>(std::move(client))->OnComplete(status);
}

// Passes a load on and ends it when a server on the way sends it where the rules let nothing go.
class CheckedLoad : public network::mojom::URLLoader, public network::mojom::URLLoaderClient {
 public:
  using AllowsCallback = base::RepeatingCallback<bool(const GURL& url)>;

  // Deletes itself once either side is through with it.
  CheckedLoad(AllowsCallback allows,
              mojo::PendingReceiver<network::mojom::URLLoader> loader,
              mojo::PendingRemote<network::mojom::URLLoaderClient> client)
      : allows_(std::move(allows)), receiver_(this, std::move(loader)), client_(std::move(client)) {
    receiver_.set_disconnect_handler(base::BindOnce(&CheckedLoad::End, base::Unretained(this)));
    client_.set_disconnect_handler(base::BindOnce(&CheckedLoad::End, base::Unretained(this)));
  }
  CheckedLoad(const CheckedLoad&) = delete;
  CheckedLoad& operator=(const CheckedLoad&) = delete;

  mojo::PendingReceiver<network::mojom::URLLoader> TakeLoader() {
    return target_.BindNewPipeAndPassReceiver();
  }

  mojo::PendingRemote<network::mojom::URLLoaderClient> TakeClient() {
    mojo::PendingRemote<network::mojom::URLLoaderClient> client =
        target_client_.BindNewPipeAndPassRemote();
    target_client_.set_disconnect_handler(
        base::BindOnce(&CheckedLoad::End, base::Unretained(this)));
    return client;
  }

  // network::mojom::URLLoader:
  void FollowRedirect(network::HttpRequestHeadersUpdateParams headers,
                      const std::optional<GURL>& new_url) override {
    target_->FollowRedirect(std::move(headers), new_url);
  }
  void SetPriority(net::RequestPriority priority, int32_t intra_priority_value) override {
    target_->SetPriority(priority, intra_priority_value);
  }

  // network::mojom::URLLoaderClient:
  void OnReceiveEarlyHints(network::mojom::EarlyHintsPtr hints) override {
    client_->OnReceiveEarlyHints(std::move(hints));
  }
  void OnReceiveResponse(network::mojom::URLResponseHeadPtr head,
                         mojo::ScopedDataPipeConsumerHandle body,
                         std::optional<mojo_base::BigBuffer> cached_metadata) override {
    client_->OnReceiveResponse(std::move(head), std::move(body), std::move(cached_metadata));
  }
  void OnReceiveRedirect(const net::RedirectInfo& redirect,
                         network::mojom::URLResponseHeadPtr head) override {
    if (!allows_.Run(redirect.new_url)) {
      Refuse(client_.Unbind());
      End();
      return;
    }
    client_->OnReceiveRedirect(redirect, std::move(head));
  }
  void OnUploadProgress(int64_t current_position,
                        int64_t total_size,
                        OnUploadProgressCallback callback) override {
    client_->OnUploadProgress(current_position, total_size, std::move(callback));
  }
  void OnTransferSizeUpdated(int32_t transfer_size_diff) override {
    client_->OnTransferSizeUpdated(transfer_size_diff);
  }
  void OnComplete(const network::URLLoaderCompletionStatus& status) override {
    client_->OnComplete(status);
    End();
  }

 private:
  ~CheckedLoad() override = default;

  void End() { delete this; }

  const AllowsCallback allows_;
  mojo::Receiver<network::mojom::URLLoader> receiver_;
  mojo::Remote<network::mojom::URLLoaderClient> client_;
  mojo::Remote<network::mojom::URLLoader> target_;
  mojo::Receiver<network::mojom::URLLoaderClient> target_client_{this};
};

// Answers with the content of the data: address, and refuses when that is not possible.
void Replace(const std::string& replacement,
             mojo::PendingRemote<network::mojom::URLLoaderClient> pending) {
  std::string type;
  std::string charset;
  std::string content;
  mojo::ScopedDataPipeProducerHandle producer;
  mojo::ScopedDataPipeConsumerHandle consumer;
  if (!net::DataURL::Parse(GURL(replacement), &type, &charset, &content) ||
      mojo::CreateDataPipe(static_cast<uint32_t>(std::max<size_t>(content.size(), 1)), producer,
                           consumer) != MOJO_RESULT_OK ||
      producer->WriteAllData(base::as_byte_span(content)) != MOJO_RESULT_OK) {
    Refuse(std::move(pending));
    return;
  }
  producer.reset();

  auto head = network::mojom::URLResponseHead::New();
  head->headers = net::HttpResponseHeaders::Builder({1, 1}, "200 OK")
                      .AddHeader("Access-Control-Allow-Origin", "*")
                      .AddHeader("Content-Type", type)
                      .Build();
  head->mime_type = type;
  head->charset = charset;
  head->content_length = static_cast<int64_t>(content.size());
  mojo::Remote<network::mojom::URLLoaderClient> client(std::move(pending));
  client->OnReceiveResponse(std::move(head), std::move(consumer), std::nullopt);
  network::URLLoaderCompletionStatus status(net::OK);
  status.decoded_body_length = base::ByteSize(content.size());
  client->OnComplete(status);
}

}  // namespace

void BlockingFactory::Install(content::RenderFrameHost* frame,
                              bool navigation,
                              const url::Origin& initiator,
                              network::URLLoaderFactoryBuilder& builder) {
  // The page that the person goes to always loads.
  if (!frame || (navigation && !frame->GetParentOrOuterDocument())) {
    return;
  }
  content::RenderFrameHost* top = frame->GetOutermostMainFrame();
  // A page's own factory is made before the page is there.
  const url::Origin& top_origin = frame == top ? initiator : top->GetLastCommittedOrigin();
  const GURL source =
      (navigation ? frame->GetParentOrOuterDocument()->GetLastCommittedOrigin() : initiator)
          .GetTupleOrPrecursorTupleIfOpaque()
          .GetURL();
  if (!source.SchemeIsHTTPOrHTTPS() || !Blocker::Get().AppliesTo(top_origin, frame->GetBrowserContext()->IsOffTheRecord())) {
    return;
  }
  base::RepeatingClosure on_blocked;
  if (auto* count_blocked = GetHooks().count_blocked) {
    on_blocked = base::BindPostTask(
        content::GetUIThreadTaskRunner({}),
        base::BindRepeating(
            [](void (*count)(content::WebContents*), base::WeakPtr<content::WebContents> contents) {
              if (contents) {
                count(contents.get());
              }
            },
            count_blocked, content::WebContents::FromRenderFrameHost(frame)->GetWeakPtr()));
  }
  auto [receiver, target] = builder.Append();
  base::ThreadPool::CreateSequencedTaskRunner({base::TaskPriority::USER_BLOCKING})
      ->PostTask(FROM_HERE,
                 base::BindOnce(
                     [](std::string from, base::RepeatingClosure blocked,
                        mojo::PendingReceiver<network::mojom::URLLoaderFactory> loads,
                        mojo::PendingRemote<network::mojom::URLLoaderFactory> onward) {
                       // Deletes itself once nobody loads through it.
                       new BlockingFactory(std::move(from), std::move(blocked), std::move(loads),
                                           std::move(onward));
                     },
                     source.spec(), std::move(on_blocked), std::move(receiver),
                     std::move(target)));
}

BlockingFactory::BlockingFactory(std::string source,
                                 base::RepeatingClosure on_blocked,
                                 mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
                                 mojo::PendingRemote<network::mojom::URLLoaderFactory> target)
    : source_(std::move(source)), on_blocked_(std::move(on_blocked)), target_(std::move(target)) {
  receivers_.Add(this, std::move(receiver));
  receivers_.set_disconnect_handler(
      base::BindRepeating(&BlockingFactory::DeleteIfUnused, base::Unretained(this)));
  target_.set_disconnect_handler(
      base::BindOnce([](BlockingFactory* factory) { delete factory; }, base::Unretained(this)));
}

BlockingFactory::~BlockingFactory() = default;

void BlockingFactory::DeleteIfUnused() {
  if (receivers_.empty()) {
    delete this;
  }
}

void BlockingFactory::CreateLoaderAndStart(
    mojo::PendingReceiver<network::mojom::URLLoader> loader,
    int32_t request_id,
    uint32_t options,
    const network::ResourceRequest& request,
    mojo::PendingRemote<network::mojom::URLLoaderClient> client,
    const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) {
  const std::string_view kind =
      request.keepalive && request.destination == network::mojom::RequestDestination::kEmpty
          ? "ping"
          : KindOf(request.destination);
  const scoped_refptr<Rules> rules = Blocker::Get().rules();
  if (!rules || kind.empty() || !request.url.SchemeIsHTTPOrHTTPS()) {
    target_->CreateLoaderAndStart(std::move(loader), request_id, options, request,
                                  std::move(client), traffic_annotation);
    return;
  }
  const Rules::Verdict verdict = rules->Check(request.url.spec(), source_, kind);
  if (verdict.blocked) {
    if (on_blocked_) {
      on_blocked_.Run();
    }
    if (verdict.replacement.empty()) {
      Refuse(std::move(client));
    } else {
      Replace(verdict.replacement, std::move(client));
    }
    return;
  }
  auto allows = base::BindRepeating(
      [](const scoped_refptr<Rules>& rules, const std::string& source, std::string_view kind,
         const base::RepeatingClosure& on_blocked, const GURL& url) {
        const bool blocked = rules->Check(url.spec(), source, kind).blocked;
        if (blocked && on_blocked) {
          on_blocked.Run();
        }
        return !blocked;
      },
      rules, source_, kind, on_blocked_);
  auto* checked = new CheckedLoad(std::move(allows), std::move(loader), std::move(client));
  target_->CreateLoaderAndStart(checked->TakeLoader(), request_id, options, request,
                                checked->TakeClient(), traffic_annotation);
}

void BlockingFactory::Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver) {
  receivers_.Add(this, std::move(receiver));
}

}  // namespace rikka
