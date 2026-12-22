#ifndef RIKKA_BROWSER_TAB_MESSAGES_H_
#define RIKKA_BROWSER_TAB_MESSAGES_H_

#include "rikka/protocol/engine.pb.h"

namespace rikka {

// Carries out the message if it is about windows or tabs.
void HandleTabMessage(const engine::ToEngine& message);

}  // namespace rikka

#endif  // RIKKA_BROWSER_TAB_MESSAGES_H_
