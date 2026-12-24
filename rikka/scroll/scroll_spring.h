#ifndef RIKKA_SCROLL_SCROLL_SPRING_H_
#define RIKKA_SCROLL_SCROLL_SPRING_H_

#include <optional>

#include "base/time/time.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/vector2d_f.h"

namespace rikka {

// Carries a scroll offset to its target by the critically damped spring of the host's toolkit. Its times count from the
// start of the animation it belongs to.
class ScrollSpring {
 public:
  enum class Drive {
    // Each new target gives the push that reaches it without easing in, so steps of a wheel answer at once and add up.
    kLaunched,
    // The spring alone gathers speed towards a new target.
    kEased,
  };

  // None if Chromium scrolls its own way.
  static std::optional<ScrollSpring> Create(Drive drive);

  // Sets off from rest, as if it had done so `delayed_by` ago.
  void Start(const gfx::PointF& offset, const gfx::PointF& target, base::TimeDelta delayed_by);

  // Turns to another target at `time` and keeps the speed it has.
  void Retarget(base::TimeDelta time, const gfx::PointF& target);

  // Moves the way it goes, not how it goes it.
  void Shift(const gfx::Vector2dF& by);

  gfx::PointF OffsetAt(base::TimeDelta time) const;

  // When it reaches its target for good.
  base::TimeDelta RestsAt() const;

 private:
  struct Axis {
    double gap = 0;
    double velocity = 0;

    Axis After(double rate, base::TimeDelta elapsed) const;
    base::TimeDelta TimeToRest(double rate) const;
  };

  ScrollSpring(double rate, Drive drive);

  // What a target that lies `gap` away adds to the motion of an axis after `elapsed`.
  Axis Pull(double gap, Drive drive, base::TimeDelta elapsed) const;

  double rate_;
  Drive drive_;
  gfx::PointF target_;
  // The motion at `since_`, relative to the target.
  Axis x_;
  Axis y_;
  base::TimeDelta since_;
};

}  // namespace rikka

#endif  // RIKKA_SCROLL_SCROLL_SPRING_H_
