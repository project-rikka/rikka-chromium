#ifndef RIKKA_BROWSER_SAVED_TAB_H_
#define RIKKA_BROWSER_SAVED_TAB_H_

#include <string>

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace rikka {

// The history of the page with everything that brings each entry back, such as the text in its forms.
std::string SaveTab(content::WebContents& contents);

// Opens a tab at the index with the saved history. Returns whether it could be read.
bool RestoreTab(BrowserWindowInterface& window, const std::string& saved, int index, bool active);

}  // namespace rikka

#endif  // RIKKA_BROWSER_SAVED_TAB_H_
