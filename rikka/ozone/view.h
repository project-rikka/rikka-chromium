#ifndef RIKKA_OZONE_VIEW_H_
#define RIKKA_OZONE_VIEW_H_

#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "rikka/ozone/input.h"
#include "rikka/ozone/view_drag.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/platform_window/platform_window.h"

namespace ui {
class Event;
struct PlatformWindowInitProperties;
}  // namespace ui

namespace rikka {

class ViewRegistry;

// A window of Chromium that the host shows. The host decides where a view is and whether it is seen; what
// Chromium asks for is passed on as a request.
class View : public ui::PlatformWindow {
 public:
  View(ViewRegistry& views,
       ui::PlatformWindowDelegate* delegate,
       const ui::PlatformWindowInitProperties& properties);
  View(const View&) = delete;
  View& operator=(const View&) = delete;
  ~View() override;

  // The pointer's last position on the screen, in DIP.
  static gfx::Point last_pointer_position();

  uint32_t id() const { return static_cast<uint32_t>(widget_); }
  float scale() const { return scale_; }
  ViewDrag& drag() { return drag_; }

  // Turns a rectangle on the screen in DIP into one in the view in pixels.
  gfx::Rect ScreenToView(const gfx::Rect& rect) const;

  void Configure(const engine::ConfigureView& configuration);
  void SetFocused(bool focused);
  void RequestClose();
  void HandlePointer(const engine::PointerEvent& event);
  // Lets go of the buttons whose release the host cannot see.
  void ReleaseButtons();
  void HandleWheel(const engine::WheelEvent& event);
  void HandleTouchpadScroll(const engine::TouchpadScrollEvent& event);
  void HandleTouchpadPinch(const engine::TouchpadPinchEvent& event);
  void HandleKey(const engine::KeyEvent& event);

  // ui::PlatformWindow:
  void Show(bool inactive) override;
  void Hide() override;
  void Close() override;
  bool IsVisible() const override;
  void PrepareForShutdown() override;
  void SetBoundsInPixels(const gfx::Rect& bounds) override;
  gfx::Rect GetBoundsInPixels() const override;
  void SetBoundsInDIP(const gfx::Rect& bounds) override;
  gfx::Rect GetBoundsInDIP() const override;
  void SetTitle(const std::u16string& title) override;
  void SetCapture() override;
  void ReleaseCapture() override;
  bool HasCapture() const override;
  void SetFullscreen(bool fullscreen, int64_t target_display_id) override;
  void Maximize() override;
  void Minimize() override;
  void Restore() override;
  ui::PlatformWindowState GetPlatformWindowState() const override;
  void Activate() override;
  void Deactivate() override;
  void SetUseNativeFrame(bool use_native_frame) override;
  bool ShouldUseNativeFrame() const override;
  void SetCursor(scoped_refptr<ui::PlatformCursor> cursor) override;
  void MoveCursorTo(const gfx::Point& location) override;
  void ConfineCursorToBounds(const gfx::Rect& bounds) override;
  void SetRestoredBoundsInDIP(const gfx::Rect& bounds) override;
  gfx::Rect GetRestoredBoundsInDIP() const override;
  void SetWindowIcons(const gfx::ImageSkia& window_icon,
                      const gfx::ImageSkia& app_icon) override;
  void SizeConstraintsChanged() override;

 private:
  void Dispatch(std::unique_ptr<ui::Event> event);
  void RememberPointer(const engine::Point& position);
  void SetState(ui::PlatformWindowState state);

  // Fills in a request to the host and sends it.
  template <typename Fill>
  void Request(Fill fill);

  const raw_ref<ViewRegistry> views_;
  const raw_ptr<ui::PlatformWindowDelegate> delegate_;
  gfx::AcceleratedWidget widget_ = gfx::kNullAcceleratedWidget;
  gfx::Rect bounds_;
  float scale_ = 1.0f;
  bool shown_ = false;
  bool seen_ = false;
  bool focused_ = false;
  bool has_capture_ = false;
  ui::PlatformWindowState state_ = ui::PlatformWindowState::kNormal;
  PointerState pointer_;
  WheelState wheel_;
  // Fingers are moving on the touchpad.
  bool stroking_ = false;
  scoped_refptr<ui::PlatformCursor> cursor_;
  ViewDrag drag_;

  // Chromium may destroy the view while it handles any call to the delegate.
  base::WeakPtrFactory<View> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_OZONE_VIEW_H_
