#include "rikka/browser/tab_page.h"

#include <map>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "rikka/channel/host_connection.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/gurl.h"

namespace rikka {

namespace {

// Until the host lays the view out.
constexpr gfx::Rect kInitialBounds(1280, 720);

std::map<int32_t, raw_ptr<TabPage>>& Pages() {
  static base::NoDestructor<std::map<int32_t, raw_ptr<TabPage>>> pages;
  return *pages;
}

}  // namespace

TabPage::TabPage(BrowserWindowInterface& window, tabs::TabInterface& tab)
    : window_(window),
      tab_(tab),
      id_(sessions::SessionTabHelper::IdForTab(tab.GetContents()).id()) {
  auto web_view = std::make_unique<views::WebView>(tab.GetContents()->GetBrowserContext());
  web_view_ = web_view.get();

  delegate_ = std::make_unique<views::WidgetDelegate>();
  delegate_->SetCanResize(true);
  delegate_->SetCanFullscreen(true);
  delegate_->SetCanActivate(true);
  delegate_->SetContentsView(std::move(web_view));

  views::Widget::InitParams params(views::Widget::InitParams::CLIENT_OWNS_WIDGET,
                                   views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.name = "RikkaTab";
  params.delegate = delegate_.get();
  params.bounds = kInitialBounds;
  widget_ = std::make_unique<views::Widget>();
  widget_->Init(std::move(params));
  widget_->MakeCloseSynchronous(
      base::BindOnce(&TabPage::OnCloseRequested, base::Unretained(this)));

  Pages()[id_] = this;
  web_view_->SetWebContents(tab.GetContents());
  widget_->ShowInactive();
}

TabPage::~TabPage() {
  Pages().erase(id_);
  engine::FromEngine message;
  message.mutable_tab_closed()->set_tab(id_);
  HostConnection::Get().Send(message);
  // The page outlives the view when the tab moves to another window.
  web_view_->SetWebContents(nullptr);
  web_view_ = nullptr;
  widget_.reset();
}

TabPage* TabPage::Find(int32_t id) {
  auto found = Pages().find(id);
  return found == Pages().end() ? nullptr : found->second.get();
}

content::WebContents& TabPage::contents() const {
  return *tab_->GetContents();
}

int32_t TabPage::IndexInWindow() const {
  return window_->GetTabStripModel()->GetIndexOfTab(&*tab_);
}

void TabPage::Activate() {
  window_->GetTabStripModel()->ActivateTabAt(IndexInWindow());
}

void TabPage::Close() {
  // Pages may ask to stay, and history learns of the tab.
  window_->GetTabStripModel()->CloseWebContentsAt(
      IndexInWindow(), TabCloseTypes::CLOSE_USER_GESTURE | TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
}

void TabPage::OnCloseRequested(views::Widget::ClosedReason reason) {
  widget_->MakeCloseSynchronous(
      base::BindOnce(&TabPage::OnCloseRequested, base::Unretained(this)));
  Close();
}

void TabPage::UpdateContents() {
  web_view_->SetWebContents(tab_->GetContents());
  SendChanged();
}

std::string TabPage::SerializedState() const {
  content::WebContents& page = contents();
  engine::TabState state;
  state.set_url(page.GetVisibleURL().spec());
  state.set_title(base::UTF16ToUTF8(page.GetTitle()));
  state.set_loading(page.IsLoading());
  state.set_can_go_back(page.GetController().CanGoBack());
  state.set_can_go_forward(page.GetController().CanGoForward());
  state.set_audible(page.IsCurrentlyAudible());
  state.set_crashed(page.IsCrashed());
  return state.SerializeAsString();
}

void TabPage::SendOpened(uint32_t index) {
  sent_state_ = SerializedState();
  engine::FromEngine message;
  engine::TabOpened* opened = message.mutable_tab_opened();
  opened->set_tab(id_);
  opened->set_window(window_->GetSessionID().id());
  opened->set_view(
      static_cast<uint32_t>(widget_->GetNativeWindow()->GetHost()->GetAcceleratedWidget()));
  opened->set_index(index);
  opened->mutable_state()->ParseFromString(sent_state_);
  HostConnection::Get().Send(message);
}

void TabPage::SendChanged() {
  std::string state = SerializedState();
  if (state == sent_state_) {
    return;
  }
  sent_state_ = std::move(state);
  engine::FromEngine message;
  message.mutable_tab_changed()->set_tab(id_);
  message.mutable_tab_changed()->mutable_state()->ParseFromString(sent_state_);
  HostConnection::Get().Send(message);
}

void TabPage::SendMoved(uint32_t index) {
  engine::FromEngine message;
  message.mutable_tab_moved()->set_tab(id_);
  message.mutable_tab_moved()->set_index(index);
  HostConnection::Get().Send(message);
}

void TabPage::SendActivated() {
  engine::FromEngine message;
  message.mutable_tab_activated()->set_tab(id_);
  HostConnection::Get().Send(message);
}

}  // namespace rikka
