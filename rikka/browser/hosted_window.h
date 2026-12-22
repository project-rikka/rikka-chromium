#ifndef RIKKA_BROWSER_HOSTED_WINDOW_H_
#define RIKKA_BROWSER_HOSTED_WINDOW_H_

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/auto_reset.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/observer_list.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_context.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/web_modal/web_contents_modal_dialog_host.h"
#include "rikka/browser/hosted_devtools.h"
#include "rikka/browser/hosted_extensions.h"
#include "rikka/browser/hosted_location_bar.h"
#include "rikka/browser/hosted_side_panel.h"
#include "ui/base/accelerators/accelerator.h"

namespace rikka {

class TabPage;

// A browser window that the host draws. It has no window of its own: each of its tabs is a view.
class HostedWindow : public BrowserWindow,
                     public ExclusiveAccessContext,
                     public web_modal::WebContentsModalDialogHost,
                     public ui::AcceleratorProvider,
                     public TabStripModelObserver {
 public:
  // The window that the host names so, which opens unless it is open. Null when it cannot open.
  static HostedWindow* Open(uint32_t key, bool incognito);
  static HostedWindow* Find(int32_t id);
  static HostedWindow& Of(BrowserWindowInterface& browser);

  // Names the host's request that the tabs opened in its scope answer.
  class ScopedRequest {
   public:
    explicit ScopedRequest(uint32_t request);
    ~ScopedRequest();

   private:
    base::AutoReset<uint32_t> reset_;
  };

  // Marks what happens in its scope as the host's own doing.
  class ScopedHostAction {
   public:
    ScopedHostAction();
    ~ScopedHostAction();

   private:
    base::AutoReset<bool> reset_;
  };

  explicit HostedWindow(BrowserWindowInterface& browser);
  HostedWindow(const HostedWindow&) = delete;
  HostedWindow& operator=(const HostedWindow&) = delete;
  ~HostedWindow() override;

  BrowserWindowInterface& browser() const { return *browser_; }
  HostedExtensions& extensions() { return *extensions_; }

  // ui::BaseWindow:
  bool IsActive() const override;
  bool IsMaximized() const override;
  bool IsMinimized() const override;
  bool IsFullscreen() const override;  // Also in ExclusiveAccessContext.
  gfx::NativeWindow GetNativeWindow() const override;
  gfx::Rect GetRestoredBounds() const override;
  ui::mojom::WindowShowState GetRestoredState() const override;
  gfx::Rect GetBounds() const override;
  void Show() override;
  void Hide() override;
  bool IsVisible() const override;
  void ShowInactive() override;
  void Close() override;
  void Activate() override;
  void Deactivate() override;
  void Maximize() override;
  void Minimize() override;
  void Restore() override;
  void SetBounds(const gfx::Rect& bounds) override;
  void FlashFrame(bool flash) override;
  ui::ZOrderLevel GetZOrderLevel() const override;
  void SetZOrderLevel(ui::ZOrderLevel order) override;

  // BrowserWindow:
  bool IsOnCurrentWorkspace() const override;
  bool IsVisibleOnScreen() const override;
  void SetTopControlsShownRatio(content::WebContents* web_contents, float ratio) override;
  bool DoBrowserControlsShrinkRendererSize(
      const content::WebContents* contents) const override;
  ui::NativeTheme* GetNativeTheme() override;
  const ui::ThemeProvider* GetThemeProvider() const override;
  const ui::ColorProvider* GetColorProvider() const override;
  int GetTopControlsHeight() const override;
  void SetTopControlsGestureScrollInProgress(bool in_progress) override;
  std::vector<StatusBubble*> GetStatusBubbles() override;
  void UpdateTitleBar() override;
  void UpdateLoadingAnimations(bool is_visible) override;
  void OnActiveTabChanged(content::WebContents* old_contents,
                          content::WebContents* new_contents,
                          int index,
                          int reason) override;
  void OnTabDetached(content::WebContents* contents, bool was_active) override;
  gfx::Size GetContentsSize() const override;
  void SetContentsSize(const gfx::Size& size) override;
  autofill::AutofillBubbleHandler* GetAutofillBubbleHandler() override;
  LocationBar* GetLocationBar() const override;
  ui::AcceleratorProvider* GetAcceleratorProvider() override;
  PinnedToolbarActions* GetPinnedToolbarActions() override;
  void SetFocusToLocationBar(bool is_user_initiated) override;
  void UpdateReloadStopState(bool is_loading, bool force) override;
  void UpdateToolbar(content::WebContents* contents) override;
  bool UpdateToolbarSecurityState() override;
  void UpdateCustomTabBarVisibility(bool visible, bool animate) override;
  void ResetToolbarTabState(content::WebContents* contents) override;
  void FocusToolbar() override;
  void ToolbarSizeChanged(bool is_animating) override;
  void TabDraggingStatusChanged(bool is_dragging) override;
  void LinkOpeningFromGesture(ui::mojom::WindowOpenDisposition disposition) override;
  void FocusAppMenu() override;
  bool IsTabStripEditable() const override;
  void DisableTabStripEditingForTesting() override;
  bool IsToolbarVisible() const override;
  bool IsToolbarShowing() const override;
  bool IsLocationBarVisible() const override;
  void ShowUpdateChromeDialog() override;
  void ShowIntentPickerBubble(std::vector<apps::IntentPickerAppInfo> app_info,
                              bool show_stay_in_chrome,
                              bool show_remember_selection,
                              apps::IntentPickerBubbleType bubble_type,
                              const std::optional<url::Origin>& initiating_origin,
                              IntentPickerResponse callback) override;
  void ShowBookmarkBubble(const GURL& url, bool already_bookmarked) override;
  ShowTranslateBubbleResult ShowTranslateBubble(content::WebContents* contents,
                                                translate::TranslateStep step,
                                                const std::string& source_language,
                                                const std::string& target_language,
                                                translate::TranslateErrors error_type,
                                                bool is_user_gesture) override;
  DownloadBubbleUIController* GetDownloadBubbleUIController() override;
  void ConfirmBrowserCloseWithPendingDownloads(
      int download_count,
      DownloadCloseType dialog_type,
      base::OnceCallback<void(bool)> callback) override;
  void ShowAppMenu() override;
  void PreHandleDragUpdate(const content::DropData& drop_data,
                           const gfx::PointF& point) override;
  void PreHandleDragExit() override;
  void HandleDragEnded() override;
  content::KeyboardEventProcessingResult PreHandleKeyboardEvent(
      const input::NativeWebKeyboardEvent& event) override;
  bool HandleKeyboardEvent(const input::NativeWebKeyboardEvent& event) override;
  std::unique_ptr<FindBar> CreateFindBar() override;
  web_modal::WebContentsModalDialogHost* GetWebContentsModalDialogHost() override;
  web_modal::WebContentsModalDialogHost* GetWebContentsModalDialogHostFor(
      content::WebContents* web_contents) override;
  void ShowAvatarBubbleFromAvatarButton(bool is_source_accelerator) override;
  void ShowHatsDialog(const std::string& site_id,
                      const std::optional<std::string>& hats_histogram_name,
                      const std::optional<uint64_t> hats_survey_ukm_id,
                      base::OnceClosure success_callback,
                      base::OnceClosure failure_callback,
                      const SurveyBitsData& product_specific_bits_data,
                      const SurveyStringData& product_specific_string_data) override;
  ExclusiveAccessContext* GetExclusiveAccessContext() override;
  std::string GetWorkspace() const override;
  bool IsVisibleOnAllWorkspaces() const override;
  void ShowEmojiPanel() override;
  std::unique_ptr<content::EyeDropper> OpenEyeDropper(
      content::RenderFrameHost* frame,
      content::EyeDropperListener* listener) override;
  void ShowCaretBrowsingDialog() override;
  void CreateTabSearchBubble() override;
  void CloseTabSearchBubble() override;
  void ShowIncognitoClearBrowsingDataDialog() override;
  void ShowIncognitoHistoryDisclaimerDialog() override;
  bool IsUnframedModeEnabled() const override;
  bool GetCanResize() override;
  ui::mojom::WindowShowState GetWindowShowState() const override;
  void ShowChromeLabs() override;
  BrowserView* AsBrowserView() override;

  // ExclusiveAccessContext:
  Profile* GetProfile() override;
  void EnterFullscreen(const url::Origin& origin,
                       ExclusiveAccessBubbleType bubble_type,
                       FullscreenTabParams fullscreen_tab_params) override;
  void ExitFullscreen() override;
  void UpdateExclusiveAccessBubble(
      const ExclusiveAccessBubbleParams& params,
      ExclusiveAccessBubbleHideCallback first_hide_callback) override;
  bool IsExclusiveAccessBubbleDisplayed() const override;
  void OnExclusiveAccessUserInput() override;
  content::WebContents* GetWebContentsForExclusiveAccess() override;
  bool CanUserEnterFullscreen() const override;
  bool CanUserExitFullscreen() const override;

  // web_modal::WebContentsModalDialogHost:
  gfx::NativeView GetHostView() const override;
  gfx::Point GetDialogPosition(const gfx::Size& size) override;
  bool ShouldActivateDialog() const override;
  gfx::Size GetMaximumDialogSize() override;
  void AddObserver(web_modal::ModalDialogHostObserver* observer) override;
  void RemoveObserver(web_modal::ModalDialogHostObserver* observer) override;

  // ui::AcceleratorProvider:
  bool GetAcceleratorForCommandId(int command_id,
                                  ui::Accelerator* accelerator) const override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel* tab_strip_model,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab, TabChangeType change_type) override;

 protected:
  // BrowserWindow:
  void DeleteBrowserWindow() override;

 private:
  TabPage* ActivePage() const;
  void AddPage(tabs::TabInterface& tab, int index, bool active);

  const raw_ref<BrowserWindowInterface> browser_;
  // The host's name for the window; zero without one.
  const uint32_t key_;
  std::unique_ptr<HostedLocationBar> location_bar_;
  std::unique_ptr<HostedSidePanel> side_panel_;
  std::unique_ptr<HostedExtensions> extensions_;
  std::unique_ptr<HostedDevtools> devtools_;
  std::map<tabs::TabInterface*, std::unique_ptr<TabPage>> pages_;
  bool visible_ = false;
  base::ObserverList<web_modal::ModalDialogHostObserver> dialog_observers_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_WINDOW_H_
