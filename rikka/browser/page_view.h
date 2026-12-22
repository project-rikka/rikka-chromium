#ifndef RIKKA_BROWSER_PAGE_VIEW_H_
#define RIKKA_BROWSER_PAGE_VIEW_H_

#include "base/memory/raw_ptr.h"
#include "chrome/browser/devtools/devtools_contents_resizing_strategy.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace views {
class WebView;
}  // namespace views

namespace rikka {

// A page and, around it, the DevTools docked to it.
class PageView : public views::View {
  METADATA_HEADER(PageView, views::View)

 public:
  explicit PageView(content::BrowserContext* context);
  PageView(const PageView&) = delete;
  PageView& operator=(const PageView&) = delete;
  ~PageView() override;

  views::WebView& page() const { return *page_; }
  void SetPage(content::WebContents* contents);

  // Shows the DevTools as they are docked to the page now. Returns whether that changed.
  bool UpdateDevtools(bool replaces_contents);

  // views::View:
  void Layout(PassKey) override;

 private:
  raw_ptr<views::WebView> devtools_;
  raw_ptr<views::WebView> page_;
  DevToolsContentsResizingStrategy strategy_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_PAGE_VIEW_H_
