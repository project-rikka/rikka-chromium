#include "rikka/browser/hosted_devtools.h"

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "rikka/browser/page_view.h"
#include "rikka/browser/tab_page.h"

namespace rikka {

HostedDevtools::HostedDevtools(BrowserWindowInterface& browser)
    : DevtoolsUIController(&browser, {}) {}

HostedDevtools::~HostedDevtools() = default;

bool HostedDevtools::UpdateDevtools(content::WebContents* web_contents,
                                    bool update_devtools_web_contents) {
  TabPage* page = TabPage::Showing(web_contents);
  return page && page->page_view().UpdateDevtools(update_devtools_web_contents);
}

}  // namespace rikka
