#include "rikka/browser/appearance.h"

namespace rikka {

// static
Appearance& Appearance::Get() {
  static base::NoDestructor<Appearance> appearance;
  return *appearance;
}

Appearance::Appearance() = default;
Appearance::~Appearance() = default;

void Appearance::SetDark(bool dark) {
  if (dark != dark_) {
    dark_ = dark;
    NotifyOnSettingsChanged();
  }
}

ui::NativeTheme::PreferredColorScheme Appearance::PreferredColorScheme() const {
  return dark_ ? ui::NativeTheme::PreferredColorScheme::kDark
               : ui::NativeTheme::PreferredColorScheme::kLight;
}

}  // namespace rikka
