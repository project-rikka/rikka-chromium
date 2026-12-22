#include "rikka/browser/page_dialogs.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/origin.h"

namespace rikka {

namespace {

engine::DialogRequest::Kind ToMessage(content::JavaScriptDialogType type) {
  switch (type) {
    case content::JAVASCRIPT_DIALOG_TYPE_ALERT:
      return engine::DialogRequest::KIND_ALERT;
    case content::JAVASCRIPT_DIALOG_TYPE_CONFIRM:
      return engine::DialogRequest::KIND_CONFIRM;
    case content::JAVASCRIPT_DIALOG_TYPE_PROMPT:
      return engine::DialogRequest::KIND_PROMPT;
  }
}

}  // namespace

PageDialogs::Dialog::Dialog() = default;
PageDialogs::Dialog::Dialog(Dialog&&) = default;
PageDialogs::Dialog::~Dialog() = default;

PageDialogs::PageDialogs() = default;
PageDialogs::~PageDialogs() = default;

PageDialogs& PageDialogs::Get() {
  static base::NoDestructor<PageDialogs> dialogs;
  return *dialogs;
}

void PageDialogs::RunJavaScriptDialog(content::WebContents* contents,
                                      content::RenderFrameHost* frame,
                                      content::JavaScriptDialogType type,
                                      const std::u16string& message,
                                      const std::u16string& default_text,
                                      DialogClosedCallback callback,
                                      bool* did_suppress_message) {
  *did_suppress_message = false;
  engine::Request question;
  engine::DialogRequest* dialog = question.mutable_dialog();
  dialog->set_kind(ToMessage(type));
  const url::Origin& origin = frame->GetLastCommittedOrigin();
  if (!origin.IsSameOriginWith(contents->GetPrimaryMainFrame()->GetLastCommittedOrigin())) {
    dialog->set_origin(origin.GetTupleOrPrecursorTupleIfOpaque().Serialize());
  }
  dialog->set_message(base::UTF16ToUTF8(message));
  dialog->set_default_text(base::UTF16ToUTF8(default_text));
  Show(contents, std::move(question), default_text, std::move(callback));
}

void PageDialogs::RunBeforeUnloadDialog(content::WebContents* contents,
                                        content::RenderFrameHost* frame,
                                        bool is_reload,
                                        DialogClosedCallback callback) {
  engine::Request question;
  question.mutable_dialog()->set_kind(is_reload ? engine::DialogRequest::KIND_RELOAD
                                                : engine::DialogRequest::KIND_LEAVE);
  Show(contents, std::move(question), std::u16string(), std::move(callback));
}

void PageDialogs::Show(content::WebContents* contents,
                       engine::Request question,
                       const std::u16string& default_text,
                       DialogClosedCallback callback) {
  Close(contents, false, nullptr);
  Dialog dialog;
  dialog.callback = std::move(callback);
  dialog.default_text = default_text;
  dialog.request = HostRequest(
      contents, std::move(question),
      base::BindOnce(
          [](PageDialogs* dialogs, content::WebContents* contents, const engine::Answer& answer) {
            const std::u16string text = base::UTF8ToUTF16(answer.dialog().text());
            dialogs->Close(contents, answer.has_dialog(), &text);
          },
          base::Unretained(this), base::Unretained(contents)));
  open_.emplace(contents, std::move(dialog));
}

bool PageDialogs::Close(content::WebContents* contents, bool accept, const std::u16string* text) {
  auto open = open_.find(contents);
  if (open == open_.end()) {
    return false;
  }
  Dialog dialog = std::move(open->second);
  open_.erase(open);
  std::move(dialog.callback).Run(accept, text ? *text : dialog.default_text);
  return true;
}

bool PageDialogs::HandleJavaScriptDialog(content::WebContents* contents,
                                         bool accept,
                                         const std::u16string* text) {
  return Close(contents, accept, text);
}

void PageDialogs::CancelDialogs(content::WebContents* contents, bool reset_state) {
  Close(contents, false, nullptr);
}

}  // namespace rikka
