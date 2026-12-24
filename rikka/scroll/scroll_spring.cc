#include "rikka/scroll/scroll_spring.h"

#include <algorithm>
#include <cmath>

#include "rikka/scroll/snap_scope.h"
#include "rikka/scroll/toolkit_scroll.h"

namespace rikka {

namespace {

constexpr double kRestPrecisionSeconds = 1e-4;

}  // namespace

std::optional<ScrollSpring> ScrollSpring::Create(Drive drive) {
  const std::optional<double> rate = ScrollRate();
  return rate ? std::optional(ScrollSpring(*rate, drive)) : std::nullopt;
}

ScrollSpring::ScrollSpring(double rate, Drive drive) : rate_(rate), drive_(drive) {}

void ScrollSpring::Start(const gfx::PointF& offset,
                         const gfx::PointF& target,
                         base::TimeDelta delayed_by) {
  const Drive drive = SnapScope::IsActive() ? Drive::kEased : drive_;
  const gfx::Vector2dF gap = offset - target;
  x_ = Pull(gap.x(), drive, delayed_by);
  y_ = Pull(gap.y(), drive, delayed_by);
  target_ = target;
}

void ScrollSpring::Retarget(base::TimeDelta time, const gfx::PointF& target) {
  // The spring is linear, so a target that should have come before the last one just adds what it would have by now.
  const base::TimeDelta late = std::max(base::TimeDelta(), since_ - time);
  const base::TimeDelta now = std::max(time, since_);
  const gfx::Vector2dF gap = target_ - target;
  const auto turn = [&](const Axis& axis, double moved) {
    const Axis kept = axis.After(rate_, now - since_);
    const Axis added = Pull(moved, drive_, late);
    return Axis{kept.gap + added.gap, kept.velocity + added.velocity};
  };
  x_ = turn(x_, gap.x());
  y_ = turn(y_, gap.y());
  target_ = target;
  since_ = now;
}

void ScrollSpring::Shift(const gfx::Vector2dF& by) {
  target_ += by;
}

gfx::PointF ScrollSpring::OffsetAt(base::TimeDelta time) const {
  if (time >= RestsAt()) {
    return target_;
  }
  const base::TimeDelta elapsed = std::max(base::TimeDelta(), time - since_);
  return gfx::PointF(static_cast<float>(target_.x() + x_.After(rate_, elapsed).gap),
                     static_cast<float>(target_.y() + y_.After(rate_, elapsed).gap));
}

base::TimeDelta ScrollSpring::RestsAt() const {
  return since_ + std::max(x_.TimeToRest(rate_), y_.TimeToRest(rate_));
}

ScrollSpring::Axis ScrollSpring::Pull(double gap, Drive drive, base::TimeDelta elapsed) const {
  return Axis{gap, drive == Drive::kLaunched ? -rate_ * gap : 0}.After(rate_, elapsed);
}

ScrollSpring::Axis ScrollSpring::Axis::After(double rate, base::TimeDelta elapsed) const {
  const double seconds = elapsed.InSecondsF();
  const double pull = velocity + rate * gap;
  const double reach = gap + pull * seconds;
  const double decay = std::exp(-rate * seconds);
  return {reach * decay, (pull - rate * reach) * decay};
}

base::TimeDelta ScrollSpring::Axis::TimeToRest(double rate) const {
  // The gap stays within (distance + pull * t) * exp(-rate * t), which only falls once it is past its peak.
  const double distance = std::abs(gap);
  const double pull = std::abs(velocity + rate * gap);
  const auto rests = [&](double seconds) {
    return (distance + pull * seconds) * std::exp(-rate * seconds) <= kRestDistance;
  };
  double moving = pull > rate * distance ? 1 / rate - distance / pull : 0;
  if (rests(moving)) {
    return base::TimeDelta();
  }
  double resting = moving + 1 / rate;
  while (!rests(resting)) {
    moving = resting;
    resting += 1 / rate;
  }
  while (resting - moving > kRestPrecisionSeconds) {
    const double middle = (moving + resting) / 2;
    (rests(middle) ? resting : moving) = middle;
  }
  return base::Seconds(resting);
}

}  // namespace rikka
