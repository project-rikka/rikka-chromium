#ifndef RIKKA_BROWSER_PAGE_MENU_H_
#define RIKKA_BROWSER_PAGE_MENU_H_

#include <memory>

class RenderViewContextMenuBase;

namespace rikka {

// Has the host show the context menu of a page, with the items that Chromium and its extensions put into it.
// Returns false and leaves the menu alone when no tab shows the page, as for docked DevTools.
bool ShowPageMenu(std::unique_ptr<RenderViewContextMenuBase>& menu);

}  // namespace rikka

#endif  // RIKKA_BROWSER_PAGE_MENU_H_
