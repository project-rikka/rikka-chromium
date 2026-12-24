#ifndef RIKKA_BROWSER_HOSTED_FIND_BAR_H_
#define RIKKA_BROWSER_HOSTED_FIND_BAR_H_

#include <string>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/find_bar/find_bar.h"
#include "ui/gfx/range/range.h"

namespace rikka {

// Stands in for the find bar, which the host draws. Chromium makes one as soon as a tab with a search is in a window
// that gets another tab.
class HostedFindBar : public FindBar {
 public:
  HostedFindBar();
  HostedFindBar(const HostedFindBar&) = delete;
  HostedFindBar& operator=(const HostedFindBar&) = delete;
  ~HostedFindBar() override;

  // FindBar:
  FindBarController* GetFindBarController() const override;
  void SetFindBarController(FindBarController* find_bar_controller) override;
  void Show(bool animate, bool focus) override;
  void Hide(bool animate) override;
  void SetFocusAndSelection() override;
  void ClearResults(const find_in_page::FindNotificationDetails& results) override;
  void StopAnimation() override;
  void MoveWindowIfNecessary() override;
  void SetFindTextAndSelectedRange(const std::u16string& find_text,
                                   const gfx::Range& selected_range) override;
  std::u16string_view GetFindText() const override;
  gfx::Range GetSelectedRange() const override;
  bool IsMatchCase() const override;
  void SetMatchCase(bool match_case) override;
  void UpdateUIForFindResult(const find_in_page::FindNotificationDetails& result,
                             const std::u16string& find_text) override;
  void AudibleAlert() override;
  bool IsFindBarVisible() const override;
  void RestoreSavedFocus() override;
  bool HasGlobalFindPasteboard() const override;
  void UpdateFindBarForChangedWebContents() override;
  bool CanPopulateFromSelectedText() override;
  const FindBarTesting* GetFindBarTesting() const override;
  bool HasFocus() const override;
  void CloseOverlappingBubbles() override;
  views::Widget* GetHostWidget() override;

 private:
  raw_ptr<FindBarController> controller_ = nullptr;
  std::u16string text_;
  gfx::Range selected_;
  bool match_case_ = false;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_FIND_BAR_H_
