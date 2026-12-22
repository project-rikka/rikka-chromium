#ifndef RIKKA_OZONE_TEXT_INPUT_H_
#define RIKKA_OZONE_TEXT_INPUT_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "rikka/protocol/view.pb.h"
#include "ui/base/ime/linux/linux_input_method_context.h"
#include "ui/base/ime/virtual_keyboard_controller_stub.h"
#include "ui/gfx/native_ui_types.h"

namespace rikka {

class ViewRegistry;

// The host runs the input method. It learns here what is edited, and sends back what is composed.
class TextInput : public ui::LinuxInputMethodContext {
 public:
  TextInput(ViewRegistry& views, ui::LinuxInputMethodContextDelegate* delegate);
  TextInput(const TextInput&) = delete;
  TextInput& operator=(const TextInput&) = delete;
  ~TextInput() override;

  void Compose(const engine::Compose& compose);
  void Commit(const engine::CommitText& commit);
  void DeleteSurrounding(const engine::DeleteSurroundingText& deletion);

  // ui::LinuxInputMethodContext:
  bool DispatchKeyEvent(const ui::KeyEvent& key_event) override;
  bool IsPeekKeyEvent(const ui::KeyEvent& key_event) override;
  void SetCursorLocation(const gfx::Rect& rect) override;
  void SetSurroundingText(const std::u16string& text,
                          const gfx::Range& text_range,
                          const gfx::Range& composition_range,
                          const gfx::Range& selection_range) override;
  void Reset() override;
  void UpdateFocus(bool has_client,
                   ui::TextInputType old_type,
                   const TextInputClientAttributes& new_client_attributes,
                   ui::TextInputClient::FocusReason reason) override;
  ui::VirtualKeyboardController* GetVirtualKeyboardController() override;

 private:
  void SendState(const TextInputClientAttributes& attributes);

  const raw_ref<ViewRegistry> views_;
  const raw_ptr<ui::LinuxInputMethodContextDelegate> delegate_;
  const gfx::AcceleratedWidget widget_;
  TextInputClientAttributes attributes_;
  bool composing_ = false;
  ui::VirtualKeyboardControllerStub virtual_keyboard_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_TEXT_INPUT_H_
