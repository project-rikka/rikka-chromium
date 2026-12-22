#include "rikka/renderer/page_script_agent.h"

#include <array>
#include <iterator>
#include <set>
#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/memory/ref_counted.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/values.h"
#include "content/public/renderer/render_frame.h"
#include "gin/converter.h"
#include "gin/function_template.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"
#include "third_party/blink/public/platform/scheduler/web_agent_group_scheduler.h"
#include "third_party/blink/public/platform/web_isolated_world_info.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_element.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-exception.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-json.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-script.h"

namespace rikka {

namespace {

// The highest number of a world; extensions take theirs from the lowest up.
constexpr int32_t kLastWorld = (1 << 29) - 1;

constexpr char kHandlers[] = R"((post, handlers) => {
  const {stringify} = JSON;
  const messageHandlers = Object.fromEntries(handlers.map(([name, replies]) => [
    name, Object.freeze({postMessage: (body) => post(name, stringify(body) ?? "null", replies)}),
  ]));
  Object.defineProperty(globalThis, "rikka", {
    value: Object.freeze({messageHandlers: Object.freeze(messageHandlers)}), configurable: true,
  });
})";

int32_t NumberOf(const std::string& world) {
  static base::NoDestructor<std::map<std::string, int32_t>> numbers;
  auto [found, added] = numbers->try_emplace(world, kLastWorld - static_cast<int32_t>(numbers->size()));
  if (added) {
    blink::WebIsolatedWorldInfo info;
    info.human_readable_name = blink::WebString::FromUtf8(world);
    blink::SetIsolatedWorldInfo(found->second, info);
  }
  return found->second;
}

std::string Describe(v8::Isolate* isolate, v8::Local<v8::Value> failure) {
  const v8::Local<v8::Context> context = isolate->GetCurrentContext();
  v8::TryCatch ignored(isolate);
  if (failure.IsEmpty()) {
    return "the script failed";
  }
  if (failure->IsObject()) {
    v8::Local<v8::Value> stack;
    if (failure.As<v8::Object>()->Get(context, gin::StringToV8(isolate, "stack")).ToLocal(&stack) &&
        stack->IsString()) {
      return gin::V8ToString(isolate, stack);
    }
  }
  v8::Local<v8::String> text;
  return failure->ToString(context).ToLocal(&text) ? gin::V8ToString(isolate, text)
                                                   : "the script failed";
}

void Answer(v8::Isolate* isolate,
            v8::Local<v8::Value> value,
            mojom::PageScripts::EvaluateCallback callback) {
  v8::TryCatch failure(isolate);
  v8::Local<v8::String> json;
  if (value->IsUndefined() || value->IsFunction() || value->IsSymbol()) {
    std::move(callback).Run(true, "null");
  } else if (v8::JSON::Stringify(isolate->GetCurrentContext(), value).ToLocal(&json)) {
    std::move(callback).Run(true, gin::V8ToString(isolate, json));
  } else {
    std::move(callback).Run(false, Describe(isolate, failure.Exception()));
  }
}

// Both ends of a promise share the callback, of which one runs.
using SharedCallback = base::RefCountedData<mojom::PageScripts::EvaluateCallback>;

void OnSettled(scoped_refptr<SharedCallback> callback,
               bool succeeded,
               v8::Isolate* isolate,
               v8::Local<v8::Value> value) {
  if (!callback->data) {
    return;
  }
  if (succeeded) {
    Answer(isolate, value, std::move(callback->data));
  } else {
    std::move(callback->data).Run(false, Describe(isolate, value));
  }
}

}  // namespace

// static
void PageScriptAgent::Create(content::RenderFrame* frame) {
  new PageScriptAgent(frame);
}

// static
bool PageScriptAgent::RunAtStart(content::RenderFrame* frame) {
  PageScriptAgent* agent = Get(frame);
  return !agent || agent->Start();
}

// static
bool PageScriptAgent::RunAtEnd(content::RenderFrame* frame) {
  PageScriptAgent* agent = Get(frame);
  if (!agent) {
    return true;
  }
  agent->parsed_ = true;
  return agent->Run(/*at_end=*/true);
}

PageScriptAgent::PageScriptAgent(content::RenderFrame* frame)
    : content::RenderFrameObserver(frame),
      content::RenderFrameObserverTracker<PageScriptAgent>(frame) {
  frame->GetAssociatedInterfaceRegistry()->AddInterface<mojom::PageScripts>(
      base::BindRepeating(&PageScriptAgent::Bind, base::Unretained(this)));
}

PageScriptAgent::~PageScriptAgent() = default;

void PageScriptAgent::OnDestruct() {
  delete this;
}

void PageScriptAgent::Bind(mojo::PendingAssociatedReceiver<mojom::PageScripts> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void PageScriptAgent::Prepare(mojom::PageContentPtr content,
                              mojo::PendingAssociatedRemote<mojom::PageMessages> messages) {
  next_content_ = std::move(content);
  next_messages_ = std::move(messages);
}

void PageScriptAgent::Adopt(mojom::PageContentPtr content,
                            mojo::PendingAssociatedRemote<mojom::PageMessages> messages) {
  content_ = std::move(content);
  messages_.reset();
  messages_.Bind(std::move(messages));
  if (render_frame()->GetWebFrame()->GetDocument().DocumentElement().IsNull()) {
    return;
  }
  DidCreateDocumentElement();
  if (Start() && parsed_) {
    Run(/*at_end=*/true);
  }
}

void PageScriptAgent::Restyle(std::vector<mojom::PageStylePtr> styles) {
  blink::WebDocument document = render_frame()->GetWebFrame()->GetDocument();
  std::map<std::string, Style> before = std::exchange(styles_, {});
  for (const mojom::PageStylePtr& style : styles) {
    if (auto same = before.find(style->id);
        same != before.end() && same->second.source == style->source) {
      styles_.insert(before.extract(same));
      continue;
    }
    styles_[style->id] = {style->source,
                          document.InsertStyleSheet(blink::WebString::FromUtf8(style->source))};
  }
  for (const auto& [id, style] : before) {
    document.RemoveInsertedStyleSheet(style.sheet);
  }
}

void PageScriptAgent::Evaluate(const std::string& world,
                               const std::string& source,
                               EvaluateCallback callback) {
  callback = mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback), false,
                                                         "the page left before its answer");
  v8::HandleScope handles(isolate());
  const v8::Local<v8::Context> context = ContextOf(world);
  v8::Context::Scope scope(context);
  v8::MicrotasksScope microtasks(isolate(), context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kRunMicrotasks);
  v8::TryCatch failure(isolate());
  v8::Local<v8::Script> script;
  v8::Local<v8::Value> value;
  if (!v8::Script::Compile(context, gin::StringToV8(isolate(), source)).ToLocal(&script) ||
      !script->Run(context).ToLocal(&value)) {
    std::move(callback).Run(false, Describe(isolate(), failure.Exception()));
    return;
  }
  if (!value->IsPromise()) {
    Answer(isolate(), value, std::move(callback));
    return;
  }
  auto shared = base::MakeRefCounted<SharedCallback>(std::move(callback));
  std::array<v8::Local<v8::Function>, 2> settled;
  for (bool succeeded : {false, true}) {
    if (!gin::CreateFunctionTemplate(isolate(), base::BindRepeating(&OnSettled, shared, succeeded))
             ->GetFunction(context)
             .ToLocal(&settled[succeeded])) {
      return;
    }
  }
  std::ignore = value.As<v8::Promise>()->Then(context, settled[true], settled[false]);
}

void PageScriptAgent::DidCommitProvisionalLoad(ui::PageTransition transition) {
  document_factory_.InvalidateWeakPtrs();
  content_ = std::move(next_content_);
  messages_.reset();
  if (next_messages_) {
    messages_.Bind(std::move(next_messages_));
  }
  styles_.clear();
  parsed_ = false;
}

void PageScriptAgent::DidCreateDocumentElement() {
  if (content_) {
    Restyle(std::exchange(content_->styles, {}));
  }
}

bool PageScriptAgent::Start() {
  if (!content_) {
    return true;
  }
  std::set<std::string> worlds;
  for (const mojom::PageHandlerPtr& handler : content_->handlers) {
    worlds.insert(handler->world);
  }
  for (const std::string& world : worlds) {
    InstallHandlers(world);
  }
  return Run(/*at_end=*/false);
}

bool PageScriptAgent::Run(bool at_end) {
  if (!content_) {
    return true;
  }
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  // A script may take the document away, and this with it.
  const base::WeakPtr<PageScriptAgent> document = document_factory_.GetWeakPtr();
  std::vector<mojom::PageScriptPtr> due;
  for (const mojom::PageScriptPtr& script : content_->scripts) {
    if (script->at_end == at_end && (!script->top_frame_only || frame->IsOutermostMainFrame())) {
      due.push_back(script.Clone());
    }
  }
  for (const mojom::PageScriptPtr& script : due) {
    const blink::WebScriptSource source(blink::WebString::FromUtf8(script->source));
    if (script->world.empty()) {
      frame->ExecuteScript(source);
    } else {
      frame->ExecuteScriptInIsolatedWorld(NumberOf(script->world), source,
                                          blink::BackForwardCacheAware::kAllow);
    }
    if (!document) {
      return false;
    }
  }
  return true;
}

void PageScriptAgent::InstallHandlers(const std::string& world) {
  base::ListValue handlers;
  for (const mojom::PageHandlerPtr& handler : content_->handlers) {
    if (handler->world == world) {
      handlers.Append(base::ListValue().Append(handler->name).Append(handler->replies));
    }
  }
  const std::string source =
      base::StrCat({"(post) => (", kHandlers, ")(post, ",
                    base::WriteJson(handlers).value_or("[]"), ")"});

  v8::HandleScope handles(isolate());
  const v8::Local<v8::Context> context = ContextOf(world);
  v8::Context::Scope scope(context);
  v8::MicrotasksScope microtasks(isolate(), context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::TryCatch ignored(isolate());
  v8::Local<v8::Script> script;
  v8::Local<v8::Value> install;
  v8::Local<v8::Function> post;
  if (!v8::Script::Compile(context, gin::StringToV8(isolate(), source)).ToLocal(&script) ||
      !script->Run(context).ToLocal(&install) ||
      !gin::CreateFunctionTemplate(
           isolate(), base::BindRepeating(&PageScriptAgent::Post, document_factory_.GetWeakPtr()))
           ->GetFunction(context)
           .ToLocal(&post)) {
    return;
  }
  v8::Local<v8::Value> arguments[] = {post};
  std::ignore = install.As<v8::Function>()->Call(context, v8::Undefined(isolate()),
                                                 std::size(arguments), arguments);
}

v8::Isolate* PageScriptAgent::isolate() const {
  return render_frame()->GetWebFrame()->GetAgentGroupScheduler()->Isolate();
}

v8::Local<v8::Context> PageScriptAgent::ContextOf(const std::string& world) const {
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  return world.empty() ? frame->MainWorldScriptContext()
                       : frame->GetScriptContextFromWorldId(isolate(), NumberOf(world));
}

// static
v8::Local<v8::Value> PageScriptAgent::Post(base::WeakPtr<PageScriptAgent> agent,
                                           v8::Isolate* isolate,
                                           const std::string& handler,
                                           const std::string& body,
                                           bool replies) {
  const v8::Local<v8::Value> nothing = v8::Undefined(isolate);
  if (!agent || !agent->messages_) {
    return nothing;
  }
  if (!replies) {
    agent->messages_->Post(handler, body, replies, base::DoNothing());
    return nothing;
  }
  const v8::Local<v8::Context> context = isolate->GetCurrentContext();
  v8::Local<v8::Promise::Resolver> resolver;
  if (!v8::Promise::Resolver::New(context).ToLocal(&resolver)) {
    return nothing;
  }
  agent->messages_->Post(
      handler, body, replies,
      base::BindOnce(&PageScriptAgent::Settle, agent, v8::Global<v8::Context>(isolate, context),
                     v8::Global<v8::Promise::Resolver>(isolate, resolver)));
  return resolver->GetPromise();
}

void PageScriptAgent::Settle(v8::Global<v8::Context> global_context,
                             v8::Global<v8::Promise::Resolver> global_resolver,
                             bool succeeded,
                             const std::string& answer) {
  v8::HandleScope handles(isolate());
  const v8::Local<v8::Context> context = global_context.Get(isolate());
  const v8::Local<v8::Promise::Resolver> resolver = global_resolver.Get(isolate());
  v8::Context::Scope scope(context);
  v8::MicrotasksScope microtasks(isolate(), context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kRunMicrotasks);
  v8::TryCatch failure(isolate());
  if (!succeeded) {
    std::ignore = resolver->Reject(
        context, v8::Exception::Error(gin::StringToV8(isolate(), answer)));
    return;
  }
  v8::Local<v8::Script> script;
  v8::Local<v8::Value> value;
  if (v8::Script::Compile(context,
                          gin::StringToV8(isolate(), base::StrCat({"(", answer, "\n)"})))
          .ToLocal(&script) &&
      script->Run(context).ToLocal(&value)) {
    std::ignore = resolver->Resolve(context, value);
  } else {
    std::ignore = resolver->Reject(context, failure.Exception());
  }
}

}  // namespace rikka
