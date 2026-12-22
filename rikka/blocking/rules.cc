#include "rikka/blocking/rules.h"

#include "base/compiler_specific.h"

namespace rikka {

namespace {

LibraryText ToText(std::string_view text) {
  return {text.data(), text.size()};
}

void Collect(void* context, LibraryText text) {
  // SAFETY: the library names memory that it owns until this returns.
  static_cast<std::vector<std::string>*>(context)->emplace_back(
      UNSAFE_BUFFERS(std::string_view(text.data, text.length)));
}

}  // namespace

// static
DISABLE_CFI_DLSYM
scoped_refptr<Rules> Rules::Compile(const std::vector<FilterList>& lists,
                                    std::string_view resources) {
  const Library* library = Library::Get();
  if (!library) {
    return nullptr;
  }
  std::vector<LibraryList> given;
  given.reserve(lists.size());
  for (const FilterList& list : lists) {
    given.push_back({ToText(list.text), list.trusted});
  }
  return base::WrapRefCounted(
      new Rules(*library, library->create(given.data(), given.size(), ToText(resources))));
}

Rules::Rules(const Library& library, LibraryRules* rules) : library_(&library), rules_(rules) {}

DISABLE_CFI_DLSYM
Rules::~Rules() {
  library_->free(rules_);
}

DISABLE_CFI_DLSYM
Rules::Verdict Rules::Check(std::string_view url,
                            std::string_view source,
                            std::string_view kind) const {
  std::vector<std::string> given;
  const LibraryVerdict verdict =
      library_->check(rules_, ToText(url), ToText(source), ToText(kind), &Collect, &given);
  return {.blocked = verdict != kAllow,
          .replacement = given.empty() ? std::string() : std::move(given.front())};
}

DISABLE_CFI_DLSYM
Rules::Page Rules::PageRules(std::string_view url) const {
  std::vector<std::string> given;
  library_->page(rules_, ToText(url), &Collect, &given);
  Page page{.style = std::move(given[0]), .script = std::move(given[1])};
  if (given.size() > 2) {
    page.exceptions = std::move(given[2]);
  }
  return page;
}

DISABLE_CFI_DLSYM
std::string Rules::GenericStyle(std::string_view classes,
                                std::string_view ids,
                                std::string_view exceptions) const {
  std::vector<std::string> given;
  library_->generic(rules_, ToText(classes), ToText(ids), ToText(exceptions), &Collect, &given);
  return std::move(given.front());
}

}  // namespace rikka
