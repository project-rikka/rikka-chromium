#ifndef RIKKA_OZONE_KEY_SERIAL_H_
#define RIKKA_OZONE_KEY_SERIAL_H_

#include <cstdint>
#include <optional>

namespace ui {
class Event;
class KeyEvent;
}  // namespace ui

namespace rikka {

void AttachKeySerial(ui::KeyEvent& event, uint32_t serial);
std::optional<uint32_t> KeySerialOf(const ui::Event& event);

}  // namespace rikka

#endif  // RIKKA_OZONE_KEY_SERIAL_H_
