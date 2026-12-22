#ifndef RIKKA_BROWSER_NAVIGATION_GATE_H_
#define RIKKA_BROWSER_NAVIGATION_GATE_H_

#include "content/public/browser/navigation_throttle.h"
#include "rikka/browser/host_requests.h"

namespace rikka {

// Holds a page back until the host lets it load, in the tabs where the host wants to be asked.
class NavigationGate : public content::NavigationThrottle {
 public:
  static void Add(content::NavigationThrottleRegistry& registry);

  explicit NavigationGate(content::NavigationThrottleRegistry& registry);
  NavigationGate(const NavigationGate&) = delete;
  NavigationGate& operator=(const NavigationGate&) = delete;
  ~NavigationGate() override;

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult Ask(bool redirect);
  void OnAnswer(const engine::Answer& answer);

  HostRequest request_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_NAVIGATION_GATE_H_
