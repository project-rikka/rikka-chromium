#include "rikka/browser/hosted_find_bar.h"

namespace rikka {

HostedFindBar::HostedFindBar() = default;
HostedFindBar::~HostedFindBar() = default;

FindBarController* HostedFindBar::GetFindBarController() const {
  return controller_;
}

void HostedFindBar::SetFindBarController(FindBarController* find_bar_controller) {
  controller_ = find_bar_controller;
}

void HostedFindBar::Show(bool animate, bool focus) {}
void HostedFindBar::Hide(bool animate) {}
void HostedFindBar::SetFocusAndSelection() {}
void HostedFindBar::ClearResults(const find_in_page::FindNotificationDetails& results) {}
void HostedFindBar::StopAnimation() {}
void HostedFindBar::MoveWindowIfNecessary() {}

void HostedFindBar::SetFindTextAndSelectedRange(const std::u16string& find_text,
                                                const gfx::Range& selected_range) {
  text_ = find_text;
  selected_ = selected_range;
}

std::u16string_view HostedFindBar::GetFindText() const {
  return text_;
}

gfx::Range HostedFindBar::GetSelectedRange() const {
  return selected_;
}

bool HostedFindBar::IsMatchCase() const {
  return match_case_;
}

void HostedFindBar::SetMatchCase(bool match_case) {
  match_case_ = match_case;
}

void HostedFindBar::UpdateUIForFindResult(const find_in_page::FindNotificationDetails& result,
                                          const std::u16string& find_text) {}
void HostedFindBar::AudibleAlert() {}

bool HostedFindBar::IsFindBarVisible() const {
  return false;
}

void HostedFindBar::RestoreSavedFocus() {}

bool HostedFindBar::HasGlobalFindPasteboard() const {
  return false;
}

void HostedFindBar::UpdateFindBarForChangedWebContents() {}

bool HostedFindBar::CanPopulateFromSelectedText() {
  return false;
}

const FindBarTesting* HostedFindBar::GetFindBarTesting() const {
  return nullptr;
}

bool HostedFindBar::HasFocus() const {
  return false;
}

void HostedFindBar::CloseOverlappingBubbles() {}

views::Widget* HostedFindBar::GetHostWidget() {
  return nullptr;
}

}  // namespace rikka
