#include "rikka/blocking/library.h"

#include <optional>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/logging.h"
#include "base/native_library.h"
#include "base/path_service.h"

namespace rikka {

namespace {

template <typename Function>
bool Resolve(base::NativeLibrary library, const char* name, Function& function) {
  function = reinterpret_cast<Function>(base::GetFunctionPointerFromNativeLibrary(library, name));
  return function != nullptr;
}

std::optional<Library> Load() {
  base::NativeLibraryLoadError error;
  base::NativeLibrary loaded = base::LoadNativeLibrary(
      base::PathService::CheckedGet(base::DIR_MODULE).Append("librikka_blocking.so"), &error);
  Library library;
  if (!loaded || !Resolve(loaded, "rikka_blocking_new", library.create) ||
      !Resolve(loaded, "rikka_blocking_free", library.free) ||
      !Resolve(loaded, "rikka_blocking_check", library.check) ||
      !Resolve(loaded, "rikka_blocking_page", library.page) ||
      !Resolve(loaded, "rikka_blocking_generic", library.generic)) {
    LOG(ERROR) << "failed to load the filter engine: " << error.ToString();
    return std::nullopt;
  }
  return library;
}

}  // namespace

// static
const Library* Library::Get() {
  static const std::optional<Library> library = Load();
  return library ? &*library : nullptr;
}

}  // namespace rikka
