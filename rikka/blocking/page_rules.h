#ifndef RIKKA_BLOCKING_PAGE_RULES_H_
#define RIKKA_BLOCKING_PAGE_RULES_H_

#include "content/public/browser/web_contents_observer.h"

namespace rikka {

// Gives every document of a tab the rules that change pages.
class PageRules : public content::WebContentsObserver {
 public:
  explicit PageRules(content::WebContents& contents);
  ~PageRules() override;

  // content::WebContentsObserver:
  void ReadyToCommitNavigation(content::NavigationHandle* navigation) override;
};

}  // namespace rikka

#endif  // RIKKA_BLOCKING_PAGE_RULES_H_
