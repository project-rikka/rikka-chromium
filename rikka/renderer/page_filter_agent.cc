#include "rikka/renderer/page_filter_agent.h"

#include <iterator>
#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "gin/function_template.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"
#include "third_party/blink/public/platform/scheduler/web_agent_group_scheduler.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-microtask-queue.h"

namespace rikka {

namespace {

// Reports every class and id once, as soon as the page uses it.
constexpr char kNameWatcher[] = R"((report) => {
  const seen = new Set();
  let classes = [];
  let ids = [];
  const note = (names, mark, name) => {
    const key = mark + name;
    if (name && !seen.has(key) && !name.includes("\n")) {
      seen.add(key);
      names.push(name);
    }
  };
  const read = (element) => {
    for (const name of element.classList) note(classes, ".", name);
    note(ids, "#", element.getAttribute("id"));
  };
  const scan = (root) => {
    read(root);
    for (const element of root.querySelectorAll("[class], [id]")) read(element);
  };
  const flush = () => {
    if (classes.length || ids.length) report(classes.join("\n"), ids.join("\n"));
    classes = [];
    ids = [];
  };
  new MutationObserver((records) => {
    for (const record of records) {
      if (record.type === "attributes") read(record.target);
      for (const node of record.addedNodes) {
        if (node.nodeType === Node.ELEMENT_NODE) scan(node);
      }
    }
    flush();
  }).observe(document, {
    subtree: true, childList: true, attributes: true, attributeFilter: ["class", "id"],
  });
  scan(document.documentElement);
  flush();
})";

}  // namespace

// static
void PageFilterAgent::Create(content::RenderFrame* frame) {
  new PageFilterAgent(frame);
}

// static
bool PageFilterAgent::RunScripts(content::RenderFrame* frame) {
  PageFilterAgent* agent = Get(frame);
  if (!agent || !agent->present_) {
    return true;
  }
  const std::string script = std::exchange(agent->present_, std::nullopt)->script;
  const base::WeakPtr<PageFilterAgent> document = agent->document_factory_.GetWeakPtr();
  if (agent->generic_rules_) {
    agent->WatchNames();
  }
  if (!script.empty()) {
    frame->GetWebFrame()->ExecuteScript(
        blink::WebScriptSource(blink::WebString::FromUtf8(script)));
  }
  return !!document;
}

PageFilterAgent::PageFilterAgent(content::RenderFrame* frame)
    : content::RenderFrameObserver(frame),
      content::RenderFrameObserverTracker<PageFilterAgent>(frame) {
  frame->GetAssociatedInterfaceRegistry()->AddInterface<mojom::PageFilter>(
      base::BindRepeating(&PageFilterAgent::Bind, base::Unretained(this)));
}

PageFilterAgent::~PageFilterAgent() = default;

void PageFilterAgent::OnDestruct() {
  delete this;
}

void PageFilterAgent::Bind(mojo::PendingAssociatedReceiver<mojom::PageFilter> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void PageFilterAgent::Apply(const std::string& style,
                            const std::string& script,
                            mojo::PendingRemote<mojom::GenericRules> generic_rules) {
  next_ = Changes{style, script, std::move(generic_rules)};
}

void PageFilterAgent::DidCommitProvisionalLoad(ui::PageTransition transition) {
  document_factory_.InvalidateWeakPtrs();
  generic_rules_.reset();
  present_ = std::exchange(next_, std::nullopt);
  if (present_ && present_->generic_rules) {
    generic_rules_.Bind(std::move(present_->generic_rules));
  }
}

void PageFilterAgent::DidCreateDocumentElement() {
  if (present_) {
    InsertStyle(present_->style);
  }
}

void PageFilterAgent::InsertStyle(const std::string& style) {
  if (!style.empty()) {
    render_frame()->GetWebFrame()->GetDocument().InsertStyleSheet(
        blink::WebString::FromUtf8(style), nullptr, blink::WebCssOrigin::kUser);
  }
}

void PageFilterAgent::WatchNames() {
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  v8::Isolate* isolate = frame->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handles(isolate);
  const v8::Local<v8::Value> watcher = frame->ExecuteScriptInIsolatedWorldAndReturnValue(
      ISOLATED_WORLD_ID_CHROME_INTERNAL,
      blink::WebScriptSource(blink::WebString::FromUtf8(kNameWatcher)),
      blink::BackForwardCacheAware::kAllow);
  if (watcher.IsEmpty() || !watcher->IsFunction()) {
    return;
  }
  const v8::Local<v8::Context> context =
      watcher.As<v8::Function>()->GetCreationContextChecked(isolate);
  v8::Context::Scope scope(context);
  v8::Local<v8::Function> report;
  if (!gin::CreateFunctionTemplate(
           isolate, base::BindRepeating(&PageFilterAgent::OnNamesFound,
                                        document_factory_.GetWeakPtr()))
           ->GetFunction(context)
           .ToLocal(&report)) {
    return;
  }
  v8::Local<v8::Value> arguments[] = {report};
  std::ignore = frame->CallFunctionEvenIfScriptDisabled(
      watcher.As<v8::Function>(), v8::Undefined(isolate), std::size(arguments), arguments);
}

void PageFilterAgent::OnNamesFound(const std::string& classes, const std::string& ids) {
  generic_rules_->Select(classes, ids,
                         base::BindOnce(&PageFilterAgent::InsertStyle,
                                        document_factory_.GetWeakPtr()));
}

}  // namespace rikka
