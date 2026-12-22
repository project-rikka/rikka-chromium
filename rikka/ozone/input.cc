#include "rikka/ozone/input.h"

#include "rikka/ozone/key_serial.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/gesture_event_details.h"
#include "ui/events/keycodes/dom/dom_code.h"
#include "ui/events/keycodes/dom/dom_key.h"
#include "ui/events/keycodes/dom/keycode_converter.h"
#include "ui/events/keycodes/keyboard_code_conversion.h"
#include "ui/events/pointer_details.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/vector2d.h"

namespace rikka {

namespace {

constexpr int kTouchpadFingers = 2;

gfx::PointF ToPoint(const engine::Point& point) {
  return gfx::PointF(point.x(), point.y());
}

int ToButtonFlag(engine::PointerEvent::Button button) {
  switch (button) {
    case engine::PointerEvent::BUTTON_PRIMARY:
      return ui::EF_LEFT_MOUSE_BUTTON;
    case engine::PointerEvent::BUTTON_MIDDLE:
      return ui::EF_MIDDLE_MOUSE_BUTTON;
    case engine::PointerEvent::BUTTON_SECONDARY:
      return ui::EF_RIGHT_MOUSE_BUTTON;
    case engine::PointerEvent::BUTTON_BACK:
      return ui::EF_BACK_MOUSE_BUTTON;
    case engine::PointerEvent::BUTTON_FORWARD:
      return ui::EF_FORWARD_MOUSE_BUTTON;
    default:
      return 0;
  }
}

ui::PointerDetails ToDetails(const engine::PointerEvent& event) {
  if (!event.has_pen()) {
    return ui::PointerDetails(ui::EventPointerType::kMouse, ui::kPointerIdMouse);
  }
  const engine::PointerEvent::Pen& pen = event.pen();
  return ui::PointerDetails(
      pen.eraser() ? ui::EventPointerType::kEraser : ui::EventPointerType::kPen,
      ui::kPointerIdMouse, 0, 0, pen.pressure(), pen.twist(), pen.tilt_x(), pen.tilt_y());
}

// Shortcuts follow the letters of the layout; everything else keeps its place on the keyboard.
ui::KeyboardCode ToKeyboardCode(ui::DomKey key, ui::DomCode code) {
  if (key.IsCharacter()) {
    const uint32_t character = key.ToCharacter();
    if (character >= 'a' && character <= 'z') {
      return static_cast<ui::KeyboardCode>(ui::VKEY_A + (character - 'a'));
    }
    if (character >= 'A' && character <= 'Z') {
      return static_cast<ui::KeyboardCode>(ui::VKEY_A + (character - 'A'));
    }
  }
  return ui::DomCodeToUsLayoutNonLocatedKeyboardCode(code);
}

}  // namespace

int ToEventFlags(const engine::Modifiers& modifiers) {
  return (modifiers.shift() ? ui::EF_SHIFT_DOWN : 0) |
         (modifiers.control() ? ui::EF_CONTROL_DOWN : 0) |
         (modifiers.alt() ? ui::EF_ALT_DOWN : 0) |
         (modifiers.logo() ? ui::EF_COMMAND_DOWN : 0) |
         (modifiers.alt_graph() ? ui::EF_ALTGR_DOWN : 0) |
         (modifiers.caps_lock() ? ui::EF_CAPS_LOCK_ON : 0) |
         (modifiers.num_lock() ? ui::EF_NUM_LOCK_ON : 0);
}

base::TimeTicks ToTimeTicks(uint64_t nanoseconds) {
  return base::TimeTicks() + base::Nanoseconds(static_cast<int64_t>(nanoseconds));
}

std::unique_ptr<ui::Event> PointerState::Translate(const engine::PointerEvent& event) {
  const int changed = ToButtonFlag(event.button());
  ui::EventType type;
  int flags = 0;
  switch (event.kind()) {
    case engine::PointerEvent::KIND_MOVE:
    case engine::PointerEvent::KIND_RELATIVE:
      type = buttons_ ? ui::EventType::kMouseDragged : ui::EventType::kMouseMoved;
      break;
    case engine::PointerEvent::KIND_LEAVE:
      type = ui::EventType::kMouseExited;
      break;
    case engine::PointerEvent::KIND_PRESS:
      type = ui::EventType::kMousePressed;
      buttons_ |= changed;
      break;
    case engine::PointerEvent::KIND_RELEASE:
      type = ui::EventType::kMouseReleased;
      // Chromium counts the released button among those held.
      flags = changed;
      buttons_ &= ~changed;
      break;
    default:
      return nullptr;
  }
  flags |= buttons_ | ToEventFlags(event.modifiers());
  const gfx::PointF position = ToPoint(event.position());
  position_ = position;
  auto translated = std::make_unique<ui::MouseEvent>(
      type, position, position, ToTimeTicks(event.time()), flags, changed, ToDetails(event));
  if (event.kind() == engine::PointerEvent::KIND_RELATIVE) {
    ui::MouseEvent::DispatcherApi(translated.get())
        .set_movement(gfx::Vector2dF(event.delta().x(), event.delta().y()));
  }
  return translated;
}

std::vector<std::unique_ptr<ui::Event>> PointerState::ReleaseAll() {
  std::vector<std::unique_ptr<ui::Event>> released;
  for (int button : {ui::EF_LEFT_MOUSE_BUTTON, ui::EF_MIDDLE_MOUSE_BUTTON,
                     ui::EF_RIGHT_MOUSE_BUTTON}) {
    if (buttons_ & button) {
      released.push_back(std::make_unique<ui::MouseEvent>(ui::EventType::kMouseReleased, position_,
                                                          position_, base::TimeTicks::Now(),
                                                          buttons_, button));
      buttons_ &= ~button;
    }
  }
  return released;
}

std::unique_ptr<ui::Event> Translate(const engine::TouchEvent& event) {
  ui::EventType type;
  switch (event.kind()) {
    case engine::TouchEvent::KIND_PRESS:
      type = ui::EventType::kTouchPressed;
      break;
    case engine::TouchEvent::KIND_MOVE:
      type = ui::EventType::kTouchMoved;
      break;
    case engine::TouchEvent::KIND_RELEASE:
      type = ui::EventType::kTouchReleased;
      break;
    case engine::TouchEvent::KIND_CANCEL:
      type = ui::EventType::kTouchCancelled;
      break;
    default:
      return nullptr;
  }
  const gfx::PointF position = ToPoint(event.position());
  return std::make_unique<ui::TouchEvent>(
      type, position, position, ToTimeTicks(event.time()),
      ui::PointerDetails(ui::EventPointerType::kTouch,
                         static_cast<ui::PointerId>(event.finger()), event.radius().x(),
                         event.radius().y(), event.pressure()),
      ToEventFlags(event.modifiers()));
}

std::unique_ptr<ui::Event> Translate(const engine::WheelEvent& event) {
  // Chromium's offsets grow to the left and up.
  const gfx::Vector2d offset(-event.notches_x(), -event.notches_y());
  const gfx::PointF position = ToPoint(event.position());
  return std::make_unique<ui::MouseWheelEvent>(offset, position, position,
                                               ToTimeTicks(event.time()),
                                               ToEventFlags(event.modifiers()), 0, offset);
}

std::unique_ptr<ui::Event> Translate(const engine::TouchpadScrollEvent& event) {
  ui::EventType type;
  switch (event.phase()) {
    case engine::TouchpadScrollEvent::PHASE_HOLD:
      type = ui::EventType::kScrollFlingCancel;
      break;
    case engine::TouchpadScrollEvent::PHASE_MOVE:
      type = ui::EventType::kScroll;
      break;
    case engine::TouchpadScrollEvent::PHASE_FLING:
      type = ui::EventType::kScrollFlingStart;
      break;
    default:
      return nullptr;
  }
  const gfx::PointF position = ToPoint(event.position());
  const float dx = -event.delta().x();
  const float dy = -event.delta().y();
  return std::make_unique<ui::ScrollEvent>(type, position, position, ToTimeTicks(event.time()),
                                           ToEventFlags(event.modifiers()), dx, dy, dx, dy,
                                           kTouchpadFingers);
}

std::unique_ptr<ui::Event> Translate(const engine::TouchpadPinchEvent& event) {
  ui::EventType type;
  switch (event.phase()) {
    case engine::TouchpadPinchEvent::PHASE_BEGIN:
      type = ui::EventType::kGesturePinchBegin;
      break;
    case engine::TouchpadPinchEvent::PHASE_UPDATE:
      type = ui::EventType::kGesturePinchUpdate;
      break;
    case engine::TouchpadPinchEvent::PHASE_END:
      type = ui::EventType::kGesturePinchEnd;
      break;
    default:
      return nullptr;
  }
  ui::GestureEventDetails details(type);
  details.set_device_type(ui::GestureDeviceType::DEVICE_TOUCHPAD);
  if (type == ui::EventType::kGesturePinchUpdate) {
    details.set_scale(event.scale());
  }
  return std::make_unique<ui::GestureEvent>(event.position().x(), event.position().y(),
                                            ToEventFlags(event.modifiers()),
                                            ToTimeTicks(event.time()), details);
}

std::unique_ptr<ui::Event> Translate(const engine::KeyEvent& event) {
  const ui::DomCode code =
      ui::KeycodeConverter::EvdevCodeToDomCode(static_cast<int>(event.code()));
  const ui::DomKey key = ui::KeycodeConverter::KeyStringToDomKey(event.key());
  const int flags = ToEventFlags(event.modifiers()) | (event.repeat() ? ui::EF_IS_REPEAT : 0);
  auto translated = std::make_unique<ui::KeyEvent>(
      event.pressed() ? ui::EventType::kKeyPressed : ui::EventType::kKeyReleased,
      ToKeyboardCode(key, code), code, flags, key, ToTimeTicks(event.time()));
  AttachKeySerial(*translated, event.serial());
  return translated;
}

}  // namespace rikka
