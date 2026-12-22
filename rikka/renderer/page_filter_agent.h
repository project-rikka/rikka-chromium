#ifndef RIKKA_RENDERER_PAGE_FILTER_AGENT_H_
#define RIKKA_RENDERER_PAGE_FILTER_AGENT_H_

#include <optional>
#include <string>

#include "base/memory/weak_ptr.h"
#include "content/public/renderer/render_frame_observer.h"
#include "content/public/renderer/render_frame_observer_tracker.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "rikka/blocking/mojom/page_filter.mojom.h"

namespace rikka {

// Changes the documents of a frame as filter lists want them, before their own scripts run.
class PageFilterAgent : public content::RenderFrameObserver,
                        public content::RenderFrameObserverTracker<PageFilterAgent>,
                        public mojom::PageFilter {
 public:
  // Lasts as long as the frame.
  static void Create(content::RenderFrame* frame);
  // Runs what the lists have for a document that just got its root. Returns whether the document is still there.
  static bool RunScripts(content::RenderFrame* frame);

  PageFilterAgent(const PageFilterAgent&) = delete;
  PageFilterAgent& operator=(const PageFilterAgent&) = delete;
  ~PageFilterAgent() override;

  // content::RenderFrameObserver:
  void DidCommitProvisionalLoad(ui::PageTransition transition) override;
  void DidCreateDocumentElement() override;
  void OnDestruct() override;

  // mojom::PageFilter:
  void Apply(const std::string& style,
             const std::string& script,
             mojo::PendingRemote<mojom::GenericRules> generic_rules) override;

 private:
  struct Changes {
    std::string style;
    std::string script;
    mojo::PendingRemote<mojom::GenericRules> generic_rules;
  };

  explicit PageFilterAgent(content::RenderFrame* frame);

  void Bind(mojo::PendingAssociatedReceiver<mojom::PageFilter> receiver);
  void InsertStyle(const std::string& style);
  void WatchNames();
  void OnNamesFound(const std::string& classes, const std::string& ids);

  mojo::AssociatedReceiver<mojom::PageFilter> receiver_{this};
  // What the document that commits next gets, and what the present one gets once it has a root.
  std::optional<Changes> next_;
  std::optional<Changes> present_;
  mojo::Remote<mojom::GenericRules> generic_rules_;
  // Invalidated when the document goes.
  base::WeakPtrFactory<PageFilterAgent> document_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_RENDERER_PAGE_FILTER_AGENT_H_
