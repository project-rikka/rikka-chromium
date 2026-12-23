#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "mojo/public/cpp/bindings/binder_map.h"
#include "rikka/channel/host_connection.h"
#include "rikka/ozone/clipboard.h"
#include "rikka/ozone/gpu/render_device.h"
#include "rikka/ozone/gpu/surface_connector.h"
#include "rikka/ozone/gpu/surface_factory.h"
#include "rikka/ozone/screen.h"
#include "rikka/ozone/surface_host.h"
#include "rikka/ozone/text_input.h"
#include "rikka/ozone/view.h"
#include "rikka/ozone/view_registry.h"
#include "ui/base/cursor/cursor_factory.h"
#include "ui/base/dragdrop/os_exchange_data_provider_factory_ozone.h"
#include "ui/base/ime/linux/input_method_auralinux.h"
#include "ui/base/ime/linux/linux_input_method_context_factory.h"
#include "ui/display/types/native_display_delegate.h"
#include "ui/events/ozone/layout/keyboard_layout_engine_manager.h"
#include "ui/events/ozone/layout/stub/stub_keyboard_layout_engine.h"
#include "ui/events/platform/platform_event_source.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/ozone/common/bitmap_cursor_factory.h"
#include "ui/ozone/common/stub_overlay_manager.h"
#include "ui/ozone/platform/wayland/host/wayland_exchange_data_provider.h"
#include "ui/ozone/public/ozone_platform.h"
#include "ui/ozone/public/platform_utils.h"
#include "ui/ozone/public/stub_input_controller.h"
#include "ui/ozone/public/system_input_injector.h"
#include "ui/platform_window/platform_window_init_properties.h"

namespace rikka {

namespace {

// Chromium expects one; the host's events go to the views directly.
class EventSource : public ui::PlatformEventSource {};

// Gives drags the data formats of Wayland, which are those of the host.
class Utils : public ui::PlatformUtils, public ui::OSExchangeDataProviderFactoryOzone {
 public:
  Utils() { SetInstance(this); }
  ~Utils() override { SetInstance(nullptr); }

  // ui::PlatformUtils:
  gfx::ImageSkia GetNativeWindowIcon(intptr_t target_window_id) override {
    return gfx::ImageSkia();
  }
  std::string GetWmWindowClass(const std::string& desktop_base_name) override {
    return desktop_base_name;
  }
  void OnUnhandledKeyEvent(const ui::KeyEvent& key_event) override {}

  // ui::OSExchangeDataProviderFactoryOzone:
  std::unique_ptr<ui::OSExchangeDataProvider> CreateProvider() override {
    return std::make_unique<ui::WaylandExchangeDataProvider>();
  }
};

class Platform : public ui::OzonePlatform {
 public:
  Platform() = default;

  // ui::OzonePlatform:
  ui::SurfaceFactoryOzone* GetSurfaceFactoryOzone() override { return surface_factory_.get(); }
  ui::OverlayManagerOzone* GetOverlayManager() override { return overlay_manager_.get(); }
  ui::CursorFactory* GetCursorFactory() override { return cursor_factory_.get(); }
  ui::InputController* GetInputController() override { return input_controller_.get(); }
  ui::GpuPlatformSupportHost* GetGpuPlatformSupportHost() override {
    return surface_host_.get();
  }
  std::unique_ptr<ui::SystemInputInjector> CreateSystemInputInjector() override {
    return nullptr;
  }
  std::unique_ptr<ui::PlatformWindow> CreatePlatformWindow(
      ui::PlatformWindowDelegate* delegate,
      ui::PlatformWindowInitProperties properties) override {
    return std::make_unique<View>(*views_, delegate, properties);
  }
  std::unique_ptr<display::NativeDisplayDelegate> CreateNativeDisplayDelegate() override {
    return nullptr;
  }
  std::unique_ptr<ui::PlatformScreen> CreateScreen() override {
    return std::make_unique<Screen>(*views_, HostConnection::Get().start().screens());
  }
  void InitScreen(ui::PlatformScreen* screen) override {}
  std::unique_ptr<ui::InputMethod> CreateInputMethod(
      ui::ImeKeyEventDispatcher* ime_key_event_dispatcher,
      gfx::AcceleratedWidget widget) override {
    return std::make_unique<ui::InputMethodAuraLinux>(ime_key_event_dispatcher, widget);
  }
  ui::PlatformClipboard* GetPlatformClipboard() override { return clipboard_.get(); }
  ui::PlatformUtils* GetPlatformUtils() override { return utils_.get(); }
  bool IsWindowCompositingSupported() const override { return true; }
  bool IsNativePixmapConfigSupported(viz::SharedImageFormat format,
                                     gfx::BufferUsage usage) const override {
    return RenderDevice::Get().Supports(format);
  }

  const PlatformProperties& GetPlatformProperties() override {
    struct Properties : PlatformProperties {
      // The lists that pages open name the page only this way, and the host shows no popup that belongs to nothing.
      Properties() { set_parent_for_non_top_level_windows = true; }
    };
    static const base::NoDestructor<Properties> properties;
    return *properties;
  }

  const PlatformRuntimeProperties& GetPlatformRuntimeProperties() override {
    static const PlatformRuntimeProperties properties = [] {
      PlatformRuntimeProperties filled;
      filled.supports_native_pixmaps = RenderDevice::Get().is_available();
      filled.supports_server_side_window_decorations = false;
      filled.supports_per_window_scaling = true;
      // Bubbles are views of their own, which the host may put beyond the page.
      filled.supports_subwindows_as_accelerated_widgets = true;
      return filled;
    }();
    return properties;
  }

  void AddInterfaces(mojo::BinderMap* binders) override {
    binders->Add<mojom::SurfaceConnector>(
        base::BindRepeating(&SurfaceConnector::Bind, base::Unretained(connector_.get())),
        base::SingleThreadTaskRunner::GetCurrentDefault());
  }

 private:
  bool InitializeUI(const InitParams& params) override {
    HostConnection& host = HostConnection::Get();
    views_ = std::make_unique<ViewRegistry>();
    clipboard_ = std::make_unique<Clipboard>();
    utils_ = std::make_unique<Utils>();
    host.SetViewHandler(base::BindRepeating(
        [](ViewRegistry* views, Clipboard* clipboard, const engine::ToEngine& message,
           Packet& packet) {
          views->Handle(message, packet);
          clipboard->Handle(message, packet);
        },
        base::Unretained(views_.get()), base::Unretained(clipboard_.get())));
    event_source_ = std::make_unique<EventSource>();
    keyboard_layout_ = std::make_unique<ui::StubKeyboardLayoutEngine>();
    ui::KeyboardLayoutEngineManager::SetKeyboardLayoutEngine(keyboard_layout_.get());
    cursor_factory_ = std::make_unique<ui::BitmapCursorFactory>();
    input_controller_ = std::make_unique<ui::StubInputController>();
    surface_host_ = std::make_unique<SurfaceHost>();
    ui::GetInputMethodContextFactoryForOzone() = base::BindRepeating(
        [](ViewRegistry* views, ui::LinuxInputMethodContextDelegate* delegate)
            -> std::unique_ptr<ui::LinuxInputMethodContext> {
          return std::make_unique<TextInput>(*views, delegate);
        },
        base::Unretained(views_.get()));
    return true;
  }

  void InitializeGPU(const InitParams& params) override {
    RenderDevice::Get().Open();
    connector_ = std::make_unique<SurfaceConnector>();
    surface_factory_ = std::make_unique<SurfaceFactory>(*connector_);
    overlay_manager_ = std::make_unique<ui::StubOverlayManager>();
  }

  // The browser process.
  std::unique_ptr<ViewRegistry> views_;
  std::unique_ptr<Clipboard> clipboard_;
  std::unique_ptr<Utils> utils_;
  std::unique_ptr<EventSource> event_source_;
  std::unique_ptr<ui::KeyboardLayoutEngine> keyboard_layout_;
  std::unique_ptr<ui::CursorFactory> cursor_factory_;
  std::unique_ptr<ui::InputController> input_controller_;
  std::unique_ptr<SurfaceHost> surface_host_;

  // The GPU process.
  std::unique_ptr<SurfaceConnector> connector_;
  std::unique_ptr<SurfaceFactory> surface_factory_;
  std::unique_ptr<ui::OverlayManagerOzone> overlay_manager_;
};

}  // namespace

ui::OzonePlatform* CreatePlatform() {
  return new Platform();
}

}  // namespace rikka

namespace ui {

// Named by the list of platforms that //ui/ozone generates.
OzonePlatform* CreateOzonePlatformRikka() {
  return rikka::CreatePlatform();
}

}  // namespace ui
