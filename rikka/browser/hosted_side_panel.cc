#include "rikka/browser/hosted_side_panel.h"

#include <utility>

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "ui/gfx/geometry/rect.h"

namespace rikka {

HostedSidePanel::HostedSidePanel(BrowserWindowInterface& browser)
    : registration_(browser.GetUnownedUserDataHost(), *this) {}
HostedSidePanel::~HostedSidePanel() = default;

void HostedSidePanel::Show(SidePanelEntryId entry_id,
                           std::optional<SidePanelOpenTrigger> open_trigger,
                           bool suppress_animations) {}
void HostedSidePanel::Show(SidePanelEntryKey entry_key,
                           std::optional<SidePanelOpenTrigger> open_trigger,
                           bool suppress_animations) {}
void HostedSidePanel::ShowFrom(SidePanelEntryKey entry_key,
                               gfx::Rect starting_bounds_in_browser_coordinates) {}
void HostedSidePanel::Close(SidePanelEntryHideReason hide_reason, bool suppress_animations) {}
void HostedSidePanel::Toggle(SidePanelEntryKey key, SidePanelOpenTrigger open_trigger) {}

std::optional<SidePanelEntryId> HostedSidePanel::GetCurrentEntryId() const {
  return std::nullopt;
}

int HostedSidePanel::GetCurrentEntryDefaultContentWidth() const {
  return 0;
}

void HostedSidePanel::OverrideContentsWidth(int width) {}
void HostedSidePanel::ResetContentsWidthOverride() {}

bool HostedSidePanel::IsSidePanelShowing() const {
  return false;
}

bool HostedSidePanel::IsSidePanelEntryShowing(const SidePanelEntryKey& entry_key) const {
  return false;
}

bool HostedSidePanel::IsSidePanelEntryShowing(const SidePanelEntryKey& entry_key,
                                              bool for_tab) const {
  return false;
}

base::CallbackListSubscription HostedSidePanel::RegisterSidePanelShown(ShownCallback callback) {
  return on_shown_.Add(std::move(callback));
}

void HostedSidePanel::OnActiveTabChanged(content::WebContents* old_contents,
                                         content::WebContents* new_contents,
                                         bool tab_removed_for_deletion) {}

content::WebContents* HostedSidePanel::GetWebContentsForTest(SidePanelEntryId id) {
  return nullptr;
}

void HostedSidePanel::DisableAnimationsForTesting() {}
void HostedSidePanel::SetNoDelaysForTesting(bool no_delays_for_testing) {}

}  // namespace rikka
