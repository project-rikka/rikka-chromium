#include "rikka/scroll/snap_scope.h"

namespace rikka {

namespace {

constinit thread_local bool snapping = false;

}  // namespace

SnapScope::SnapScope() : active_(&snapping, true) {}

SnapScope::~SnapScope() = default;

bool SnapScope::IsActive() {
  return snapping;
}

}  // namespace rikka
