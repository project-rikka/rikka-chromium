#include "rikka/ozone/transfer.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "base/logging.h"
#include "rikka/channel/memory_file.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/ozone/platform/wayland/host/wayland_exchange_data_provider.h"

namespace rikka {

namespace {

// Leaves room for the image of a drag.
constexpr size_t kMaxFiles = 15;

}  // namespace

TransferWriter::TransferWriter(TransferList& list) : list_(list) {}
TransferWriter::~TransferWriter() = default;

void TransferWriter::Add(const std::string& mime_type, scoped_refptr<base::RefCountedBytes> data) {
  if (!data) {
    return;
  }
  auto file = std::ranges::find_if(
      files_, [&](const File& file) { return file.data->as_vector() == data->as_vector(); });
  if (file == files_.end()) {
    base::ScopedFD descriptor;
    if (files_.size() < kMaxFiles) {
      descriptor = WriteMemoryFile(data->as_vector());
    }
    if (!descriptor.is_valid()) {
      LOG(ERROR) << "left out " << mime_type;
      return;
    }
    files_.push_back({std::move(data), std::move(descriptor)});
    file = std::prev(files_.end());
  }
  engine::TransferData* entry = list_.Add();
  entry->set_mime_type(mime_type);
  entry->set_fd(static_cast<uint32_t>(std::distance(files_.begin(), file)));
}

void TransferWriter::AttachTo(Packet& packet) {
  for (File& file : files_) {
    packet.Attach(std::move(file.descriptor));
  }
  files_.clear();
}

scoped_refptr<base::RefCountedBytes> TakeData(Packet& packet, uint32_t index) {
  const base::ScopedFD file = packet.Take(index);
  if (!file.is_valid()) {
    return nullptr;
  }
  std::optional<std::vector<uint8_t>> data = ReadMemoryFile(file.get());
  return data ? base::MakeRefCounted<base::RefCountedBytes>(std::move(*data)) : nullptr;
}

std::unique_ptr<ui::OSExchangeData> ReadExchangeData(const TransferList& list, Packet& packet) {
  auto provider = std::make_unique<ui::WaylandExchangeDataProvider>();
  for (const engine::TransferData& entry : list) {
    if (scoped_refptr<base::RefCountedBytes> data = TakeData(packet, entry.fd());
        data && ui::IsMimeTypeSupported(entry.mime_type())) {
      provider->AddData(std::move(data), entry.mime_type());
    }
  }
  return std::make_unique<ui::OSExchangeData>(std::move(provider));
}

void WriteExchangeData(const ui::OSExchangeData& data, TransferWriter& writer) {
  // The platform creates no other providers.
  const auto& provider = static_cast<const ui::WaylandExchangeDataProvider&>(data.provider());
  for (const std::string& mime_type : provider.BuildMimeTypesList()) {
    std::string text;
    if (provider.ExtractData(mime_type, &text)) {
      writer.Add(mime_type, base::MakeRefCounted<base::RefCountedBytes>(base::as_byte_span(text)));
    }
  }
}

base::ScopedFD WriteBitmap(const SkBitmap& bitmap, engine::Bitmap& message) {
  const SkImageInfo info = SkImageInfo::Make(bitmap.width(), bitmap.height(),
                                             kBGRA_8888_SkColorType, kPremul_SkAlphaType);
  std::vector<uint8_t> pixels(info.computeMinByteSize());
  if (!bitmap.readPixels(info, pixels.data(), info.minRowBytes(), 0, 0)) {
    LOG(ERROR) << "failed to read an image";
    return base::ScopedFD();
  }
  message.set_width(static_cast<uint32_t>(bitmap.width()));
  message.set_height(static_cast<uint32_t>(bitmap.height()));
  return WriteMemoryFile(pixels);
}

int FromMessage(const engine::DragActions& actions) {
  return (actions.copy() ? ui::DragDropTypes::DRAG_COPY : 0) |
         (actions.move() ? ui::DragDropTypes::DRAG_MOVE : 0) |
         (actions.link() ? ui::DragDropTypes::DRAG_LINK : 0);
}

engine::DragActions ToMessage(int operations) {
  engine::DragActions actions;
  actions.set_copy(operations & ui::DragDropTypes::DRAG_COPY);
  actions.set_move(operations & ui::DragDropTypes::DRAG_MOVE);
  actions.set_link(operations & ui::DragDropTypes::DRAG_LINK);
  return actions;
}

}  // namespace rikka
