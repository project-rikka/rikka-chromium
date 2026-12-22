#ifndef RIKKA_BLOCKING_LIBRARY_H_
#define RIKKA_BLOCKING_LIBRARY_H_

#include <stddef.h>
#include <stdint.h>

namespace rikka {

// The C interface of blocking/src/lib.rs, which describes it.
struct LibraryText {
  const char* data;
  size_t length;
};

struct LibraryList {
  LibraryText text;
  bool trusted;
};

struct LibraryRules;

using LibrarySink = void (*)(void* context, LibraryText text);

enum LibraryVerdict : int {
  kAllow = 0,
  kBlock = 1,
  kReplace = 2,
};

struct Library {
  LibraryRules* (*create)(const LibraryList* lists, size_t count, LibraryText resources);
  void (*free)(LibraryRules* rules);
  LibraryVerdict (*check)(const LibraryRules* rules,
                          LibraryText url,
                          LibraryText source,
                          LibraryText kind,
                          LibrarySink sink,
                          void* context);
  void (*page)(const LibraryRules* rules, LibraryText url, LibrarySink sink, void* context);
  void (*generic)(const LibraryRules* rules,
                  LibraryText classes,
                  LibraryText ids,
                  LibraryText exceptions,
                  LibrarySink sink,
                  void* context);

  // Loads the library that lies beside the program, on the first call. Null when it is not there.
  static const Library* Get();
};

}  // namespace rikka

#endif  // RIKKA_BLOCKING_LIBRARY_H_
