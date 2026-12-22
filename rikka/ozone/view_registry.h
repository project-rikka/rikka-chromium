#ifndef RIKKA_OZONE_VIEW_REGISTRY_H_
#define RIKKA_OZONE_VIEW_REGISTRY_H_

#include <cstdint>
#include <map>

#include "base/memory/raw_ptr.h"
#include "rikka/channel/packet.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/gfx/native_ui_types.h"

namespace rikka {

class Screen;
class TextInput;
class View;

// The open views and their text inputs by id, and the way of the host's messages to them.
class ViewRegistry {
 public:
  ViewRegistry();
  ViewRegistry(const ViewRegistry&) = delete;
  ViewRegistry& operator=(const ViewRegistry&) = delete;
  ~ViewRegistry();

  gfx::AcceleratedWidget Add(View* view);
  void Remove(gfx::AcceleratedWidget widget);
  View* Find(gfx::AcceleratedWidget widget) const;

  void AddTextInput(gfx::AcceleratedWidget widget, TextInput* input);
  void RemoveTextInput(gfx::AcceleratedWidget widget, TextInput* input);

  void SetScreen(Screen* screen);

  void Handle(const engine::ToEngine& message, Packet& packet);

 private:
  TextInput* FindTextInput(uint32_t view) const;

  gfx::AcceleratedWidget last_widget_ = gfx::kNullAcceleratedWidget;
  std::map<gfx::AcceleratedWidget, raw_ptr<View>> views_;
  std::map<gfx::AcceleratedWidget, raw_ptr<TextInput>> text_inputs_;
  raw_ptr<Screen> screen_ = nullptr;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_VIEW_REGISTRY_H_
