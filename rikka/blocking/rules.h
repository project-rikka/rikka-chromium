#ifndef RIKKA_BLOCKING_RULES_H_
#define RIKKA_BLOCKING_RULES_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "rikka/blocking/library.h"

namespace rikka {

struct FilterList {
  std::string text;
  // Whether the list may use scriptlets that reach into pages deeply.
  bool trusted = false;
};

// Compiled filter lists, which any thread may ask.
class Rules : public base::RefCountedThreadSafe<Rules> {
 public:
  struct Verdict {
    bool blocked = false;
    // The data: address of what stands in for the request; empty when nothing does.
    std::string replacement;
  };
  struct Page {
    std::string style;
    std::string script;
    // Selectors that the generic rules leave alone, one per line; none when the page takes no generic rules.
    std::optional<std::string> exceptions;
  };

  // Takes a while. Null when the library is missing.
  static scoped_refptr<Rules> Compile(const std::vector<FilterList>& lists,
                                      std::string_view resources);

  // The kind is one that filter lists name, such as "script".
  Verdict Check(std::string_view url, std::string_view source, std::string_view kind) const;
  Page PageRules(std::string_view url) const;
  // The style sheet for classes and ids that a page uses, one per line.
  std::string GenericStyle(std::string_view classes,
                           std::string_view ids,
                           std::string_view exceptions) const;

 private:
  friend class base::RefCountedThreadSafe<Rules>;

  Rules(const Library& library, LibraryRules* rules);
  ~Rules();

  const raw_ptr<const Library> library_;
  // Memory of the library's own allocator.
  RAW_PTR_EXCLUSION LibraryRules* const rules_;
};

}  // namespace rikka

#endif  // RIKKA_BLOCKING_RULES_H_
