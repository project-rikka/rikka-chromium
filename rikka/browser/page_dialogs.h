#ifndef RIKKA_BROWSER_PAGE_DIALOGS_H_
#define RIKKA_BROWSER_PAGE_DIALOGS_H_

#include <map>

#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "content/public/browser/javascript_dialog_manager.h"
#include "rikka/browser/host_requests.h"

namespace rikka {

// Has the host show alert(), confirm(), prompt() and the question about unsaved work.
class PageDialogs : public content::JavaScriptDialogManager {
 public:
  static PageDialogs& Get();

  PageDialogs(const PageDialogs&) = delete;
  PageDialogs& operator=(const PageDialogs&) = delete;

  // content::JavaScriptDialogManager:
  void RunJavaScriptDialog(content::WebContents* contents,
                           content::RenderFrameHost* frame,
                           content::JavaScriptDialogType type,
                           const std::u16string& message,
                           const std::u16string& default_text,
                           DialogClosedCallback callback,
                           bool* did_suppress_message) override;
  void RunBeforeUnloadDialog(content::WebContents* contents,
                             content::RenderFrameHost* frame,
                             bool is_reload,
                             DialogClosedCallback callback) override;
  bool HandleJavaScriptDialog(content::WebContents* contents,
                              bool accept,
                              const std::u16string* text) override;
  void CancelDialogs(content::WebContents* contents, bool reset_state) override;

 private:
  friend class base::NoDestructor<PageDialogs>;

  struct Dialog {
    Dialog();
    Dialog(Dialog&&);
    ~Dialog();

    HostRequest request;
    DialogClosedCallback callback;
    std::u16string default_text;
  };

  PageDialogs();
  ~PageDialogs() override;

  void Show(content::WebContents* contents,
            engine::Request question,
            const std::u16string& default_text,
            DialogClosedCallback callback);
  // Returns whether a dialog was open.
  bool Close(content::WebContents* contents, bool accept, const std::u16string* text);

  // A page has one dialog at a time.
  std::map<raw_ptr<content::WebContents>, Dialog> open_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_PAGE_DIALOGS_H_
