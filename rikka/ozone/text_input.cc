#include "rikka/ozone/text_input.h"

#include "base/strings/utf_string_conversions.h"
#include "rikka/channel/host_connection.h"
#include "rikka/ozone/view.h"
#include "rikka/ozone/view_registry.h"
#include "ui/base/ime/composition_text.h"
#include "ui/base/ime/ime_text_span.h"
#include "ui/base/ime/text_input_flags.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/range/range.h"

namespace rikka {

namespace {

engine::TextInputChanged::Type ToMessage(ui::TextInputType type) {
  switch (type) {
    case ui::TEXT_INPUT_TYPE_NONE:
    case ui::TEXT_INPUT_TYPE_NULL:
      return engine::TextInputChanged::TYPE_NONE;
    case ui::TEXT_INPUT_TYPE_TEXT:
      return engine::TextInputChanged::TYPE_TEXT;
    case ui::TEXT_INPUT_TYPE_TEXT_AREA:
    case ui::TEXT_INPUT_TYPE_CONTENT_EDITABLE:
      return engine::TextInputChanged::TYPE_MULTILINE;
    case ui::TEXT_INPUT_TYPE_PASSWORD:
      return engine::TextInputChanged::TYPE_PASSWORD;
    case ui::TEXT_INPUT_TYPE_SEARCH:
      return engine::TextInputChanged::TYPE_SEARCH;
    case ui::TEXT_INPUT_TYPE_EMAIL:
      return engine::TextInputChanged::TYPE_EMAIL;
    case ui::TEXT_INPUT_TYPE_NUMBER:
      return engine::TextInputChanged::TYPE_NUMBER;
    case ui::TEXT_INPUT_TYPE_TELEPHONE:
      return engine::TextInputChanged::TYPE_TELEPHONE;
    case ui::TEXT_INPUT_TYPE_URL:
      return engine::TextInputChanged::TYPE_URL;
    case ui::TEXT_INPUT_TYPE_DATE:
    case ui::TEXT_INPUT_TYPE_MONTH:
    case ui::TEXT_INPUT_TYPE_WEEK:
      return engine::TextInputChanged::TYPE_DATE;
    case ui::TEXT_INPUT_TYPE_TIME:
      return engine::TextInputChanged::TYPE_TIME;
    case ui::TEXT_INPUT_TYPE_DATE_TIME:
    case ui::TEXT_INPUT_TYPE_DATE_TIME_LOCAL:
    case ui::TEXT_INPUT_TYPE_DATE_TIME_FIELD:
      return engine::TextInputChanged::TYPE_DATETIME;
  }
}

ui::ImeTextSpan ToImeSpan(const engine::Compose::Span& span) {
  ui::ImeTextSpan translated;
  translated.type = ui::ImeTextSpan::Type::kComposition;
  translated.start_offset = span.start();
  translated.end_offset = span.end();
  translated.thickness = span.style() == engine::Compose::Span::STYLE_HIGHLIGHT
                             ? ui::ImeTextSpan::Thickness::kThick
                             : ui::ImeTextSpan::Thickness::kThin;
  return translated;
}

}  // namespace

TextInput::TextInput(ViewRegistry& views, ui::LinuxInputMethodContextDelegate* delegate)
    : views_(views), delegate_(delegate), widget_(delegate->GetClientWindowKey()) {
  views_->AddTextInput(widget_, this);
}

TextInput::~TextInput() {
  views_->RemoveTextInput(widget_, this);
}

void TextInput::Compose(const engine::Compose& compose) {
  if (compose.text().empty()) {
    if (composing_) {
      composing_ = false;
      delegate_->OnPreeditEnd();
    }
    return;
  }
  ui::CompositionText composition;
  composition.text = base::UTF8ToUTF16(compose.text());
  for (const engine::Compose::Span& span : compose.spans()) {
    if (span.start() < span.end() && span.end() <= composition.text.size()) {
      composition.ime_text_spans.push_back(ToImeSpan(span));
    }
  }
  if (compose.selection_start() <= composition.text.size() &&
      compose.selection_end() <= composition.text.size()) {
    composition.selection = gfx::Range(compose.selection_start(), compose.selection_end());
  } else {
    composition.selection = gfx::Range(composition.text.size());
  }
  if (!composing_) {
    composing_ = true;
    delegate_->OnPreeditStart();
  }
  delegate_->OnPreeditChanged(composition);
}

void TextInput::Commit(const engine::CommitText& commit) {
  composing_ = false;
  delegate_->OnCommit(base::UTF8ToUTF16(commit.text()));
}

void TextInput::DeleteSurrounding(const engine::DeleteSurroundingText& deletion) {
  delegate_->OnDeleteSurroundingText(deletion.before(), deletion.after());
}

bool TextInput::DispatchKeyEvent(const ui::KeyEvent& key_event) {
  return false;
}

bool TextInput::IsPeekKeyEvent(const ui::KeyEvent& key_event) {
  return false;
}

void TextInput::SetCursorLocation(const gfx::Rect& rect) {
  const View* view = views_->Find(widget_);
  if (!view) {
    return;
  }
  const gfx::Rect caret = view->ScreenToView(rect);
  engine::FromEngine message;
  engine::CaretMoved* moved = message.mutable_caret_moved();
  moved->set_view(static_cast<uint32_t>(widget_));
  engine::Rect* bounds = moved->mutable_bounds();
  bounds->set_x(caret.x());
  bounds->set_y(caret.y());
  bounds->set_width(static_cast<uint32_t>(caret.width()));
  bounds->set_height(static_cast<uint32_t>(caret.height()));
  HostConnection::Get().Send(message);
}

void TextInput::SetSurroundingText(const std::u16string& text,
                                   const gfx::Range& text_range,
                                   const gfx::Range& composition_range,
                                   const gfx::Range& selection_range) {
  if (!selection_range.IsValid() || !text_range.Contains(selection_range)) {
    return;
  }
  engine::FromEngine message;
  engine::SurroundingTextChanged* changed = message.mutable_surrounding_text_changed();
  changed->set_view(static_cast<uint32_t>(widget_));
  changed->set_text(base::UTF16ToUTF8(text));
  changed->set_selection_start(
      static_cast<uint32_t>(selection_range.GetMin() - text_range.GetMin()));
  changed->set_selection_end(
      static_cast<uint32_t>(selection_range.GetMax() - text_range.GetMin()));
  HostConnection::Get().Send(message);
}

void TextInput::Reset() {
  composing_ = false;
  // The host drops its composition when it hears of the input anew.
  SendState(attributes_);
}

void TextInput::UpdateFocus(bool has_client,
                            ui::TextInputType old_type,
                            const TextInputClientAttributes& new_client_attributes,
                            ui::TextInputClient::FocusReason reason) {
  attributes_ = has_client ? new_client_attributes : TextInputClientAttributes();
  SendState(attributes_);
}

ui::VirtualKeyboardController* TextInput::GetVirtualKeyboardController() {
  return &virtual_keyboard_;
}

void TextInput::SendState(const TextInputClientAttributes& attributes) {
  engine::FromEngine message;
  engine::TextInputChanged* changed = message.mutable_text_input_changed();
  changed->set_view(static_cast<uint32_t>(widget_));
  changed->set_type(ToMessage(attributes.input_type));
  changed->set_spellcheck(!(attributes.flags & ui::TEXT_INPUT_FLAG_SPELLCHECK_OFF));
  changed->set_capitalize(attributes.flags & (ui::TEXT_INPUT_FLAG_AUTOCAPITALIZE_CHARACTERS |
                                              ui::TEXT_INPUT_FLAG_AUTOCAPITALIZE_WORDS |
                                              ui::TEXT_INPUT_FLAG_AUTOCAPITALIZE_SENTENCES));
  changed->set_sensitive(!attributes.should_do_learning);
  HostConnection::Get().Send(message);
}

}  // namespace rikka
