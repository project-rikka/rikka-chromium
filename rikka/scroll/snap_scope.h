#ifndef RIKKA_SCROLL_SNAP_SCOPE_H_
#define RIKKA_SCROLL_SNAP_SCOPE_H_

#include "base/auto_reset.h"

namespace rikka {

// While it lives, scroll animations begun on this thread bring a page to its snap position. Chromium begins those the
// way it begins steps of the wheel, which set off at full speed, where a page that moves by itself eases in.
class SnapScope {
 public:
  SnapScope();
  ~SnapScope();

  SnapScope(const SnapScope&) = delete;
  SnapScope& operator=(const SnapScope&) = delete;

  static bool IsActive();

 private:
  base::AutoReset<bool> active_;
};

}  // namespace rikka

#endif  // RIKKA_SCROLL_SNAP_SCOPE_H_
