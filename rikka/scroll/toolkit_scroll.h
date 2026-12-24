#ifndef RIKKA_SCROLL_TOOLKIT_SCROLL_H_
#define RIKKA_SCROLL_TOOLKIT_SCROLL_H_

#include <optional>

#include "base/feature_list.h"
#include "base/metrics/field_trial_params.h"
#include "base/time/time.h"

namespace rikka {

// Pages scroll with the motion of the host's toolkit, whose springs are its parameters. Without it, Chromium scrolls as
// it always does.
BASE_DECLARE_FEATURE(kToolkitScroll);

// The critically damped springs, by their stiffness in 1/s²: the one that carries steps of the wheel, keys and jumps of
// the page, and the one that a touchpad's stroke coasts out on.
BASE_DECLARE_FEATURE_PARAM(double, kScrollStiffness);
BASE_DECLARE_FEATURE_PARAM(double, kCoastStiffness);

// How near to its end, in pixels, a motion counts as over.
inline constexpr double kRestDistance = 0.25;

// The rates in 1/s by which the springs close in on their target; none if Chromium scrolls its own way.
std::optional<double> ScrollRate();
std::optional<double> CoastRate();

// How much of an input's delay its motion makes up for: all of a usual one, but a long one would show as a jump.
base::TimeDelta CaughtUpDelay(base::TimeDelta delay);

}  // namespace rikka

#endif  // RIKKA_SCROLL_TOOLKIT_SCROLL_H_
