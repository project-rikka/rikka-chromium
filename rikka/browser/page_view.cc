#include "rikka/browser/page_view.h"

#include <memory>

#include "chrome/browser/devtools/devtools_window.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/webview/webview.h"

namespace rikka {

PageView::PageView(content::BrowserContext* context) {
  devtools_ = AddChildView(std::make_unique<views::WebView>(context));
  devtools_->SetVisible(false);
  page_ = AddChildView(std::make_unique<views::WebView>(context));
}

PageView::~PageView() = default;

void PageView::SetPage(content::WebContents* contents) {
  page_->SetWebContents(contents);
  UpdateDevtools(/*replaces_contents=*/true);
}

bool PageView::UpdateDevtools(bool replaces_contents) {
  DevToolsContentsResizingStrategy strategy;
  content::WebContents* devtools =
      DevToolsWindow::GetInTabWebContents(page_->web_contents(), &strategy);
  const bool shown = devtools != nullptr;
  const bool changed = devtools_->GetVisible() != shown || !strategy_.Equals(strategy);
  if (replaces_contents && devtools_->web_contents() != devtools) {
    if (!devtools && devtools_->HasFocus()) {
      page_->RequestFocus();
    }
    devtools_->SetWebContents(devtools);
  }
  strategy_.CopyFrom(strategy);
  devtools_->SetVisible(shown);
  // The page lies on top of the DevTools unless these cover all of it.
  ReorderChildView(strategy.hide_inspected_contents() ? devtools_ : page_, children().size() - 1);
  if (changed) {
    InvalidateLayout();
  }
  return changed;
}

void PageView::Layout(PassKey) {
  gfx::Rect devtools;
  gfx::Rect page;
  ApplyDevToolsContentsResizingStrategy(strategy_, GetContentsBounds(), &devtools, &page);
  devtools_->SetBoundsRect(devtools);
  page_->SetBoundsRect(page);
}

BEGIN_METADATA(PageView)
END_METADATA

}  // namespace rikka
