#include "rikka/ozone/view_registry.h"

#include "base/check.h"
#include "rikka/ozone/screen.h"
#include "rikka/ozone/text_input.h"
#include "rikka/ozone/view.h"

namespace rikka {

ViewRegistry::ViewRegistry() = default;
ViewRegistry::~ViewRegistry() = default;

gfx::AcceleratedWidget ViewRegistry::Add(View* view) {
  const gfx::AcceleratedWidget widget = ++last_widget_;
  views_.emplace(widget, view);
  return widget;
}

void ViewRegistry::Remove(gfx::AcceleratedWidget widget) {
  views_.erase(widget);
}

View* ViewRegistry::Find(gfx::AcceleratedWidget widget) const {
  auto found = views_.find(widget);
  return found == views_.end() ? nullptr : found->second.get();
}

void ViewRegistry::AddTextInput(gfx::AcceleratedWidget widget, TextInput* input) {
  text_inputs_[widget] = input;
}

void ViewRegistry::RemoveTextInput(gfx::AcceleratedWidget widget, TextInput* input) {
  auto found = text_inputs_.find(widget);
  if (found != text_inputs_.end() && found->second == input) {
    text_inputs_.erase(found);
  }
}

TextInput* ViewRegistry::FindTextInput(uint32_t view) const {
  auto found = text_inputs_.find(view);
  return found == text_inputs_.end() ? nullptr : found->second.get();
}

void ViewRegistry::SetScreen(Screen* screen) {
  screen_ = screen;
}

void ViewRegistry::Handle(const engine::ToEngine& message, Packet& packet) {
  // A view may be gone by the time a message for it arrives.
  switch (message.message_case()) {
    case engine::ToEngine::kScreens:
      if (screen_) {
        screen_->Update(message.screens().screens());
      }
      break;
    case engine::ToEngine::kConfigureView:
      if (View* view = Find(message.configure_view().view())) {
        view->Configure(message.configure_view());
      }
      break;
    case engine::ToEngine::kFocusView:
      if (View* view = Find(message.focus_view().view())) {
        view->SetFocused(message.focus_view().focused());
      }
      break;
    case engine::ToEngine::kCloseView:
      if (View* view = Find(message.close_view().view())) {
        view->RequestClose();
      }
      break;
    case engine::ToEngine::kPointer:
      if (View* view = Find(message.pointer().view())) {
        view->HandlePointer(message.pointer());
      }
      break;
    case engine::ToEngine::kTouch:
      if (View* view = Find(message.touch().view())) {
        view->HandleTouch(message.touch());
      }
      break;
    case engine::ToEngine::kWheel:
      if (View* view = Find(message.wheel().view())) {
        view->HandleWheel(message.wheel());
      }
      break;
    case engine::ToEngine::kTouchpadScroll:
      if (View* view = Find(message.touchpad_scroll().view())) {
        view->HandleTouchpadScroll(message.touchpad_scroll());
      }
      break;
    case engine::ToEngine::kTouchpadPinch:
      if (View* view = Find(message.touchpad_pinch().view())) {
        view->HandleTouchpadPinch(message.touchpad_pinch());
      }
      break;
    case engine::ToEngine::kKey:
      if (View* view = Find(message.key().view())) {
        view->HandleKey(message.key());
      }
      break;
    case engine::ToEngine::kCompose:
      if (TextInput* input = FindTextInput(message.compose().view())) {
        input->Compose(message.compose());
      }
      break;
    case engine::ToEngine::kCommitText:
      if (TextInput* input = FindTextInput(message.commit_text().view())) {
        input->Commit(message.commit_text());
      }
      break;
    case engine::ToEngine::kDeleteSurroundingText:
      if (TextInput* input = FindTextInput(message.delete_surrounding_text().view())) {
        input->DeleteSurrounding(message.delete_surrounding_text());
      }
      break;
    case engine::ToEngine::kDragEntered:
      if (View* view = Find(message.drag_entered().view())) {
        view->drag().Handle(message, packet);
      }
      break;
    case engine::ToEngine::kDragMoved:
      if (View* view = Find(message.drag_moved().view())) {
        view->drag().Handle(message, packet);
      }
      break;
    case engine::ToEngine::kDragLeft:
      if (View* view = Find(message.drag_left().view())) {
        view->drag().Handle(message, packet);
      }
      break;
    case engine::ToEngine::kDragDropped:
      if (View* view = Find(message.drag_dropped().view())) {
        view->drag().Handle(message, packet);
      }
      break;
    case engine::ToEngine::kDragEnded:
      if (View* view = Find(message.drag_ended().view())) {
        view->drag().Handle(message, packet);
      }
      break;
    default:
      break;
  }
}

}  // namespace rikka
