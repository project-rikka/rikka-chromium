#include "rikka/channel/memory_file.h"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"

namespace rikka {

base::ScopedFD WriteMemoryFile(base::span<const uint8_t> data) {
  base::ScopedFD file(memfd_create("rikka-data", MFD_CLOEXEC));
  if (!file.is_valid() || !base::WriteFileDescriptor(file.get(), data)) {
    PLOG(ERROR) << "failed to write a memory file";
    return base::ScopedFD();
  }
  return file;
}

std::optional<std::vector<uint8_t>> ReadMemoryFile(int descriptor) {
  struct stat status;
  if (fstat(descriptor, &status) != 0) {
    PLOG(ERROR) << "failed to read a memory file";
    return std::nullopt;
  }
  std::vector<uint8_t> data(static_cast<size_t>(status.st_size));
  size_t read = 0;
  while (read < data.size()) {
    const base::span<uint8_t> rest = base::span(data).subspan(read);
    const ssize_t count = HANDLE_EINTR(
        pread(descriptor, rest.data(), rest.size(), static_cast<off_t>(read)));
    if (count <= 0) {
      PLOG(ERROR) << "failed to read a memory file";
      return std::nullopt;
    }
    read += static_cast<size_t>(count);
  }
  return data;
}

}  // namespace rikka
