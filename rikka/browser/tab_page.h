#ifndef RIKKA_BROWSER_TAB_PAGE_H_
#define RIKKA_BROWSER_TAB_PAGE_H_

#include <cstdint>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "ui/views/widget/widget.h"

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace views {
class FocusManager;
class WidgetDelegate;
}  // namespace views

class BrowserWindowInterface;
class ExtensionKeybindingRegistryViews;

namespace rikka {

class PageRules;
class PageScripts;
class PageView;
class TabStatus;

// Shows the page of one tab in a view of its own, which lasts as long as the tab.
class TabPage {
 public:
  TabPage(BrowserWindowInterface& window, tabs::TabInterface& tab);
  TabPage(const TabPage&) = delete;
  TabPage& operator=(const TabPage&) = delete;
  ~TabPage();

  static TabPage* Find(int32_t id);
  // The page of the tab whose contents these are, or null.
  static TabPage* Showing(const content::WebContents* contents);

  int32_t id() const { return id_; }
  tabs::TabInterface& tab() const { return *tab_; }
  BrowserWindowInterface& window() const { return *window_; }
  content::WebContents& contents() const;
  views::Widget& widget() const { return *widget_; }
  PageView& page_view() const { return *page_view_; }
  TabStatus& status() const { return *status_; }
  PageScripts& scripts() const { return *scripts_; }

  // Whether the host decides about the pages that the tab goes to.
  bool asks_navigation() const { return asks_navigation_; }
  void set_asks_navigation(bool asks) { asks_navigation_ = asks; }

  int IndexInWindow() const;
  void Activate();
  // Asks the page first unless forced.
  void Close(bool force);
  void Save() const;

  // Shows what is now the tab's page, such as one that was discarded and loaded anew.
  void UpdateContents();
  void EnterWindow(BrowserWindowInterface& window);

  // Says that the tab is there, and then how its page is. The request is the host's that the tab answers, if any.
  void Announce(int index, bool active, uint32_t request);
  void SendMoved(int index) const;
  void SendActivated() const;

 private:
  void OnCloseRequested(views::Widget::ClosedReason reason);

  raw_ptr<BrowserWindowInterface> window_;
  const raw_ref<tabs::TabInterface> tab_;
  const int32_t id_;
  bool asks_navigation_ = false;
  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<PageView> page_view_ = nullptr;
  std::unique_ptr<ExtensionKeybindingRegistryViews> extension_keys_;
  std::unique_ptr<TabStatus> status_;
  std::unique_ptr<PageRules> rules_;
  std::unique_ptr<PageScripts> scripts_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_TAB_PAGE_H_
