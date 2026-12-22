#include "rikka/browser/navigation_gate.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "rikka/browser/tab_page.h"
#include "url/gurl.h"

namespace rikka {

void NavigationGate::Add(content::NavigationThrottleRegistry& registry) {
  if (registry.GetNavigationHandle().IsInPrimaryMainFrame()) {
    registry.AddThrottle(std::make_unique<NavigationGate>(registry));
  }
}

NavigationGate::NavigationGate(content::NavigationThrottleRegistry& registry)
    : NavigationThrottle(registry) {}

NavigationGate::~NavigationGate() = default;

content::NavigationThrottle::ThrottleCheckResult NavigationGate::WillStartRequest() {
  return navigation_handle()->IsRendererInitiated() ? Ask(/*redirect=*/false) : PROCEED;
}

content::NavigationThrottle::ThrottleCheckResult NavigationGate::WillRedirectRequest() {
  return Ask(/*redirect=*/true);
}

const char* NavigationGate::GetNameForLogging() {
  return "RikkaNavigationGate";
}

content::NavigationThrottle::ThrottleCheckResult NavigationGate::Ask(bool redirect) {
  // A tab that is only now opening is not known to the host yet.
  const TabPage* page = TabPage::Showing(navigation_handle()->GetWebContents());
  if (!page || !page->asks_navigation()) {
    return PROCEED;
  }
  engine::Request question;
  engine::NavigationRequest* navigation = question.mutable_navigation();
  navigation->set_url(navigation_handle()->GetURL().spec());
  navigation->set_redirect(redirect);
  navigation->set_user_gesture(navigation_handle()->HasUserGesture());
  request_ = HostRequest(navigation_handle()->GetWebContents(), std::move(question),
                         base::BindOnce(&NavigationGate::OnAnswer, base::Unretained(this)));
  return DEFER;
}

void NavigationGate::OnAnswer(const engine::Answer& answer) {
  // Either call may destroy this.
  if (answer.navigation()) {
    Resume();
  } else {
    CancelDeferredNavigation(CANCEL_AND_IGNORE);
  }
}

}  // namespace rikka
