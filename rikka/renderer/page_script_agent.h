#ifndef RIKKA_RENDERER_PAGE_SCRIPT_AGENT_H_
#define RIKKA_RENDERER_PAGE_SCRIPT_AGENT_H_

#include <map>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "content/public/renderer/render_frame_observer.h"
#include "content/public/renderer/render_frame_observer_tracker.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_associated_remote.h"
#include "rikka/renderer/mojom/page_scripts.mojom.h"
#include "third_party/blink/public/web/web_document.h"
#include "v8/include/v8-forward.h"
#include "v8/include/v8-persistent-handle.h"
#include "v8/include/v8-promise.h"

namespace rikka {

// Runs the host's scripts in the documents of a frame and carries what they say to the host.
class PageScriptAgent : public content::RenderFrameObserver,
                        public content::RenderFrameObserverTracker<PageScriptAgent>,
                        public mojom::PageScripts {
 public:
  // Lasts as long as the frame.
  static void Create(content::RenderFrame* frame);
  // Run the scripts for a document that just got its root, or that was just parsed. Return whether it is still there.
  static bool RunAtStart(content::RenderFrame* frame);
  static bool RunAtEnd(content::RenderFrame* frame);

  PageScriptAgent(const PageScriptAgent&) = delete;
  PageScriptAgent& operator=(const PageScriptAgent&) = delete;
  ~PageScriptAgent() override;

  // content::RenderFrameObserver:
  void DidCommitProvisionalLoad(ui::PageTransition transition) override;
  void DidCreateDocumentElement() override;
  void OnDestruct() override;

  // mojom::PageScripts:
  void Prepare(mojom::PageContentPtr content,
               mojo::PendingAssociatedRemote<mojom::PageMessages> messages) override;
  void Adopt(mojom::PageContentPtr content,
             mojo::PendingAssociatedRemote<mojom::PageMessages> messages) override;
  void Restyle(std::vector<mojom::PageStylePtr> styles) override;
  void Evaluate(const std::string& world,
                const std::string& source,
                EvaluateCallback callback) override;

 private:
  struct Style {
    std::string source;
    blink::WebStyleSheetKey sheet;
  };

  explicit PageScriptAgent(content::RenderFrame* frame);

  void Bind(mojo::PendingAssociatedReceiver<mojom::PageScripts> receiver);
  bool Start();
  bool Run(bool at_end);
  void InstallHandlers(const std::string& world);

  v8::Isolate* isolate() const;
  v8::Local<v8::Context> ContextOf(const std::string& world) const;

  static v8::Local<v8::Value> Post(base::WeakPtr<PageScriptAgent> agent,
                                   v8::Isolate* isolate,
                                   const std::string& handler,
                                   const std::string& body,
                                   bool replies);
  void Settle(v8::Global<v8::Context> context,
              v8::Global<v8::Promise::Resolver> resolver,
              bool succeeded,
              const std::string& answer);

  mojo::AssociatedReceiver<mojom::PageScripts> receiver_{this};
  mojom::PageContentPtr next_content_;
  mojo::PendingAssociatedRemote<mojom::PageMessages> next_messages_;
  // Of the present document.
  mojom::PageContentPtr content_;
  mojo::AssociatedRemote<mojom::PageMessages> messages_;
  std::map<std::string, Style> styles_;
  bool parsed_ = false;
  // Invalidated when the document goes.
  base::WeakPtrFactory<PageScriptAgent> document_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_RENDERER_PAGE_SCRIPT_AGENT_H_
