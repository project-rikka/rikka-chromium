#include "rikka/ozone/clipboard.h"

#include <algorithm>
#include <utility>

#include "base/strings/string_util.h"
#include "rikka/channel/host_connection.h"
#include "rikka/ozone/transfer.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/clipboard_constants.h"

namespace rikka {

namespace {

// Empty when no text is offered.
std::string TextTypeOf(const std::vector<std::string>& offered) {
  for (const char* type : {ui::kMimeTypeUtf8PlainText, ui::kMimeTypeLinuxUtf8String,
                           ui::kMimeTypePlainText, ui::kMimeTypeLinuxText,
                           ui::kMimeTypeLinuxString}) {
    auto found = std::ranges::find_if(offered, [type](const std::string& mime_type) {
      return base::EqualsCaseInsensitiveASCII(mime_type, type);
    });
    if (found != offered.end()) {
      return *found;
    }
  }
  return std::string();
}

}  // namespace

Clipboard::Selection::Selection() = default;
Clipboard::Selection::~Selection() = default;

Clipboard::Clipboard() = default;
Clipboard::~Clipboard() = default;

void Clipboard::Handle(const engine::ToEngine& message, Packet& packet) {
  if (message.has_selection_offered()) {
    OnOffered(message.selection_offered());
  } else if (message.has_selection_data()) {
    OnData(message.selection_data(), packet);
  }
}

void Clipboard::OnOffered(const engine::SelectionOffered& offer) {
  const ui::ClipboardBuffer buffer =
      offer.primary() ? ui::ClipboardBuffer::kSelection : ui::ClipboardBuffer::kCopyPaste;
  Selection& selection = selections_[buffer];
  selection.own.clear();
  selection.offered.assign(offer.mime_types().begin(), offer.mime_types().end());
  selection.text = TextTypeOf(selection.offered);
  if (!selection.text.empty() &&
      !std::ranges::contains(selection.offered, ui::kMimeTypePlainText)) {
    selection.offered.push_back(ui::kMimeTypePlainText);
  }
  if (on_changed_) {
    on_changed_.Run(buffer);
  }
}

void Clipboard::OnData(const engine::SelectionData& data, Packet& packet) {
  auto wanted = wanted_.find(data.request());
  if (wanted == wanted_.end()) {
    return;
  }
  RequestDataClosure callback = std::move(wanted->second);
  wanted_.erase(wanted);
  std::move(callback).Run(data.has_fd() ? TakeData(packet, data.fd()) : nullptr);
}

void Clipboard::OfferClipboardData(ui::ClipboardBuffer buffer, const DataMap& data_map) {
  Selection& selection = selections_[buffer];
  selection.own = data_map;
  selection.offered.clear();

  engine::FromEngine message;
  engine::SelectionPublished* published = message.mutable_selection_published();
  published->set_primary(buffer == ui::ClipboardBuffer::kSelection);
  TransferWriter writer(*published->mutable_data());
  for (const auto& [mime_type, data] : data_map) {
    selection.offered.push_back(mime_type);
    writer.Add(mime_type, data);
  }
  Packet packet(message);
  writer.AttachTo(packet);
  HostConnection::Get().Send(std::move(packet));
  if (on_changed_) {
    on_changed_.Run(buffer);
  }
}

void Clipboard::RequestClipboardData(ui::ClipboardBuffer buffer,
                                     const std::string& mime_type,
                                     RequestDataClosure callback) {
  const Selection& selection = selections_[buffer];
  if (!selection.own.empty()) {
    auto data = selection.own.find(mime_type);
    std::move(callback).Run(data == selection.own.end() ? nullptr : data->second);
    return;
  }
  if (!std::ranges::contains(selection.offered, mime_type)) {
    std::move(callback).Run(nullptr);
    return;
  }
  const uint32_t request = ++last_request_;
  wanted_.emplace(request, std::move(callback));
  engine::FromEngine message;
  engine::SelectionWanted* wanted = message.mutable_selection_wanted();
  wanted->set_request(request);
  wanted->set_primary(buffer == ui::ClipboardBuffer::kSelection);
  wanted->set_mime_type(mime_type == ui::kMimeTypePlainText ? selection.text : mime_type);
  HostConnection::Get().Send(message);
}

void Clipboard::GetAvailableMimeTypes(ui::ClipboardBuffer buffer, GetMimeTypesClosure callback) {
  std::move(callback).Run(selections_[buffer].offered);
}

void Clipboard::IsSelectionOwner(ui::ClipboardBuffer buffer, IsSelectionOwnerClosure callback) {
  std::move(callback).Run(!selections_[buffer].own.empty());
}

void Clipboard::SetClipboardDataChangedCallback(ClipboardDataChangedCallback callback) {
  on_changed_ = std::move(callback);
}

bool Clipboard::IsSelectionBufferAvailable() const {
  return true;
}

}  // namespace rikka
