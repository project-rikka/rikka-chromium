#include "rikka/browser/hosted_window.h"

#include <optional>
#include <utility>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_bubble_hide_callback.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_bubble_type.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/find_bar/find_bar.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/unload_controller.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/eye_dropper.h"
#include "content/public/browser/keyboard_event_processing_result.h"
#include "content/public/browser/web_contents.h"
#include "rikka/browser/tab_page.h"
#include "rikka/channel/host_connection.h"
#include "rikka/ozone/key_serial.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/aura/window.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/widget/widget.h"

namespace rikka {

namespace {

uint32_t g_request = 0;

engine::WindowOpened::Kind ToMessage(BrowserWindowInterface::Type type) {
  switch (type) {
    case BrowserWindowInterface::TYPE_NORMAL:
      return engine::WindowOpened::KIND_NORMAL;
    case BrowserWindowInterface::TYPE_POPUP:
    case BrowserWindowInterface::TYPE_FLOATING:
      return engine::WindowOpened::KIND_POPUP;
    case BrowserWindowInterface::TYPE_APP:
    case BrowserWindowInterface::TYPE_APP_POPUP:
      return engine::WindowOpened::KIND_APP;
    case BrowserWindowInterface::TYPE_DEVTOOLS:
      return engine::WindowOpened::KIND_DEVTOOLS;
  }
}

}  // namespace

HostedWindow::ScopedRequest::ScopedRequest(uint32_t request) : reset_(&g_request, request) {}
HostedWindow::ScopedRequest::~ScopedRequest() = default;

HostedWindow::HostedWindow(BrowserWindowInterface& browser)
    : browser_(browser),
      location_bar_(std::make_unique<HostedLocationBar>(browser)),
      side_panel_(std::make_unique<HostedSidePanel>(browser)) {
  engine::FromEngine message;
  engine::WindowOpened* opened = message.mutable_window_opened();
  opened->set_window(browser_->GetSessionID().id());
  opened->set_kind(ToMessage(browser_->GetType()));
  opened->set_incognito(browser_->GetProfile()->IsOffTheRecord());
  opened->set_request(std::exchange(g_request, 0));
  HostConnection::Get().Send(message);
  browser_->GetTabStripModel()->AddObserver(this);
}

HostedWindow::~HostedWindow() {
  dialog_observers_.Notify(&web_modal::ModalDialogHostObserver::OnHostDestroying);
  browser_->GetFeatures().TearDownPreBrowserWindowDestruction();
  browser_->GetTabStripModel()->RemoveObserver(this);
  pages_.clear();
  engine::FromEngine message;
  message.mutable_window_closed()->set_window(browser_->GetSessionID().id());
  HostConnection::Get().Send(message);
}

TabPage* HostedWindow::ActivePage() const {
  auto found = pages_.find(browser_->GetActiveTabInterface());
  return found == pages_.end() ? nullptr : found->second.get();
}

void HostedWindow::AddPage(tabs::TabInterface& tab, int index) {
  auto page = std::make_unique<TabPage>(*browser_, tab);
  page->SendOpened(static_cast<uint32_t>(index));
  pages_.insert_or_assign(&tab, std::move(page));
}

void HostedWindow::OnTabStripModelChanged(TabStripModel* tab_strip_model,
                                          const TabStripModelChange& change,
                                          const TabStripSelectionChange& selection) {
  switch (change.type()) {
    case TabStripModelChange::kInserted:
      for (const TabStripModelChange::ContentsWithIndex& inserted :
           change.GetInsert()->contents) {
        AddPage(*inserted.tab, inserted.index);
      }
      break;
    case TabStripModelChange::kRemoved:
      for (const TabStripModelChange::RemovedTab& removed : change.GetRemove()->contents) {
        pages_.erase(removed.tab);
      }
      break;
    case TabStripModelChange::kMoved: {
      auto moved = pages_.find(change.GetMove()->tab);
      if (moved != pages_.end()) {
        moved->second->SendMoved(static_cast<uint32_t>(change.GetMove()->to_index));
      }
      break;
    }
    case TabStripModelChange::kReplaced: {
      auto replaced = pages_.find(change.GetReplace()->tab);
      if (replaced != pages_.end()) {
        replaced->second->UpdateContents();
      }
      break;
    }
    case TabStripModelChange::kSelectionOnly:
      break;
  }
  if (selection.active_tab_changed()) {
    if (TabPage* page = ActivePage()) {
      page->SendActivated();
    }
  }
}

void HostedWindow::OnTabChangedAt(tabs::TabInterface* tab, TabChangeType change_type) {
  auto changed = pages_.find(tab);
  if (changed != pages_.end()) {
    changed->second->SendChanged();
  }
}

bool HostedWindow::IsActive() const {
  const TabPage* page = ActivePage();
  return page && page->widget().IsActive();
}

bool HostedWindow::IsMaximized() const {
  return false;
}

bool HostedWindow::IsMinimized() const {
  return false;
}

bool HostedWindow::IsFullscreen() const {
  const TabPage* page = ActivePage();
  return page && page->widget().IsFullscreen();
}

gfx::NativeWindow HostedWindow::GetNativeWindow() const {
  const TabPage* page = ActivePage();
  return page ? page->widget().GetNativeWindow() : gfx::NativeWindow();
}

gfx::Rect HostedWindow::GetRestoredBounds() const {
  return GetBounds();
}

ui::mojom::WindowShowState HostedWindow::GetRestoredState() const {
  return ui::mojom::WindowShowState::kDefault;
}

gfx::Rect HostedWindow::GetBounds() const {
  const TabPage* page = ActivePage();
  return page ? page->widget().GetWindowBoundsInScreen() : gfx::Rect();
}

void HostedWindow::Show() {
  visible_ = true;
  Activate();
}

void HostedWindow::Hide() {
  visible_ = false;
}

bool HostedWindow::IsVisible() const {
  return visible_;
}

void HostedWindow::ShowInactive() {
  visible_ = true;
}

void HostedWindow::Close() {
  // Pages may ask to stay. Once they agree, closing goes on here with no tabs left.
  UnloadController::From(&*browser_)->OnWindowClosing();
}

void HostedWindow::Activate() {
  if (TabPage* page = ActivePage()) {
    page->widget().Activate();
  }
}

void HostedWindow::Deactivate() {
  if (TabPage* page = ActivePage()) {
    page->widget().Deactivate();
  }
}

// The host sizes and stacks its windows.
void HostedWindow::Maximize() {}
void HostedWindow::Minimize() {}
void HostedWindow::Restore() {}
void HostedWindow::SetBounds(const gfx::Rect& bounds) {}
void HostedWindow::FlashFrame(bool flash) {}
ui::ZOrderLevel HostedWindow::GetZOrderLevel() const {
  return ui::ZOrderLevel::kNormal;
}
void HostedWindow::SetZOrderLevel(ui::ZOrderLevel order) {}

bool HostedWindow::IsOnCurrentWorkspace() const {
  return true;
}

bool HostedWindow::IsVisibleOnScreen() const {
  return visible_;
}

void HostedWindow::SetTopControlsShownRatio(content::WebContents* web_contents, float ratio) {}

bool HostedWindow::DoBrowserControlsShrinkRendererSize(
    const content::WebContents* contents) const {
  return false;
}

ui::NativeTheme* HostedWindow::GetNativeTheme() {
  return ui::NativeTheme::GetInstanceForNativeUi();
}

const ui::ThemeProvider* HostedWindow::GetThemeProvider() const {
  return &ThemeService::GetThemeProviderForProfile(browser_->GetProfile());
}

const ui::ColorProvider* HostedWindow::GetColorProvider() const {
  const TabPage* page = ActivePage();
  return page ? page->widget().GetColorProvider() : nullptr;
}

int HostedWindow::GetTopControlsHeight() const {
  return 0;
}

void HostedWindow::SetTopControlsGestureScrollInProgress(bool in_progress) {}

std::vector<StatusBubble*> HostedWindow::GetStatusBubbles() {
  return {};
}

void HostedWindow::UpdateTitleBar() {}

void HostedWindow::UpdateLoadingAnimations(bool is_visible) {}

void HostedWindow::OnActiveTabChanged(content::WebContents* old_contents,
                                      content::WebContents* new_contents,
                                      int index,
                                      int reason) {}

void HostedWindow::OnTabDetached(content::WebContents* contents, bool was_active) {}

gfx::Size HostedWindow::GetContentsSize() const {
  return GetBounds().size();
}

void HostedWindow::SetContentsSize(const gfx::Size& size) {}

autofill::AutofillBubbleHandler* HostedWindow::GetAutofillBubbleHandler() {
  return nullptr;
}

LocationBar* HostedWindow::GetLocationBar() const {
  return location_bar_.get();
}

ui::AcceleratorProvider* HostedWindow::GetAcceleratorProvider() {
  return this;
}

PinnedToolbarActions* HostedWindow::GetPinnedToolbarActions() {
  return nullptr;
}

void HostedWindow::SetFocusToLocationBar(bool is_user_initiated) {}
void HostedWindow::UpdateReloadStopState(bool is_loading, bool force) {}
void HostedWindow::UpdateToolbar(content::WebContents* contents) {}
bool HostedWindow::UpdateToolbarSecurityState() {
  return false;
}
void HostedWindow::UpdateCustomTabBarVisibility(bool visible, bool animate) {}
void HostedWindow::ResetToolbarTabState(content::WebContents* contents) {}
void HostedWindow::FocusToolbar() {}
void HostedWindow::ToolbarSizeChanged(bool is_animating) {}
void HostedWindow::TabDraggingStatusChanged(bool is_dragging) {}
void HostedWindow::LinkOpeningFromGesture(ui::mojom::WindowOpenDisposition disposition) {}
void HostedWindow::FocusAppMenu() {}

bool HostedWindow::IsTabStripEditable() const {
  return true;
}

void HostedWindow::DisableTabStripEditingForTesting() {}

bool HostedWindow::IsToolbarVisible() const {
  return false;
}

bool HostedWindow::IsToolbarShowing() const {
  return false;
}

bool HostedWindow::IsLocationBarVisible() const {
  return false;
}

void HostedWindow::ShowUpdateChromeDialog() {}

void HostedWindow::ShowIntentPickerBubble(std::vector<apps::IntentPickerAppInfo> app_info,
                                          bool show_stay_in_chrome,
                                          bool show_remember_selection,
                                          apps::IntentPickerBubbleType bubble_type,
                                          const std::optional<url::Origin>& initiating_origin,
                                          IntentPickerResponse callback) {}

void HostedWindow::ShowBookmarkBubble(const GURL& url, bool already_bookmarked) {}

ShowTranslateBubbleResult HostedWindow::ShowTranslateBubble(content::WebContents* contents,
                                                            translate::TranslateStep step,
                                                            const std::string& source_language,
                                                            const std::string& target_language,
                                                            translate::TranslateErrors error_type,
                                                            bool is_user_gesture) {
  return ShowTranslateBubbleResult::kBrowserWindowNotValid;
}

DownloadBubbleUIController* HostedWindow::GetDownloadBubbleUIController() {
  return nullptr;
}

void HostedWindow::ConfirmBrowserCloseWithPendingDownloads(
    int download_count,
    DownloadCloseType dialog_type,
    base::OnceCallback<void(bool)> callback) {
  // The host asks before it closes a window that still downloads.
  std::move(callback).Run(true);
}

void HostedWindow::ShowAppMenu() {}

void HostedWindow::PreHandleDragUpdate(const content::DropData& drop_data,
                                       const gfx::PointF& point) {}
void HostedWindow::PreHandleDragExit() {}
void HostedWindow::HandleDragEnded() {}

content::KeyboardEventProcessingResult HostedWindow::PreHandleKeyboardEvent(
    const input::NativeWebKeyboardEvent& event) {
  // The host keeps the shortcuts that no page may take from reaching the engine.
  return content::KeyboardEventProcessingResult::NOT_HANDLED;
}

bool HostedWindow::HandleKeyboardEvent(const input::NativeWebKeyboardEvent& event) {
  if (event.GetType() != blink::WebInputEvent::Type::kRawKeyDown || !event.os_event) {
    return false;
  }
  const std::optional<uint32_t> serial = KeySerialOf(*event.os_event);
  if (!serial) {
    return false;
  }
  engine::FromEngine message;
  message.mutable_key_unhandled()->set_serial(*serial);
  HostConnection::Get().Send(message);
  return true;
}

std::unique_ptr<FindBar> HostedWindow::CreateFindBar() {
  return nullptr;
}

web_modal::WebContentsModalDialogHost* HostedWindow::GetWebContentsModalDialogHost() {
  return this;
}

web_modal::WebContentsModalDialogHost* HostedWindow::GetWebContentsModalDialogHostFor(
    content::WebContents* web_contents) {
  return this;
}

void HostedWindow::ShowAvatarBubbleFromAvatarButton(bool is_source_accelerator) {}

void HostedWindow::ShowHatsDialog(const std::string& site_id,
                                  const std::optional<std::string>& hats_histogram_name,
                                  const std::optional<uint64_t> hats_survey_ukm_id,
                                  base::OnceClosure success_callback,
                                  base::OnceClosure failure_callback,
                                  const SurveyBitsData& product_specific_bits_data,
                                  const SurveyStringData& product_specific_string_data) {
  std::move(failure_callback).Run();
}

ExclusiveAccessContext* HostedWindow::GetExclusiveAccessContext() {
  return this;
}

std::string HostedWindow::GetWorkspace() const {
  return std::string();
}

bool HostedWindow::IsVisibleOnAllWorkspaces() const {
  return false;
}

void HostedWindow::ShowEmojiPanel() {}

std::unique_ptr<content::EyeDropper> HostedWindow::OpenEyeDropper(
    content::RenderFrameHost* frame,
    content::EyeDropperListener* listener) {
  return nullptr;
}

void HostedWindow::ShowCaretBrowsingDialog() {}
void HostedWindow::CreateTabSearchBubble() {}
void HostedWindow::CloseTabSearchBubble() {}
void HostedWindow::ShowIncognitoClearBrowsingDataDialog() {}
void HostedWindow::ShowIncognitoHistoryDisclaimerDialog() {}

bool HostedWindow::IsUnframedModeEnabled() const {
  return false;
}

bool HostedWindow::GetCanResize() {
  return true;
}

ui::mojom::WindowShowState HostedWindow::GetWindowShowState() const {
  return IsFullscreen() ? ui::mojom::WindowShowState::kFullscreen
                        : ui::mojom::WindowShowState::kDefault;
}

void HostedWindow::ShowChromeLabs() {}

BrowserView* HostedWindow::AsBrowserView() {
  return nullptr;
}

void HostedWindow::DeleteBrowserWindow() {
  delete this;
}

Profile* HostedWindow::GetProfile() {
  return browser_->GetProfile();
}

void HostedWindow::EnterFullscreen(const url::Origin& origin,
                                   ExclusiveAccessBubbleType bubble_type,
                                   FullscreenTabParams fullscreen_tab_params) {
  if (TabPage* page = ActivePage()) {
    page->widget().SetFullscreen(true);
    ExclusiveAccessManager::From(&*browser_)
        ->fullscreen_controller()
        ->WindowFullscreenStateChanged();
  }
}

void HostedWindow::ExitFullscreen() {
  if (TabPage* page = ActivePage()) {
    page->widget().SetFullscreen(false);
    ExclusiveAccessManager::From(&*browser_)
        ->fullscreen_controller()
        ->WindowFullscreenStateChanged();
  }
}

void HostedWindow::UpdateExclusiveAccessBubble(
    const ExclusiveAccessBubbleParams& params,
    ExclusiveAccessBubbleHideCallback first_hide_callback) {
  if (first_hide_callback) {
    std::move(first_hide_callback).Run(ExclusiveAccessBubbleHideReason::kNotShown);
  }
}

bool HostedWindow::IsExclusiveAccessBubbleDisplayed() const {
  return false;
}

void HostedWindow::OnExclusiveAccessUserInput() {}

content::WebContents* HostedWindow::GetWebContentsForExclusiveAccess() {
  return browser_->GetTabStripModel()->GetActiveWebContents();
}

bool HostedWindow::CanUserEnterFullscreen() const {
  return true;
}

bool HostedWindow::CanUserExitFullscreen() const {
  return true;
}

gfx::NativeView HostedWindow::GetHostView() const {
  const TabPage* page = ActivePage();
  return page ? page->widget().GetNativeView() : gfx::NativeView();
}

gfx::Point HostedWindow::GetDialogPosition(const gfx::Size& size) {
  return gfx::Point((GetContentsSize().width() - size.width()) / 2, 0);
}

bool HostedWindow::ShouldActivateDialog() const {
  return IsActive();
}

gfx::Size HostedWindow::GetMaximumDialogSize() {
  return GetContentsSize();
}

void HostedWindow::AddObserver(web_modal::ModalDialogHostObserver* observer) {
  dialog_observers_.AddObserver(observer);
}

void HostedWindow::RemoveObserver(web_modal::ModalDialogHostObserver* observer) {
  dialog_observers_.RemoveObserver(observer);
}

bool HostedWindow::GetAcceleratorForCommandId(int command_id,
                                              ui::Accelerator* accelerator) const {
  return false;
}

}  // namespace rikka
