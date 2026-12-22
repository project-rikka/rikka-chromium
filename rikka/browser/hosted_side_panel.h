#ifndef RIKKA_BROWSER_HOSTED_SIDE_PANEL_H_
#define RIKKA_BROWSER_HOSTED_SIDE_PANEL_H_

#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/side_panel/side_panel_ui_base.h"
#include "ui/views/widget/widget.h"

namespace extensions {
class ExtensionSidePanelManager;
}  // namespace extensions

namespace views {
class WidgetDelegate;
}  // namespace views

namespace rikka {

// The side panel of a window: a view of its own, which the host puts beside the page.
class HostedSidePanel : public SidePanelUIBase {
 public:
  explicit HostedSidePanel(BrowserWindowInterface& browser);
  HostedSidePanel(const HostedSidePanel&) = delete;
  HostedSidePanel& operator=(const HostedSidePanel&) = delete;
  ~HostedSidePanel() override;

  // SidePanelUI:
  using SidePanelUIBase::Show;
  void ShowFrom(SidePanelEntryKey entry_key,
                gfx::Rect starting_bounds_in_browser_coordinates) override;
  void Close(SidePanelEntryHideReason hide_reason, bool suppress_animations) override;
  void Toggle(SidePanelEntryKey key, SidePanelOpenTrigger open_trigger) override;
  void OverrideContentsWidth(int width) override;
  void ResetContentsWidthOverride() override;
  content::WebContents* GetWebContentsForTest(SidePanelEntryId id) override;
  void DisableAnimationsForTesting() override;
  void SetNoDelaysForTesting(bool no_delays_for_testing) override;

 protected:
  // SidePanelUIBase:
  void Show(const UniqueKey& entry,
            std::optional<SidePanelOpenTrigger> open_trigger,
            bool suppress_animations) override;
  void PopulateSidePanel(bool suppress_animations,
                         const UniqueKey& unique_key,
                         std::optional<SidePanelOpenTrigger> open_trigger,
                         SidePanelEntry* entry,
                         std::optional<SidePanelNativeView> content_view) override;
  void MaybeShowEntryOnTabStripModelChanged(SidePanelRegistry* old_contextual_registry,
                                            SidePanelRegistry* new_contextual_registry) override;

 private:
  void OnCloseRequested(views::Widget::ClosedReason reason);
  // Takes the entry's content out of the view and closes the view.
  void Clear(SidePanelEntryHideReason reason);

  std::unique_ptr<extensions::ExtensionSidePanelManager> extensions_;
  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> content_ = nullptr;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_SIDE_PANEL_H_
