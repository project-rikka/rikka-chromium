#include "rikka/hooks/hooks.h"

namespace rikka {

Hooks& GetHooks() {
  static constinit Hooks hooks;
  return hooks;
}

}  // namespace rikka
