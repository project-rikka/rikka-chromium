#ifndef RIKKA_SCROLL_COAST_CURVE_H_
#define RIKKA_SCROLL_COAST_CURVE_H_

#include <memory>
#include <optional>

#include "base/time/time.h"
#include "ui/events/events_base_export.h"
#include "ui/events/gesture_curve.h"
#include "ui/gfx/geometry/vector2d_f.h"

namespace rikka {

// Lets a page run out after the fingers left the touchpad as the host's toolkit does: its speed falls by the same share
// in every moment. Its times count from base::TimeTicks().
class CoastCurve : public ui::GestureCurve {
 public:
  // Null if Chromium scrolls its own way.
  static std::unique_ptr<CoastCurve> Create(const gfx::Vector2dF& velocity);

  // The share of its speed that a coasting page still has after `elapsed`; none if Chromium scrolls its own way.
  static std::optional<double> SpeedLeft(base::TimeDelta elapsed);

  bool ComputeScrollOffset(base::TimeTicks time,
                           gfx::Vector2dF* offset,
                           gfx::Vector2dF* velocity) override;

 private:
  CoastCurve(double rate, const gfx::Vector2dF& velocity);

  double rate_;
  gfx::Vector2dF velocity_;
};

}  // namespace rikka

#endif  // RIKKA_SCROLL_COAST_CURVE_H_
