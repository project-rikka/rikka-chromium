#ifndef RIKKA_BROWSER_MAIN_PARTS_H_
#define RIKKA_BROWSER_MAIN_PARTS_H_

#include <memory>

#include "chrome/browser/chrome_browser_main_extra_parts.h"
#include "rikka/browser/host_messages.h"

class ScopedKeepAlive;

namespace rikka {

// Keeps the browser process running for the host, windows or not, and ends it when the host is gone.
class MainParts : public ChromeBrowserMainExtraParts {
 public:
  MainParts();
  MainParts(const MainParts&) = delete;
  MainParts& operator=(const MainParts&) = delete;
  ~MainParts() override;

  // ChromeBrowserMainExtraParts:
  void PreProfileInit() override;
  void PostProfileInit(Profile* profile, bool is_initial_profile) override;
  void PostBrowserStart() override;
  void PostMainMessageLoopRun() override;

 private:
  void OnHostGone();

  std::unique_ptr<ScopedKeepAlive> keep_alive_;
  std::unique_ptr<HostMessages> messages_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_MAIN_PARTS_H_
