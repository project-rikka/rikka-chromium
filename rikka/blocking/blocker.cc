#include "rikka/blocking/blocker.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/strings/string_view_util.h"
#include "base/task/thread_pool.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "rikka/channel/memory_file.h"
#include "rikka/channel/packet.h"
#include "url/origin.h"

namespace rikka {

namespace {

struct Source {
  base::ScopedFD file;
  bool trusted;
};

std::string ReadText(const base::ScopedFD& file) {
  const std::optional<std::vector<uint8_t>> data =
      file.is_valid() ? ReadMemoryFile(file.get()) : std::nullopt;
  return data ? std::string(base::as_string_view(base::span(*data))) : std::string();
}

scoped_refptr<Rules> Compile(std::vector<Source> sources, base::ScopedFD resources) {
  std::vector<FilterList> lists;
  for (const Source& source : sources) {
    lists.push_back({ReadText(source.file), source.trusted});
  }
  return Rules::Compile(lists, ReadText(resources));
}

std::string SiteOf(const url::Origin& origin) {
  std::string site = net::registry_controlled_domains::GetDomainAndRegistry(
      origin, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return site.empty() ? origin.host() : site;
}

}  // namespace

Blocker& Blocker::Get() {
  static base::NoDestructor<Blocker> blocker;
  return *blocker;
}

Blocker::Blocker() = default;
Blocker::~Blocker() = default;

void Blocker::Handle(const engine::ToEngine& message, Packet& packet) {
  if (message.has_set_filter_lists()) {
    SetRules(message.set_filter_lists(), packet);
  } else if (message.has_configure_blocking()) {
    const engine::ConfigureBlocking& wanted = message.configure_blocking();
    enabled_ = wanted.enabled();
    allowed_sites_ = {wanted.allowed_sites().begin(), wanted.allowed_sites().end()};
    allowed_incognito_sites_ = {wanted.allowed_incognito_sites().begin(),
                                wanted.allowed_incognito_sites().end()};
  }
}

void Blocker::SetRules(const engine::SetFilterLists& lists, Packet& packet) {
  std::vector<Source> sources;
  for (const engine::SetFilterLists::List& list : lists.lists()) {
    sources.push_back({packet.Take(list.fd()), list.trusted()});
  }
  base::ScopedFD resources = lists.has_resources() ? packet.Take(lists.resources())
                                                   : base::ScopedFD();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&Compile, std::move(sources), std::move(resources)),
      base::BindOnce(&Blocker::OnCompiled, base::Unretained(this), ++generation_));
}

void Blocker::OnCompiled(uint32_t generation, scoped_refptr<Rules> rules) {
  if (generation != generation_) {
    return;
  }
  base::AutoLock hold(lock_);
  rules_.swap(rules);
}

bool Blocker::AppliesTo(const url::Origin& top, bool incognito) const {
  if (!enabled_) {
    return false;
  }
  const std::string site = SiteOf(top);
  return !allowed_sites_.contains(site) &&
         !(incognito && allowed_incognito_sites_.contains(site));
}

scoped_refptr<Rules> Blocker::rules() const {
  base::AutoLock hold(lock_);
  return rules_;
}

}  // namespace rikka
