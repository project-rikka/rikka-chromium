#ifndef RIKKA_OZONE_INPUT_H_
#define RIKKA_OZONE_INPUT_H_

#include <cstdint>
#include <memory>
#include <vector>

#include "base/time/time.h"
#include "rikka/protocol/view.pb.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/vector2d_f.h"

namespace ui {
class Event;
}  // namespace ui

namespace rikka {

int ToEventFlags(const engine::Modifiers& modifiers);
base::TimeTicks ToTimeTicks(uint64_t nanoseconds);

// Turns the host's pointer events, which name what changed, into Chromium's, which carry every held button.
class PointerState {
 public:
  std::unique_ptr<ui::Event> Translate(const engine::PointerEvent& event);

  // Lets go of every held button where the pointer was last.
  std::vector<std::unique_ptr<ui::Event>> ReleaseAll();

 private:
  int buttons_ = 0;
  gfx::PointF position_;
};

// Chromium's wheel scrolls by whole pixels, so what a step leaves over goes along with the next one.
class WheelState {
 public:
  std::unique_ptr<ui::Event> Translate(const engine::WheelEvent& event, float scale);

 private:
  gfx::Vector2dF owed_;
};

std::unique_ptr<ui::Event> Translate(const engine::TouchpadScrollEvent& event, float scale);
std::unique_ptr<ui::Event> Translate(const engine::TouchpadPinchEvent& event);
std::unique_ptr<ui::Event> Translate(const engine::KeyEvent& event);

}  // namespace rikka

#endif  // RIKKA_OZONE_INPUT_H_
