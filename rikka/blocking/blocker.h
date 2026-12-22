#ifndef RIKKA_BLOCKING_BLOCKER_H_
#define RIKKA_BLOCKING_BLOCKER_H_

#include <cstdint>
#include <string>

#include "base/containers/flat_set.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/synchronization/lock.h"
#include "base/thread_annotations.h"
#include "rikka/blocking/rules.h"
#include "rikka/protocol/engine.pb.h"

namespace url {
class Origin;
}  // namespace url

namespace rikka {

struct Packet;

// What the host wants blocked. Lives on the UI thread, except for rules().
class Blocker {
 public:
  static Blocker& Get();

  Blocker(const Blocker&) = delete;
  Blocker& operator=(const Blocker&) = delete;

  // Handles the host's messages about blocking and leaves others alone.
  void Handle(const engine::ToEngine& message, Packet& packet);

  // Whether pages of tabs that show the site lose what the rules name.
  bool AppliesTo(const url::Origin& top, bool incognito) const;

  // Null until the host's lists are compiled.
  scoped_refptr<Rules> rules() const;

 private:
  friend class base::NoDestructor<Blocker>;

  Blocker();
  ~Blocker();

  void SetRules(const engine::SetFilterLists& lists, Packet& packet);
  void OnCompiled(uint32_t generation, scoped_refptr<Rules> rules);

  bool enabled_ = false;
  base::flat_set<std::string> allowed_sites_;
  base::flat_set<std::string> allowed_incognito_sites_;
  uint32_t generation_ = 0;

  mutable base::Lock lock_;
  scoped_refptr<Rules> rules_ GUARDED_BY(lock_);
};

}  // namespace rikka

#endif  // RIKKA_BLOCKING_BLOCKER_H_
