#ifndef RIKKA_BROWSER_PAGE_MENU_H_
#define RIKKA_BROWSER_PAGE_MENU_H_

#include <memory>

class RenderViewContextMenuBase;

namespace rikka {

// Has the host show the context menu of a page, with the items that Chromium and its extensions put into it.
void ShowPageMenu(std::unique_ptr<RenderViewContextMenuBase> menu);

}  // namespace rikka

#endif  // RIKKA_BROWSER_PAGE_MENU_H_
