#include "rikka/ozone/screen.h"

#include "base/check.h"
#include "rikka/ozone/view.h"
#include "rikka/ozone/view_registry.h"
#include "ui/display/display_finder.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

namespace rikka {

namespace {

gfx::Rect FromMessage(const engine::Rect& rect) {
  return gfx::Rect(rect.x(), rect.y(), static_cast<int>(rect.width()),
                   static_cast<int>(rect.height()));
}

display::Display ToDisplay(int64_t id, const engine::Screen& screen) {
  display::Display display(id);
  const float scale = screen.scale() > 0 ? screen.scale() : 1.0f;
  display.SetScaleAndBounds(scale, FromMessage(screen.bounds()));
  if (screen.has_work_area()) {
    display.set_work_area(gfx::ScaleToEnclosedRect(FromMessage(screen.work_area()), 1.0f / scale));
  }
  display.set_display_frequency(screen.refresh_rate());
  return display;
}

}  // namespace

Screen::Screen(ViewRegistry& views, const Screens& screens) : views_(views) {
  CHECK(!screens.empty()) << "the host names no screen";
  Update(screens);
  views_->SetScreen(this);
}

Screen::~Screen() {
  views_->SetScreen(nullptr);
}

void Screen::Update(const Screens& screens) {
  if (screens.empty()) {
    return;
  }
  // Ids are positions in the host's list, counted from one.
  int64_t id = 0;
  for (const engine::Screen& screen : screens) {
    ++id;
    displays_.AddOrUpdateDisplay(ToDisplay(id, screen),
                                 id == 1 ? display::DisplayList::Type::PRIMARY
                                         : display::DisplayList::Type::NOT_PRIMARY);
  }
  while (static_cast<int64_t>(displays_.displays().size()) > id) {
    displays_.RemoveDisplay(static_cast<int64_t>(displays_.displays().size()));
  }
}

const std::vector<display::Display>& Screen::GetAllDisplays() const {
  return displays_.displays();
}

display::Display Screen::GetPrimaryDisplay() const {
  return *displays_.GetPrimaryDisplayIterator();
}

display::Display Screen::GetDisplayForAcceleratedWidget(gfx::AcceleratedWidget widget) const {
  const View* view = views_->Find(widget);
  return view ? GetDisplayMatching(view->GetBoundsInDIP()) : GetPrimaryDisplay();
}

gfx::Point Screen::GetCursorScreenPoint() const {
  return View::last_pointer_position();
}

gfx::AcceleratedWidget Screen::GetAcceleratedWidgetAtScreenPoint(
    const gfx::Point& point_in_dip) const {
  return gfx::kNullAcceleratedWidget;
}

display::Display Screen::GetDisplayNearestPoint(const gfx::Point& point_in_dip) const {
  return *display::FindDisplayNearestPoint(displays_.displays(), point_in_dip);
}

display::Display Screen::GetDisplayMatching(const gfx::Rect& match_rect) const {
  const display::Display* match =
      display::FindDisplayWithBiggestIntersection(displays_.displays(), match_rect);
  return match ? *match : GetPrimaryDisplay();
}

void Screen::AddObserver(display::DisplayObserver* observer) {
  displays_.AddObserver(observer);
}

void Screen::RemoveObserver(display::DisplayObserver* observer) {
  displays_.RemoveObserver(observer);
}

std::optional<float> Screen::GetPreferredScaleFactorForAcceleratedWidget(
    gfx::AcceleratedWidget widget) const {
  const View* view = views_->Find(widget);
  return view ? std::optional(view->scale()) : std::nullopt;
}

}  // namespace rikka
