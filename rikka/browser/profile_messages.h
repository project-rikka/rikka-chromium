#ifndef RIKKA_BROWSER_PROFILE_MESSAGES_H_
#define RIKKA_BROWSER_PROFILE_MESSAGES_H_

#include "rikka/protocol/engine.pb.h"

namespace rikka {

// Carries out the message if it is about preferences, permissions, stored data, downloads or extensions.
void HandleProfileMessage(const engine::ToEngine& message);

}  // namespace rikka

#endif  // RIKKA_BROWSER_PROFILE_MESSAGES_H_
