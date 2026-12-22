#ifndef RIKKA_BROWSER_PAGE_SCRIPTS_H_
#define RIKKA_BROWSER_PAGE_SCRIPTS_H_

#include <cstdint>
#include <map>
#include <memory>

#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/web_contents_observer.h"
#include "rikka/protocol/engine.pb.h"
#include "rikka/renderer/mojom/page_scripts.mojom.h"

class GURL;

namespace rikka {

// Puts the host's scripts and styles into the pages of a tab and carries what they say to the host.
class PageScripts : public content::WebContentsObserver {
 public:
  PageScripts(int32_t tab, content::WebContents& contents, mojom::PageContentPtr content);
  PageScripts(const PageScripts&) = delete;
  PageScripts& operator=(const PageScripts&) = delete;
  ~PageScripts() override;

  // Hands an answer of the host to the page that waits for it.
  static void Deliver(const engine::AnswerScript& answer);
  // Always answers the host.
  static void Evaluate(const engine::Evaluate& request);

  void SetContent(const engine::UserContent& content);
  mojom::PageContentPtr TakeContent();

  // content::WebContentsObserver:
  void ReadyToCommitNavigation(content::NavigationHandle* navigation) override;
  void RenderFrameDeleted(content::RenderFrameHost* frame) override;

 private:
  class Frame;

  Frame& Of(content::RenderFrameHost& frame);
  bool Takes(content::RenderFrameHost& frame, const GURL& url) const;

  const int32_t tab_;
  // Null until the host gives some.
  mojom::PageContentPtr content_;
  std::map<content::GlobalRenderFrameHostId, std::unique_ptr<Frame>> frames_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_PAGE_SCRIPTS_H_
