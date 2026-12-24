#include "rikka/scroll/toolkit_scroll.h"

#include <algorithm>
#include <cmath>

namespace rikka {

namespace {

constexpr base::TimeDelta kLongestCaughtUpDelay = base::Hertz(60);

std::optional<double> RateOf(const base::FeatureParam<double>& stiffness) {
  if (!base::FeatureList::IsEnabled(kToolkitScroll)) {
    return std::nullopt;
  }
  const double given = stiffness.Get();
  return given > 0 ? std::optional(std::sqrt(given)) : std::nullopt;
}

}  // namespace

BASE_FEATURE(kToolkitScroll, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE_PARAM(double, kScrollStiffness, &kToolkitScroll, "scroll_stiffness", 440.0);
BASE_FEATURE_PARAM(double, kCoastStiffness, &kToolkitScroll, "coast_stiffness", 9.5);

std::optional<double> ScrollRate() {
  return RateOf(kScrollStiffness);
}

std::optional<double> CoastRate() {
  return RateOf(kCoastStiffness);
}

base::TimeDelta CaughtUpDelay(base::TimeDelta delay) {
  return ScrollRate() ? std::clamp(delay, base::TimeDelta(), kLongestCaughtUpDelay) : delay;
}

}  // namespace rikka
