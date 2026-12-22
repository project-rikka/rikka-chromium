#include "rikka/browser/saved_tab.h"

#include <algorithm>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/pickle.h"
#include "base/time/time.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"

namespace rikka {

namespace {

// Longer entries lose what was typed into their forms.
constexpr int kMaxEntryBytes = 1024 * 1024;

}  // namespace

std::string SaveTab(content::WebContents& contents) {
  content::NavigationController& controller = contents.GetController();
  base::Pickle saved;
  saved.WriteInt(std::max(controller.GetCurrentEntryIndex(), 0));
  saved.WriteInt(controller.GetEntryCount());
  for (int i = 0; i < controller.GetEntryCount(); ++i) {
    sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(i,
                                                                      controller.GetEntryAtIndex(i))
        .WriteToPickle(kMaxEntryBytes, &saved);
  }
  const auto bytes = base::as_chars(base::span(saved));
  return std::string(bytes.begin(), bytes.end());
}

bool RestoreTab(BrowserWindowInterface& window, const std::string& saved, int index, bool active) {
  const base::Pickle pickle = base::Pickle::WithUnownedBuffer(base::as_byte_span(saved));
  base::PickleIterator read(pickle);
  int selected = 0;
  int count = 0;
  if (!read.ReadInt(&selected) || !read.ReadInt(&count) || count <= 0 || selected < 0 ||
      selected >= count) {
    return false;
  }
  std::vector<sessions::SerializedNavigationEntry> entries;
  for (int i = 0; i < count; ++i) {
    sessions::SerializedNavigationEntry entry;
    if (!entry.ReadFromPickle(&read)) {
      return false;
    }
    entry.set_index(i);
    entries.push_back(std::move(entry));
  }
  chrome::AddRestoredTab(&window, entries, index, selected, /*extension_app_id=*/std::string(),
                         /*group=*/std::nullopt, active, /*pin=*/false, base::TimeTicks(),
                         base::Time(), /*storage_namespace=*/nullptr,
                         sessions::SerializedUserAgentOverride(), /*extra_data=*/{},
                         /*from_session_restore=*/false, /*is_active_browser=*/std::nullopt);
  return true;
}

}  // namespace rikka
