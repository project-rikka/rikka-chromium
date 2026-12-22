#include "rikka/browser/hosted_extensions.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/extensions/extension_view_host.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/extensions/extension_action_delegate.h"
#include "chrome/browser/ui/extensions/extension_action_view_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/extensions/extension_popup.h"
#include "components/sessions/content/session_tab_helper.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_host.h"
#include "extensions/browser/extension_host_observer.h"
#include "extensions/common/command.h"
#include "rikka/browser/images.h"
#include "rikka/browser/page_view.h"
#include "rikka/browser/tab_page.h"
#include "rikka/channel/host_connection.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/bubble/bubble_anchor.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/controls/webview/webview.h"

namespace rikka {

namespace {

// Leaves room for the badge around an icon of 16.
constexpr gfx::Size kIconSize(28, 28);

// Opens an extension's popup over the page; the host moves it to the button.
class ActionDelegate : public ExtensionActionDelegate, public extensions::ExtensionHostObserver {
 public:
  explicit ActionDelegate(BrowserWindowInterface& browser) : browser_(browser) {}

  // ExtensionActionDelegate:
  void AttachToModel(ExtensionActionViewModel* model) override {}
  void DetachFromModel() override {}
  // HostedExtensions knows the shortcuts.
  void RegisterCommand() override {}
  void UnregisterCommand() override {}
  bool IsShowingPopup() const override { return popup_.IsObserving(); }

  void HidePopup() override {
    if (extensions::ExtensionHost* popup = popup_.GetSource()) {
      popup_.Reset();
      popup->Close();
    }
  }

  gfx::NativeView GetPopupNativeViewForTesting() override { return gfx::NativeView(); }

  void TriggerPopup(std::unique_ptr<extensions::ExtensionViewHost> host,
                    PopupShowAction show_action,
                    bool by_user,
                    ShowPopupCallback callback) override {
    HidePopup();
    TabPage* page = TabPage::Showing(browser_->GetTabStripModel()->GetActiveWebContents());
    if (!page) {
      if (callback) {
        std::move(callback).Run(nullptr);
      }
      return;
    }
    popup_.Observe(host.get());
    ExtensionPopup::ShowPopup(&*browser_, std::move(host), views::BubbleAnchor(&page->page_view()),
                              views::BubbleBorder::TOP_RIGHT, show_action, std::move(callback));
  }

  void ShowContextMenuAsFallback() override {}
  void CloseExtensionsMenuIfOpen() override {}

  // extensions::ExtensionHostObserver:
  void OnExtensionHostDestroyed(extensions::ExtensionHost* host) override { popup_.Reset(); }

 private:
  const raw_ref<BrowserWindowInterface> browser_;
  base::ScopedObservation<extensions::ExtensionHost, extensions::ExtensionHostObserver> popup_{
      this};
};

}  // namespace

HostedExtensions::Action::Action() = default;
HostedExtensions::Action::Action(Action&&) = default;
HostedExtensions::Action& HostedExtensions::Action::operator=(Action&&) = default;
HostedExtensions::Action::~Action() = default;

HostedExtensions::HostedExtensions(BrowserWindowInterface& browser)
    : browser_(browser), registration_(browser.GetUnownedUserDataHost(), *this) {
  ToolbarActionsModel* model = ToolbarActionsModel::Get(browser.GetProfile());
  if (!model) {
    return;
  }
  observation_.Observe(model);
  if (model->actions_initialized()) {
    OnToolbarModelInitialized();
  }
}

HostedExtensions::~HostedExtensions() = default;

void HostedExtensions::Add(const std::string& id) {
  Action action;
  action.model = ExtensionActionViewModel::Create(id, &*browser_,
                                                  std::make_unique<ActionDelegate>(*browser_));
  if (!action.model) {
    return;
  }
  action.icon_changes = action.model->RegisterIconUpdateObserver(
      base::BindRepeating(&HostedExtensions::Update, base::Unretained(this)));
  actions_.insert_or_assign(id, std::move(action));
}

void HostedExtensions::Click(const std::string& extension) {
  if (ToolbarActionViewModel* action = GetActionForId(extension)) {
    action->ExecuteUserAction(ToolbarActionViewModel::InvocationSource::kToolbarButton);
  }
}

bool HostedExtensions::Press(const ui::Accelerator& accelerator) {
  for (const auto& [id, action] : actions_) {
    extensions::Command command;
    if (action.model->GetExtensionCommand(&command) && command.accelerator() == accelerator) {
      action.model->ExecuteUserAction(ToolbarActionViewModel::InvocationSource::kCommand);
      return true;
    }
  }
  return false;
}

void HostedExtensions::Update() {
  if (!weak_factory_.HasWeakPtrs()) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&HostedExtensions::Send, weak_factory_.GetWeakPtr()));
  }
}

void HostedExtensions::Send() {
  weak_factory_.InvalidateWeakPtrs();
  content::WebContents* contents = browser_->GetTabStripModel()->GetActiveWebContents();
  if (!contents) {
    return;
  }
  engine::FromEngine message;
  engine::ExtensionActions* actions = message.mutable_extension_actions();
  actions->set_tab(sessions::SessionTabHelper::IdForTab(contents).id());
  for (const auto& [id, action] : actions_) {
    engine::ExtensionAction* sent = actions->add_actions();
    sent->set_extension(id);
    sent->set_title(base::UTF16ToUTF8(action.model->GetActionTitle(contents)));
    sent->set_enabled(action.model->IsEnabled(contents));
    sent->set_icon(EncodeImage(
        action.model->GetIcon(contents, kIconSize).Rasterize(&contents->GetColorProvider())));
  }
  std::string serialized = actions->SerializeAsString();
  if (serialized != sent_) {
    sent_ = std::move(serialized);
    HostConnection::Get().Send(message);
  }
}

ToolbarActionViewModel* HostedExtensions::GetActionForId(const std::string& action_id) {
  auto found = actions_.find(action_id);
  return found == actions_.end() ? nullptr : found->second.model.get();
}

void HostedExtensions::HideActivePopup() {
  for (const auto& [id, action] : actions_) {
    action.model->HidePopup();
  }
}

void HostedExtensions::CloseExtensionsMenuIfOpen() {}

bool HostedExtensions::ShowToolbarActionPopupForAPICall(const std::string& action_id,
                                                        ShowPopupCallback callback) {
  ToolbarActionViewModel* action = GetActionForId(action_id);
  if (!action) {
    return false;
  }
  action->TriggerPopupForAPI(std::move(callback));
  return true;
}

void HostedExtensions::ToggleExtensionsMenu() {}

bool HostedExtensions::HasAnyExtensions() const {
  return !actions_.empty();
}

void HostedExtensions::OnToolbarActionAdded(const ToolbarActionsModel::ActionId& id) {
  Add(id);
  Update();
}

void HostedExtensions::OnToolbarActionRemoved(const ToolbarActionsModel::ActionId& id) {
  actions_.erase(id);
  Update();
}

void HostedExtensions::OnToolbarActionUpdated(const ToolbarActionsModel::ActionId& id) {
  Update();
}

void HostedExtensions::OnToolbarModelInitialized() {
  for (const ToolbarActionsModel::ActionId& id : observation_.GetSource()->action_ids()) {
    Add(id);
  }
  Update();
}

void HostedExtensions::OnToolbarPinnedActionsChanged() {}

void HostedExtensions::OnToolbarActionsModelShutdown() {
  actions_.clear();
  observation_.Reset();
}

}  // namespace rikka
