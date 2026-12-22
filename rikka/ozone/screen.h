#ifndef RIKKA_OZONE_SCREEN_H_
#define RIKKA_OZONE_SCREEN_H_

#include <optional>
#include <vector>

#include "base/memory/raw_ref.h"
#include "rikka/protocol/view.pb.h"
#include "ui/display/display.h"
#include "ui/display/display_list.h"
#include "ui/ozone/public/platform_screen.h"

namespace rikka {

class ViewRegistry;

// The host's screens. The first is the primary one.
class Screen : public ui::PlatformScreen {
 public:
  using Screens = google::protobuf::RepeatedPtrField<engine::Screen>;

  Screen(ViewRegistry& views, const Screens& screens);
  Screen(const Screen&) = delete;
  Screen& operator=(const Screen&) = delete;
  ~Screen() override;

  void Update(const Screens& screens);

  // ui::PlatformScreen:
  const std::vector<display::Display>& GetAllDisplays() const override;
  display::Display GetPrimaryDisplay() const override;
  display::Display GetDisplayForAcceleratedWidget(
      gfx::AcceleratedWidget widget) const override;
  gfx::Point GetCursorScreenPoint() const override;
  gfx::AcceleratedWidget GetAcceleratedWidgetAtScreenPoint(
      const gfx::Point& point_in_dip) const override;
  display::Display GetDisplayNearestPoint(const gfx::Point& point_in_dip) const override;
  display::Display GetDisplayMatching(const gfx::Rect& match_rect) const override;
  void AddObserver(display::DisplayObserver* observer) override;
  void RemoveObserver(display::DisplayObserver* observer) override;
  std::optional<float> GetPreferredScaleFactorForAcceleratedWidget(
      gfx::AcceleratedWidget widget) const override;

 private:
  const raw_ref<ViewRegistry> views_;
  display::DisplayList displays_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_SCREEN_H_
