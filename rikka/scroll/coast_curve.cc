#include "rikka/scroll/coast_curve.h"

#include <algorithm>
#include <cmath>

#include "base/memory/ptr_util.h"
#include "rikka/scroll/toolkit_scroll.h"

namespace rikka {

std::unique_ptr<CoastCurve> CoastCurve::Create(const gfx::Vector2dF& velocity) {
  const std::optional<double> rate = CoastRate();
  return rate ? base::WrapUnique(new CoastCurve(*rate, velocity)) : nullptr;
}

std::optional<double> CoastCurve::SpeedLeft(base::TimeDelta elapsed) {
  const std::optional<double> rate = CoastRate();
  return rate ? std::optional(std::exp(-*rate * elapsed.InSecondsF())) : std::nullopt;
}

CoastCurve::CoastCurve(double rate, const gfx::Vector2dF& velocity)
    : rate_(rate), velocity_(velocity) {}

bool CoastCurve::ComputeScrollOffset(base::TimeTicks time,
                                     gfx::Vector2dF* offset,
                                     gfx::Vector2dF* velocity) {
  const double seconds = std::max(0.0, (time - base::TimeTicks()).InSecondsF());
  const double left = std::exp(-rate_ * seconds);
  *offset = gfx::ScaleVector2d(velocity_, static_cast<float>((1 - left) / rate_));
  *velocity = gfx::ScaleVector2d(velocity_, static_cast<float>(left));
  return std::max(std::abs(velocity->x()), std::abs(velocity->y())) / rate_ > kRestDistance;
}

}  // namespace rikka
