#include "rikka/browser/hosted_location_bar.h"

#include <optional>

#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/bubble_anchor_util_views.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"

namespace rikka {

HostedLocationBar::HostedLocationBar(BrowserWindowInterface& browser)
    : LocationBar(chrome::BrowserCommandController::From(&browser)), browser_(browser) {}
HostedLocationBar::~HostedLocationBar() = default;

void HostedLocationBar::FocusLocation(bool is_user_initiated, bool clear_focus_if_failed) {}
void HostedLocationBar::FocusSearch() {}
void HostedLocationBar::UpdateFocusBehavior(bool toolbar_visible) {}
void HostedLocationBar::UpdateContentSettingsIcons() {}
void HostedLocationBar::SaveStateToContents(content::WebContents* contents) {}
void HostedLocationBar::Revert() {}

OmniboxView* HostedLocationBar::GetOmniboxView() {
  return nullptr;
}

OmniboxPopupView* HostedLocationBar::GetOmniboxPopupView() {
  return nullptr;
}

OmniboxController* HostedLocationBar::GetOmniboxController() {
  return nullptr;
}

bool HostedLocationBar::ShouldCloseOmniboxPopup(ui::MouseEvent* event) {
  return false;
}

content::WebContents* HostedLocationBar::GetWebContents() {
  return browser_->GetTabStripModel()->GetActiveWebContents();
}

LocationBarModel* HostedLocationBar::GetLocationBarModel() {
  return nullptr;
}

std::optional<bubble_anchor_util::AnchorConfiguration> HostedLocationBar::GetChipAnchor() {
  return std::nullopt;
}

ChipController* HostedLocationBar::GetChipController() {
  return nullptr;
}

void HostedLocationBar::AnnounceAlert(const std::u16string& announcement) {}
void HostedLocationBar::OnChanged() {}
void HostedLocationBar::UpdateWithoutTabRestore() {}

ui::TrackedElement* HostedLocationBar::GetAnchorOrNull() {
  return nullptr;
}

BrowserWindowInterface* HostedLocationBar::GetBrowser() {
  return &*browser_;
}

Profile* HostedLocationBar::GetProfile() {
  return browser_->GetProfile();
}

bool HostedLocationBar::IsInitialized() const {
  return true;
}

bool HostedLocationBar::IsVisible() const {
  return false;
}

bool HostedLocationBar::IsDrawn() const {
  return false;
}

bool HostedLocationBar::IsFullscreen() const {
  return false;
}

bool HostedLocationBar::IsEditingOrEmpty() const {
  return false;
}

bool HostedLocationBar::IsMouseHovered() const {
  return false;
}

bool HostedLocationBar::IsFocusWithin() const {
  return false;
}

void HostedLocationBar::InvalidateLayout() {}

gfx::Rect HostedLocationBar::Bounds() const {
  return gfx::Rect();
}

gfx::Rect HostedLocationBar::BoundsInScreen() const {
  return gfx::Rect();
}

gfx::Size HostedLocationBar::MinimumSize() const {
  return gfx::Size();
}

gfx::Size HostedLocationBar::PreferredSize() const {
  return gfx::Size();
}

void HostedLocationBar::Update(content::WebContents* contents) {}
void HostedLocationBar::ResetTabState(content::WebContents* contents) {}

bool HostedLocationBar::HasSecurityStateChanged() {
  return false;
}

LocationBarTesting* HostedLocationBar::GetLocationBarForTesting() {
  return nullptr;
}

}  // namespace rikka
