#ifndef RIKKA_CHANNEL_MEMORY_FILE_H_
#define RIKKA_CHANNEL_MEMORY_FILE_H_

#include <cstdint>
#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "base/files/scoped_file.h"

namespace rikka {

// Files in memory, which carry data of any length beside a packet. Without a value or valid descriptor, the
// system refused and the reason is logged.
base::ScopedFD WriteMemoryFile(base::span<const uint8_t> data);
std::optional<std::vector<uint8_t>> ReadMemoryFile(int descriptor);

}  // namespace rikka

#endif  // RIKKA_CHANNEL_MEMORY_FILE_H_
