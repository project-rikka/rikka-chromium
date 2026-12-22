#include "rikka/blocking/page_rules.h"

#include <memory>
#include <string>
#include <utility>

#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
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
  if (!Blocker::Get().AppliesTo(frame == top ? url::Origin::Create(url)
                                             : top->GetLastCommittedOrigin())) {
    return;
  }
  Rules::Page page = rules->PageRules(url.spec());
  mojo::PendingRemote<mojom::GenericRules> generic;
  if (page.exceptions) {
    mojo::MakeSelfOwnedReceiver(
        std::make_unique<DocumentRules>(rules, std::move(*page.exceptions)),
        generic.InitWithNewPipeAndPassReceiver());
  }
  mojo::AssociatedRemote<mojom::PageFilter> filter;
  frame->GetRemoteAssociatedInterfaces()->GetInterface(&filter);
  filter->Apply(page.style, page.script, std::move(generic));
}

}  // namespace rikka
