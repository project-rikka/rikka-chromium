#ifndef RIKKA_BROWSER_HOSTED_DEVTOOLS_H_
#define RIKKA_BROWSER_HOSTED_DEVTOOLS_H_

#include "chrome/browser/devtools/devtools_ui_controller.h"

namespace rikka {

// Docks DevTools to the pages of a window.
class HostedDevtools : public DevtoolsUIController {
 public:
  explicit HostedDevtools(BrowserWindowInterface& browser);
  ~HostedDevtools() override;

  // DevtoolsUIController:
  bool UpdateDevtools(content::WebContents* web_contents,
                      bool update_devtools_web_contents) override;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_DEVTOOLS_H_
