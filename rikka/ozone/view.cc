#include "rikka/ozone/view.h"

#include <sys/mman.h>

#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/logging.h"
#include "rikka/channel/host_connection.h"
#include "rikka/ozone/view_registry.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/base/cursor/cursor_factory.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/ozone/common/bitmap_cursor.h"
#include "ui/platform_window/platform_window_delegate.h"
#include "ui/platform_window/platform_window_init_properties.h"

namespace rikka {

namespace {

constexpr int kBytesPerPixel = 4;

gfx::Point& LastPointerPosition() {
  static gfx::Point position;
  return position;
}

engine::ViewOpened::Kind ToMessage(ui::PlatformWindowType type) {
  switch (type) {
    case ui::PlatformWindowType::kWindow:
      return engine::ViewOpened::KIND_WINDOW;
    case ui::PlatformWindowType::kPopup:
      return engine::ViewOpened::KIND_POPUP;
    case ui::PlatformWindowType::kMenu:
      return engine::ViewOpened::KIND_MENU;
    case ui::PlatformWindowType::kTooltip:
      return engine::ViewOpened::KIND_TOOLTIP;
    case ui::PlatformWindowType::kDrag:
      return engine::ViewOpened::KIND_DRAG;
    case ui::PlatformWindowType::kBubble:
      return engine::ViewOpened::KIND_BUBBLE;
  }
}

void ToMessage(const gfx::Rect& rect, engine::Rect& message) {
  message.set_x(rect.x());
  message.set_y(rect.y());
  message.set_width(static_cast<uint32_t>(rect.width()));
  message.set_height(static_cast<uint32_t>(rect.height()));
}

base::ScopedFD CopyPixels(const SkBitmap& bitmap) {
  const SkImageInfo info = SkImageInfo::Make(bitmap.width(), bitmap.height(),
                                             kBGRA_8888_SkColorType, kPremul_SkAlphaType);
  const size_t stride = static_cast<size_t>(bitmap.width()) * kBytesPerPixel;
  std::vector<uint8_t> pixels(stride * static_cast<size_t>(bitmap.height()));
  if (!bitmap.readPixels(info, pixels.data(), stride, 0, 0)) {
    return base::ScopedFD();
  }
  base::ScopedFD memory(memfd_create("rikka-cursor", MFD_CLOEXEC));
  if (!memory.is_valid() || !base::WriteFileDescriptor(memory.get(), pixels)) {
    return base::ScopedFD();
  }
  return memory;
}

}  // namespace

View::View(ViewRegistry& views,
           ui::PlatformWindowDelegate* delegate,
           const ui::PlatformWindowInitProperties& properties)
    : views_(views), delegate_(delegate), bounds_(properties.bounds) {
  widget_ = views_->Add(this);
  // A popup is as dense as the view it belongs to until the host says otherwise.
  if (const View* parent = views_->Find(properties.parent_widget)) {
    scale_ = parent->scale();
  }

  engine::FromEngine message;
  engine::ViewOpened* opened = message.mutable_view_opened();
  opened->set_view(id());
  opened->set_kind(ToMessage(properties.type));
  opened->set_parent(static_cast<uint32_t>(properties.parent_widget));
  ToMessage(bounds_, *opened->mutable_bounds());
  opened->set_activatable(properties.activatable);
  opened->set_translucent(properties.opacity == ui::PlatformWindowOpacity::kTranslucentWindow);
  HostConnection::Get().Send(message);

  delegate_->OnAcceleratedWidgetAvailable(widget_);
}

View::~View() {
  views_->Remove(widget_);
  engine::FromEngine message;
  message.mutable_view_closed()->set_view(id());
  HostConnection::Get().Send(message);
}

gfx::Point View::last_pointer_position() {
  return LastPointerPosition();
}

gfx::Rect View::ScreenToView(const gfx::Rect& rect) const {
  gfx::RectF scaled = gfx::ScaleRect(gfx::RectF(rect), scale_);
  scaled.Offset(-bounds_.x(), -bounds_.y());
  return gfx::ToEnclosingRect(scaled);
}

void View::Configure(const engine::ConfigureView& configuration) {
  auto alive = weak_factory_.GetWeakPtr();

  const gfx::Rect bounds(configuration.bounds().x(), configuration.bounds().y(),
                         static_cast<int>(configuration.bounds().width()),
                         static_cast<int>(configuration.bounds().height()));
  const float scale = configuration.scale() > 0 ? configuration.scale() : scale_;
  if (bounds != bounds_ || scale != scale_) {
    const bool moved = bounds.origin() != bounds_.origin();
    bounds_ = bounds;
    scale_ = scale;
    delegate_->OnBoundsChanged({moved});
    if (!alive) {
      return;
    }
  }

  const ui::PlatformWindowState state = configuration.fullscreen()
                                            ? ui::PlatformWindowState::kFullScreen
                                            : ui::PlatformWindowState::kNormal;
  if (state != state_) {
    const ui::PlatformWindowState before = std::exchange(state_, state);
    delegate_->OnWindowStateChanged(before, state);
    if (!alive) {
      return;
    }
  }

  if (configuration.visible() != seen_) {
    seen_ = configuration.visible();
    delegate_->OnOcclusionStateChanged(seen_ ? ui::PlatformWindowOcclusionState::kVisible
                                             : ui::PlatformWindowOcclusionState::kOccluded);
  }
}

void View::SetFocused(bool focused) {
  if (focused != focused_) {
    focused_ = focused;
    delegate_->OnActivationChanged(focused);
  }
}

void View::RequestClose() {
  delegate_->OnCloseRequest();
}

void View::HandlePointer(const engine::PointerEvent& event) {
  if (event.has_position()) {
    RememberPointer(event.position());
  }
  Dispatch(pointer_.Translate(event));
}

void View::HandleTouch(const engine::TouchEvent& event) {
  Dispatch(Translate(event));
}

void View::HandleWheel(const engine::WheelEvent& event) {
  RememberPointer(event.position());
  Dispatch(Translate(event));
}

void View::HandleTouchpadScroll(const engine::TouchpadScrollEvent& event) {
  RememberPointer(event.position());
  Dispatch(Translate(event));
}

void View::HandleTouchpadPinch(const engine::TouchpadPinchEvent& event) {
  RememberPointer(event.position());
  Dispatch(Translate(event));
}

void View::HandleKey(const engine::KeyEvent& event) {
  Dispatch(Translate(event));
}

void View::Dispatch(std::unique_ptr<ui::Event> event) {
  if (event) {
    delegate_->DispatchEvent(event.get());
  }
}

void View::RememberPointer(const engine::Point& position) {
  LastPointerPosition() =
      gfx::Point(static_cast<int>((static_cast<float>(bounds_.x()) + position.x()) / scale_),
                 static_cast<int>((static_cast<float>(bounds_.y()) + position.y()) / scale_));
}

template <typename Fill>
void View::Request(Fill fill) {
  engine::FromEngine message;
  engine::ViewRequested* request = message.mutable_view_requested();
  request->set_view(id());
  fill(*request);
  HostConnection::Get().Send(message);
}

void View::Show(bool inactive) {
  shown_ = true;
  if (!seen_) {
    // Nothing is drawn until the host shows the view.
    delegate_->OnOcclusionStateChanged(ui::PlatformWindowOcclusionState::kOccluded);
  }
  Request([inactive](engine::ViewRequested& request) {
    request.set_visible(true);
    if (!inactive) {
      request.set_focused(true);
    }
  });
}

void View::Hide() {
  shown_ = false;
  Request([](engine::ViewRequested& request) { request.set_visible(false); });
}

void View::Close() {
  delegate_->OnClosed();
}

bool View::IsVisible() const {
  return shown_;
}

void View::PrepareForShutdown() {}

void View::SetBoundsInPixels(const gfx::Rect& bounds) {
  const bool moved = bounds.origin() != bounds_.origin();
  bounds_ = bounds;
  Request([&bounds](engine::ViewRequested& request) {
    ToMessage(bounds, *request.mutable_bounds());
  });
  delegate_->OnBoundsChanged({moved});
}

gfx::Rect View::GetBoundsInPixels() const {
  return bounds_;
}

void View::SetBoundsInDIP(const gfx::Rect& bounds) {
  SetBoundsInPixels(delegate_->ConvertRectToPixels(bounds));
}

gfx::Rect View::GetBoundsInDIP() const {
  return delegate_->ConvertRectToDIP(bounds_);
}

void View::SetTitle(const std::u16string& title) {}

void View::SetCapture() {
  has_capture_ = true;
}

void View::ReleaseCapture() {
  if (has_capture_) {
    has_capture_ = false;
    delegate_->OnLostCapture();
  }
}

bool View::HasCapture() const {
  return has_capture_;
}

void View::SetFullscreen(bool fullscreen, int64_t target_display_id) {
  Request([fullscreen](engine::ViewRequested& request) { request.set_fullscreen(fullscreen); });
}

void View::Maximize() {}

void View::Minimize() {}

void View::Restore() {}

ui::PlatformWindowState View::GetPlatformWindowState() const {
  return state_;
}

void View::Activate() {
  Request([](engine::ViewRequested& request) { request.set_focused(true); });
}

void View::Deactivate() {
  Request([](engine::ViewRequested& request) { request.set_focused(false); });
}

void View::SetUseNativeFrame(bool use_native_frame) {}

bool View::ShouldUseNativeFrame() const {
  return false;
}

void View::SetCursor(scoped_refptr<ui::PlatformCursor> cursor) {
  if (cursor == cursor_) {
    return;
  }
  cursor_ = std::move(cursor);
  auto bitmap = ui::BitmapCursor::FromPlatformCursor(cursor_);
  if (!bitmap) {
    return;
  }

  engine::FromEngine message;
  engine::CursorChanged* changed = message.mutable_cursor_changed();
  changed->set_view(id());
  if (bitmap->type() != ui::mojom::CursorType::kCustom) {
    const std::vector<std::string> names = ui::CursorNamesFromType(bitmap->type());
    changed->set_name(bitmap->type() == ui::mojom::CursorType::kNone ? "none"
                      : names.empty()                               ? "default"
                                                                     : names.front());
    HostConnection::Get().Send(message);
    return;
  }

  base::ScopedFD pixels = CopyPixels(bitmap->bitmap());
  if (!pixels.is_valid()) {
    PLOG(ERROR) << "failed to copy a cursor";
    return;
  }
  engine::CursorChanged::Image* image = changed->mutable_image();
  image->mutable_bitmap()->set_fd(0);
  image->mutable_bitmap()->set_width(static_cast<uint32_t>(bitmap->bitmap().width()));
  image->mutable_bitmap()->set_height(static_cast<uint32_t>(bitmap->bitmap().height()));
  image->mutable_hotspot()->set_x(static_cast<float>(bitmap->hotspot().x()));
  image->mutable_hotspot()->set_y(static_cast<float>(bitmap->hotspot().y()));
  image->set_scale(bitmap->cursor_image_scale_factor());
  Packet packet(message);
  packet.Attach(std::move(pixels));
  HostConnection::Get().Send(std::move(packet));
}

void View::MoveCursorTo(const gfx::Point& location) {}

void View::ConfineCursorToBounds(const gfx::Rect& bounds) {
  engine::FromEngine message;
  engine::PointerLockChanged* changed = message.mutable_pointer_lock_changed();
  changed->set_view(id());
  changed->set_locked(!bounds.IsEmpty());
  HostConnection::Get().Send(message);
}

void View::SetRestoredBoundsInDIP(const gfx::Rect& bounds) {}

gfx::Rect View::GetRestoredBoundsInDIP() const {
  return GetBoundsInDIP();
}

void View::SetWindowIcons(const gfx::ImageSkia& window_icon, const gfx::ImageSkia& app_icon) {}

void View::SizeConstraintsChanged() {}

}  // namespace rikka
