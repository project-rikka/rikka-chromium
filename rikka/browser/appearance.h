#ifndef RIKKA_BROWSER_APPEARANCE_H_
#define RIKKA_BROWSER_APPEARANCE_H_

#include "base/no_destructor.h"
#include "ui/native_theme/native_theme.h"
#include "ui/native_theme/os_settings_provider.h"

namespace rikka {

// The look of the desktop as the host tells it, in place of what a toolkit would find out.
class Appearance : public ui::OsSettingsProvider {
 public:
  static Appearance& Get();

  void SetDark(bool dark);

  // ui::OsSettingsProvider:
  ui::NativeTheme::PreferredColorScheme PreferredColorScheme() const override;

 private:
  friend base::NoDestructor<Appearance>;

  Appearance();
  ~Appearance() override;

  bool dark_ = false;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_APPEARANCE_H_
