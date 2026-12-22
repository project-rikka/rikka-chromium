#include "rikka/blocking/page_rules.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "rikka/blocking/blocker.h"
#include "rikka/blocking/mojom/page_filter.mojom.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace rikka {

namespace {

class DocumentRules : public mojom::GenericRules {
 public:
  DocumentRules(scoped_refptr<Rules> rules, std::string exceptions)
      : rules_(std::move(rules)), exceptions_(std::move(exceptions)) {}

  // mojom::GenericRules:
  void Select(const std::string& classes,
              const std::string& ids,
              SelectCallback callback) override {
    std::move(callback).Run(rules_->GenericStyle(classes, ids, exceptions_));
  }

 private:
  const scoped_refptr<Rules> rules_;
  const std::string exceptions_;
};

}  // namespace

PageRules::PageRules(content::WebContents& contents) : WebContentsObserver(&contents) {}

PageRules::~PageRules() = default;

void PageRules::ReadyToCommitNavigation(content::NavigationHandle* navigation) {
  const GURL& url = navigation->GetURL();
  const scoped_refptr<Rules> rules = Blocker::Get().rules();
  if (!rules || navigation->IsSameDocument() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  content::RenderFrameHost* frame = navigation->GetRenderFrameHost();
  content::RenderFrameHost* top = frame->GetOutermostMainFrame();
  if (!Blocker::Get().AppliesTo(
          frame == top ? url::Origin::Create(url) : top->GetLastCommittedOrigin(),
          frame->GetBrowserContext()->IsOffTheRecord())) {
    return;
  }
  Rules::Page page = rules->PageRules(url.spec());
  mojo::PendingRemote<mojom::GenericRules> generic;
  if (page.exceptions) {
    // How often it is asked is up to the page, so that it answers away from the UI thread.
    base::ThreadPool::CreateSequencedTaskRunner({base::TaskPriority::USER_VISIBLE})
        ->PostTask(FROM_HERE,
                   base::BindOnce(
                       [](scoped_refptr<Rules> rules, std::string exceptions,
                          mojo::PendingReceiver<mojom::GenericRules> receiver) {
                         mojo::MakeSelfOwnedReceiver(
                             std::make_unique<DocumentRules>(std::move(rules),
                                                             std::move(exceptions)),
                             std::move(receiver));
                       },
                       rules, std::move(*page.exceptions),
                       generic.InitWithNewPipeAndPassReceiver()));
  }
  mojo::AssociatedRemote<mojom::PageFilter> filter;
  frame->GetRemoteAssociatedInterfaces()->GetInterface(&filter);
  filter->Apply(page.style, page.script, std::move(generic));
}

}  // namespace rikka
