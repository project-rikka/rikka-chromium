#include "rikka/browser/page_scripts.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/no_destructor.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/clone_traits.h"
#include "mojo/public/cpp/bindings/pending_associated_remote.h"
#include "rikka/browser/tab_page.h"
#include "rikka/channel/host_connection.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace rikka {

namespace {

mojom::PageContentPtr FromMessage(const engine::UserContent& message) {
  auto content = mojom::PageContent::New();
  for (const engine::UserContent::Script& script : message.scripts()) {
    content->scripts.push_back(mojom::PageScript::New(
        script.source(), script.world(), script.at_end(), script.top_frame_only()));
  }
  for (const engine::UserContent::Style& style : message.styles()) {
    content->styles.push_back(mojom::PageStyle::New(style.id(), style.source()));
  }
  for (const engine::UserContent::Handler& handler : message.handlers()) {
    content->handlers.push_back(
        mojom::PageHandler::New(handler.name(), handler.world(), handler.replies()));
  }
  return content;
}

void SendEvaluated(uint32_t request, bool succeeded, const std::string& result) {
  engine::FromEngine message;
  engine::Evaluated* evaluated = message.mutable_evaluated();
  evaluated->set_request(request);
  evaluated->set_failed(!succeeded);
  evaluated->set_result(result);
  HostConnection::Get().Send(message);
}

}  // namespace

class PageScripts::Frame : public mojom::PageMessages {
 public:
  Frame(int32_t tab, content::RenderFrameHost& frame) : tab_(tab), frame_(frame) {
    frame.GetRemoteAssociatedInterfaces()->GetInterface(&scripts_);
  }

  ~Frame() override { Forget(); }

  mojom::PageScripts& scripts() { return *scripts_.get(); }
  bool has_content() const { return receiver_.is_bound(); }

  void Prepare(const mojom::PageContent& content) {
    Forget();
    scripts_->Prepare(content.Clone(), receiver_.BindNewEndpointAndPassRemote());
  }

  void Adopt(const mojom::PageContent& content) {
    scripts_->Adopt(content.Clone(), receiver_.BindNewEndpointAndPassRemote());
  }

  void Forget() {
    receiver_.reset();
    for (const auto& [message, callback] : waiting_) {
      Asking().erase(message);
    }
    waiting_.clear();
  }

  static void Deliver(const engine::AnswerScript& answer) {
    // The document may have left while the answer was on its way.
    if (auto asking = Asking().extract(answer.message())) {
      auto waiting = asking.mapped()->waiting_.extract(answer.message());
      std::move(waiting.mapped()).Run(!answer.failed(), answer.answer());
    }
  }

  // mojom::PageMessages:
  void Post(const std::string& handler,
            const std::string& body,
            bool replies,
            PostCallback callback) override {
    engine::FromEngine message;
    engine::ScriptMessage* said = message.mutable_script_message();
    said->set_tab(tab_);
    if (replies) {
      static uint32_t last = 0;
      said->set_message(++last);
      Asking().emplace(last, this);
      waiting_.emplace(last, std::move(callback));
    } else {
      std::move(callback).Run(true, std::string());
    }
    said->set_handler(handler);
    said->set_body(body);
    said->set_url(frame_->GetLastCommittedURL().spec());
    said->set_top_frame(!frame_->GetParentOrOuterDocument());
    HostConnection::Get().Send(message);
  }

 private:
  // Whose document waits for the answer to a message.
  static std::map<uint32_t, raw_ptr<Frame>>& Asking() {
    static base::NoDestructor<std::map<uint32_t, raw_ptr<Frame>>> asking;
    return *asking;
  }

  const int32_t tab_;
  const raw_ref<content::RenderFrameHost> frame_;
  mojo::AssociatedRemote<mojom::PageScripts> scripts_;
  mojo::AssociatedReceiver<mojom::PageMessages> receiver_{this};
  // The messages of the present document that the host did not answer.
  std::map<uint32_t, PostCallback> waiting_;
};

PageScripts::PageScripts(int32_t tab, content::WebContents& contents, mojom::PageContentPtr content)
    : WebContentsObserver(&contents), tab_(tab), content_(std::move(content)) {}

PageScripts::~PageScripts() = default;

// static
void PageScripts::Deliver(const engine::AnswerScript& answer) {
  Frame::Deliver(answer);
}

void PageScripts::SetContent(const engine::UserContent& message) {
  content_ = FromMessage(message);
  web_contents()->GetPrimaryMainFrame()->ForEachRenderFrameHost(
      [this](content::RenderFrameHost* frame) {
        if (!frame->IsRenderFrameLive()) {
          return;
        }
        if (auto found = frames_.find(frame->GetGlobalId());
            found != frames_.end() && found->second->has_content()) {
          found->second->scripts().Restyle(mojo::Clone(content_->styles));
        } else if (Takes(*frame, frame->GetLastCommittedURL())) {
          Of(*frame).Adopt(*content_);
        }
      });
}

mojom::PageContentPtr PageScripts::TakeContent() {
  return std::move(content_);
}

// static
void PageScripts::Evaluate(const engine::Evaluate& request) {
  auto callback = mojo::WrapCallbackWithDefaultInvokeIfNotRun(
      base::BindOnce(&SendEvaluated, request.request()), false, "the page is gone");
  TabPage* page = TabPage::Find(request.tab());
  content::RenderFrameHost* frame = page ? page->contents().GetPrimaryMainFrame() : nullptr;
  if (frame && frame->IsRenderFrameLive()) {
    page->scripts().Of(*frame).scripts().Evaluate(request.world(), request.source(), std::move(callback));
  }
}

void PageScripts::ReadyToCommitNavigation(content::NavigationHandle* navigation) {
  if (navigation->IsSameDocument()) {
    return;
  }
  content::RenderFrameHost& frame = *navigation->GetRenderFrameHost();
  if (content_ && Takes(frame, navigation->GetURL())) {
    Of(frame).Prepare(*content_);
  } else if (auto found = frames_.find(frame.GetGlobalId()); found != frames_.end()) {
    found->second->Forget();
  }
}

void PageScripts::RenderFrameDeleted(content::RenderFrameHost* frame) {
  frames_.erase(frame->GetGlobalId());
}

PageScripts::Frame& PageScripts::Of(content::RenderFrameHost& frame) {
  std::unique_ptr<Frame>& known = frames_[frame.GetGlobalId()];
  if (!known) {
    known = std::make_unique<Frame>(tab_, frame);
  }
  return *known;
}

bool PageScripts::Takes(content::RenderFrameHost& frame, const GURL& url) const {
  // The empty page that a tab opens with is nobody's; one that a page opened may be filled by it.
  if (url.IsAboutBlank()) {
    return frame.GetParentOrOuterDocument() || web_contents()->HasOpener();
  }
  // Leaves Chromium's own pages and those of extensions alone.
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile() || url.SchemeIsBlob() ||
         url.SchemeIs(url::kDataScheme) || url.IsAboutSrcdoc();
}

}  // namespace rikka
