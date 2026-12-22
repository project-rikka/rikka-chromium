#ifndef RIKKA_OZONE_TRANSFER_H_
#define RIKKA_OZONE_TRANSFER_H_

#include <memory>
#include <string>
#include <vector>

#include "base/files/scoped_file.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "rikka/channel/packet.h"
#include "rikka/protocol/transfer.pb.h"
#include "third_party/protobuf/src/google/protobuf/repeated_ptr_field.h"

class SkBitmap;

namespace ui {
class OSExchangeData;
}  // namespace ui

namespace rikka {

using TransferList = google::protobuf::RepeatedPtrField<engine::TransferData>;

// Collects data of the clipboard or a drag for one packet, in which equal data travels once.
class TransferWriter {
 public:
  explicit TransferWriter(TransferList& list);
  TransferWriter(const TransferWriter&) = delete;
  TransferWriter& operator=(const TransferWriter&) = delete;
  ~TransferWriter();

  void Add(const std::string& mime_type, scoped_refptr<base::RefCountedBytes> data);

  uint32_t file_count() const { return static_cast<uint32_t>(files_.size()); }

  // Adds the files that the list names to the packet of the finished message, before any others.
  void AttachTo(Packet& packet);

 private:
  struct File {
    scoped_refptr<base::RefCountedBytes> data;
    base::ScopedFD descriptor;
  };

  TransferList& list_;
  std::vector<File> files_;
};

// Null when the packet has no such file or it cannot be read.
scoped_refptr<base::RefCountedBytes> TakeData(Packet& packet, uint32_t index);

// What a drag of the host carries.
std::unique_ptr<ui::OSExchangeData> ReadExchangeData(const TransferList& list, Packet& packet);
void WriteExchangeData(const ui::OSExchangeData& data, TransferWriter& writer);

// Fills in the size of the bitmap and returns the file of its pixels, which the caller attaches.
base::ScopedFD WriteBitmap(const SkBitmap& bitmap, engine::Bitmap& message);

// Between the message's actions and ui::DragDropTypes.
int FromMessage(const engine::DragActions& actions);
engine::DragActions ToMessage(int operations);

}  // namespace rikka

#endif  // RIKKA_OZONE_TRANSFER_H_
