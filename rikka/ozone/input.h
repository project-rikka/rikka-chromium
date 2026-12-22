#ifndef RIKKA_OZONE_INPUT_H_
#define RIKKA_OZONE_INPUT_H_

#include <memory>

#include "base/time/time.h"
#include "rikka/protocol/view.pb.h"

namespace ui {
class Event;
}  // namespace ui

namespace rikka {

base::TimeTicks ToTimeTicks(uint64_t nanoseconds);

// Turns the host's pointer events, which name what changed, into Chromium's, which carry every held button.
class PointerState {
 public:
  std::unique_ptr<ui::Event> Translate(const engine::PointerEvent& event);

 private:
  int buttons_ = 0;
};

std::unique_ptr<ui::Event> Translate(const engine::TouchEvent& event);
std::unique_ptr<ui::Event> Translate(const engine::WheelEvent& event);
std::unique_ptr<ui::Event> Translate(const engine::TouchpadScrollEvent& event);
std::unique_ptr<ui::Event> Translate(const engine::TouchpadPinchEvent& event);
std::unique_ptr<ui::Event> Translate(const engine::KeyEvent& event);

}  // namespace rikka

#endif  // RIKKA_OZONE_INPUT_H_
