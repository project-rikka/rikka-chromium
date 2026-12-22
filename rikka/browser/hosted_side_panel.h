#ifndef RIKKA_BROWSER_HOSTED_SIDE_PANEL_H_
#define RIKKA_BROWSER_HOSTED_SIDE_PANEL_H_

#include <optional>

#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

namespace rikka {

// The side panel of a window without one: it stays closed. Chromium takes for granted that a window has a panel.
class HostedSidePanel : public SidePanelUI {
 public:
  explicit HostedSidePanel(BrowserWindowInterface& browser);
  HostedSidePanel(const HostedSidePanel&) = delete;
  HostedSidePanel& operator=(const HostedSidePanel&) = delete;
  ~HostedSidePanel() override;

  // SidePanelUI:
  void Show(SidePanelEntryId entry_id,
            std::optional<SidePanelOpenTrigger> open_trigger,
            bool suppress_animations) override;
  void Show(SidePanelEntryKey entry_key,
            std::optional<SidePanelOpenTrigger> open_trigger,
            bool suppress_animations) override;
  void ShowFrom(SidePanelEntryKey entry_key,
                gfx::Rect starting_bounds_in_browser_coordinates) override;
  void Close(SidePanelEntryHideReason hide_reason, bool suppress_animations) override;
  void Toggle(SidePanelEntryKey key, SidePanelOpenTrigger open_trigger) override;
  std::optional<SidePanelEntryId> GetCurrentEntryId() const override;
  int GetCurrentEntryDefaultContentWidth() const override;
  void OverrideContentsWidth(int width) override;
  void ResetContentsWidthOverride() override;
  bool IsSidePanelShowing() const override;
  bool IsSidePanelEntryShowing(const SidePanelEntryKey& entry_key) const override;
  bool IsSidePanelEntryShowing(const SidePanelEntryKey& entry_key, bool for_tab) const override;
  base::CallbackListSubscription RegisterSidePanelShown(ShownCallback callback) override;
  void OnActiveTabChanged(content::WebContents* old_contents,
                          content::WebContents* new_contents,
                          bool tab_removed_for_deletion) override;
  content::WebContents* GetWebContentsForTest(SidePanelEntryId id) override;
  void DisableAnimationsForTesting() override;
  void SetNoDelaysForTesting(bool no_delays_for_testing) override;

 private:
  base::RepeatingCallbackList<void()> on_shown_;
  ui::ScopedUnownedUserData<SidePanelUI> registration_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_SIDE_PANEL_H_
