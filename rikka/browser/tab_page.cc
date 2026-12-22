#include "rikka/browser/tab_page.h"

#include <map>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/extensions/extension_keybinding_registry_views.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "rikka/blocking/page_rules.h"
#include "rikka/browser/page_scripts.h"
#include "rikka/browser/page_view.h"
#include "rikka/browser/saved_tab.h"
#include "rikka/browser/tab_status.h"
#include "rikka/channel/host_connection.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget_delegate.h"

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
    : window_(&window),
      tab_(tab),
      id_(sessions::SessionTabHelper::IdForTab(tab.GetContents()).id()) {
  auto page_view = std::make_unique<PageView>(tab.GetContents()->GetBrowserContext());
  page_view_ = page_view.get();

  delegate_ = std::make_unique<views::WidgetDelegate>();
  delegate_->SetCanResize(true);
  delegate_->SetCanFullscreen(true);
  delegate_->SetCanActivate(true);
  delegate_->SetInitiallyFocusedView(&page_view->page());
  delegate_->SetContentsView(std::move(page_view));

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
  page_view_->SetPage(tab.GetContents());
}

TabPage::~TabPage() {
  Pages().erase(id_);
  scripts_.reset();
  rules_.reset();
  status_.reset();
  engine::FromEngine message;
  message.mutable_tab_closed()->set_tab(id_);
  HostConnection::Get().Send(message);
  extension_keys_.reset();
  page_view_->SetPage(nullptr);
  page_view_ = nullptr;
  widget_.reset();
}

TabPage* TabPage::Find(int32_t id) {
  auto found = Pages().find(id);
  return found == Pages().end() ? nullptr : found->second.get();
}

TabPage* TabPage::Showing(const content::WebContents* contents) {
  for (const auto& [id, page] : Pages()) {
    if (&page->contents() == contents) {
      return page;
    }
  }
  return nullptr;
}

content::WebContents& TabPage::contents() const {
  return *tab_->GetContents();
}

int TabPage::IndexInWindow() const {
  return window_->GetTabStripModel()->GetIndexOfTab(&*tab_);
}

void TabPage::Activate() {
  window_->GetTabStripModel()->ActivateTabAt(IndexInWindow());
}

void TabPage::Close(bool force) {
  TabStripModel& strip = *window_->GetTabStripModel();
  if (force) {
    strip.DetachAndDeleteWebContentsAt(IndexInWindow());
    return;
  }
  strip.CloseWebContentsAt(IndexInWindow(), TabCloseTypes::CLOSE_USER_GESTURE |
                                                TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
}

void TabPage::OnCloseRequested(views::Widget::ClosedReason reason) {
  widget_->MakeCloseSynchronous(
      base::BindOnce(&TabPage::OnCloseRequested, base::Unretained(this)));
  Close(/*force=*/false);
}

void TabPage::Save() const {
  engine::FromEngine message;
  message.mutable_tab_saved()->set_tab(id_);
  message.mutable_tab_saved()->set_saved(SaveTab(contents()));
  HostConnection::Get().Send(message);
}

void TabPage::UpdateContents() {
  page_view_->SetPage(tab_->GetContents());
  status_ = std::make_unique<TabStatus>(id_, contents());
  rules_ = std::make_unique<PageRules>(contents());
  scripts_ = std::make_unique<PageScripts>(id_, contents(), scripts_->TakeContent());
}

void TabPage::EnterWindow(BrowserWindowInterface& window) {
  window_ = &window;
  extension_keys_ = std::make_unique<ExtensionKeybindingRegistryViews>(
      window.GetProfile(), TabListInterface::From(&window),
      extensions::ExtensionKeybindingRegistry::ALL_EXTENSIONS, widget_->GetFocusManager());
}

void TabPage::Announce(int index, bool active, uint32_t request) {
  engine::FromEngine message;
  engine::TabOpened* opened = message.mutable_tab_opened();
  opened->set_tab(id_);
  opened->set_window(window_->GetSessionID().id());
  opened->set_view(
      static_cast<uint32_t>(widget_->GetNativeWindow()->GetHost()->GetAcceleratedWidget()));
  opened->set_index(static_cast<uint32_t>(index));
  opened->set_request(request);
  if (content::RenderFrameHost* opener = contents().GetOpener()) {
    if (const TabPage* page = Showing(content::WebContents::FromRenderFrameHost(opener))) {
      opened->set_opener(page->id());
    }
  } else if (tabs::TabInterface* tab = window_->GetTabStripModel()->GetOpenerOfTabAt(index)) {
    opened->set_opener(sessions::SessionTabHelper::IdForTab(tab->GetContents()).id());
  }
  opened->set_target(content::DevToolsAgentHost::GetOrCreateFor(&contents())->GetId());
  opened->set_active(active);
  HostConnection::Get().Send(message);
  widget_->ShowInactive();
  EnterWindow(*window_);
  status_ = std::make_unique<TabStatus>(id_, contents());
  rules_ = std::make_unique<PageRules>(contents());
  scripts_ = std::make_unique<PageScripts>(id_, contents(), nullptr);
}

void TabPage::SendMoved(int index) const {
  engine::FromEngine message;
  engine::TabMoved* moved = message.mutable_tab_moved();
  moved->set_tab(id_);
  moved->set_window(window_->GetSessionID().id());
  moved->set_index(static_cast<uint32_t>(index));
  HostConnection::Get().Send(message);
}

void TabPage::SendActivated() const {
  engine::FromEngine message;
  message.mutable_tab_activated()->set_tab(id_);
  HostConnection::Get().Send(message);
}

}  // namespace rikka
