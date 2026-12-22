#ifndef RIKKA_BROWSER_TAB_PAGE_H_
#define RIKKA_BROWSER_TAB_PAGE_H_

#include <cstdint>
#include <memory>
#include <string>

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
class WebView;
class WidgetDelegate;
}  // namespace views

class BrowserWindowInterface;

namespace rikka {

// Shows the page of one tab in a view of its own, which lasts as long as the tab is in its window.
class TabPage {
 public:
  TabPage(BrowserWindowInterface& window, tabs::TabInterface& tab);
  TabPage(const TabPage&) = delete;
  TabPage& operator=(const TabPage&) = delete;
  ~TabPage();

  static TabPage* Find(int32_t id);

  int32_t id() const { return id_; }
  tabs::TabInterface& tab() const { return *tab_; }
  content::WebContents& contents() const;
  views::Widget& widget() const { return *widget_; }

  void Activate();
  void Close();

  // Shows what is now the tab's page, such as one that was discarded and loaded anew.
  void UpdateContents();

  void SendOpened(uint32_t index);
  // Tells the host how the tab is, if that changed.
  void SendChanged();
  void SendMoved(uint32_t index);
  void SendActivated();

 private:
  void OnCloseRequested(views::Widget::ClosedReason reason);
  std::string SerializedState() const;
  int32_t IndexInWindow() const;

  const raw_ref<BrowserWindowInterface> window_;
  const raw_ref<tabs::TabInterface> tab_;
  const int32_t id_;
  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::WebView> web_view_ = nullptr;
  std::string sent_state_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_TAB_PAGE_H_
