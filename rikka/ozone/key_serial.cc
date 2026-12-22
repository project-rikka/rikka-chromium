#include "rikka/ozone/key_serial.h"

#include <array>
#include <vector>

#include "base/containers/span.h"
#include "base/numerics/byte_conversions.h"
#include "ui/events/event.h"

namespace rikka {

namespace {

constexpr char kProperty[] = "rikka.serial";

}  // namespace

void AttachKeySerial(ui::KeyEvent& event, uint32_t serial) {
  const std::array<uint8_t, 4> bytes = base::U32ToNativeEndian(serial);
  ui::Event::Properties properties;
  properties.emplace(kProperty, std::vector<uint8_t>(bytes.begin(), bytes.end()));
  event.SetProperties(properties);
}

std::optional<uint32_t> KeySerialOf(const ui::Event& event) {
  if (!event.properties()) {
    return std::nullopt;
  }
  auto found = event.properties()->find(kProperty);
  if (found == event.properties()->end() || found->second.size() != 4) {
    return std::nullopt;
  }
  return base::U32FromNativeEndian(base::span(found->second).first<4>());
}

}  // namespace rikka
