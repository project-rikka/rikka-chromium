#ifndef RIKKA_BROWSER_HOSTED_EXTENSIONS_H_
#define RIKKA_BROWSER_HOSTED_EXTENSIONS_H_

#include <map>
#include <memory>
#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/extensions/extensions_container.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class ExtensionActionViewModel;

namespace ui {
class Accelerator;
}  // namespace ui

namespace rikka {

// The buttons of extensions in a window. The host draws them; their popups are views.
class HostedExtensions : public ExtensionsContainer, public ToolbarActionsModel::Observer {
 public:
  explicit HostedExtensions(BrowserWindowInterface& browser);
  HostedExtensions(const HostedExtensions&) = delete;
  HostedExtensions& operator=(const HostedExtensions&) = delete;
  ~HostedExtensions() override;

  void Click(const std::string& extension);
  // Presses the button whose shortcut this is. Returns whether there is one.
  bool Press(const ui::Accelerator& accelerator);
  // Tells the host about the buttons soon, once for all changes until then.
  void Update();

  // ExtensionsContainer:
  ToolbarActionViewModel* GetActionForId(const std::string& action_id) override;
  void HideActivePopup() override;
  void CloseExtensionsMenuIfOpen() override;
  bool ShowToolbarActionPopupForAPICall(const std::string& action_id,
                                        ShowPopupCallback callback) override;
  void ToggleExtensionsMenu() override;
  bool HasAnyExtensions() const override;

  // ToolbarActionsModel::Observer:
  void OnToolbarActionAdded(const ToolbarActionsModel::ActionId& id) override;
  void OnToolbarActionRemoved(const ToolbarActionsModel::ActionId& id) override;
  void OnToolbarActionUpdated(const ToolbarActionsModel::ActionId& id) override;
  void OnToolbarModelInitialized() override;
  void OnToolbarPinnedActionsChanged() override;
  void OnToolbarActionsModelShutdown() override;

 private:
  struct Action {
    Action();
    Action(Action&&);
    Action& operator=(Action&&);
    ~Action();

    std::unique_ptr<ExtensionActionViewModel> model;
    base::CallbackListSubscription icon_changes;
  };

  void Add(const std::string& id);
  void Send();

  const raw_ref<BrowserWindowInterface> browser_;
  std::map<std::string, Action> actions_;
  std::string sent_;
  base::ScopedObservation<ToolbarActionsModel, ToolbarActionsModel::Observer> observation_{this};
  ui::ScopedUnownedUserData<ExtensionsContainer> registration_;
  // Its pointers belong to an update that is on its way.
  base::WeakPtrFactory<HostedExtensions> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_EXTENSIONS_H_
