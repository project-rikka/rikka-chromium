#ifndef RIKKA_HOOKS_HOOKS_H_
#define RIKKA_HOOKS_HOOKS_H_

class BrowserWindow;
class BrowserWindowInterface;
class ChromeBrowserMainParts;

namespace rikka {

// Where //chrome calls //rikka/browser, which depends on //chrome itself. Empty hooks leave Chromium as it is.
struct Hooks {
  // The window of a new browser.
  BrowserWindow* (*create_window)(BrowserWindowInterface* browser) = nullptr;
  // Adds a part to the start and end of the browser process.
  void (*add_main_parts)(ChromeBrowserMainParts* parts) = nullptr;
};

Hooks& GetHooks();

}  // namespace rikka

#endif  // RIKKA_HOOKS_HOOKS_H_
