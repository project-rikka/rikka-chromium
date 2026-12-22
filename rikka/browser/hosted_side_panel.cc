#include "rikka/browser/hosted_side_panel.h"

#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/extensions/extension_side_panel_manager.h"
#include "chrome/browser/ui/side_panel/side_panel_entry.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_waiter.h"
#include "chrome/browser/ui/side_panel/side_panel_enums.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_id.h"
#include "components/tabs/public/tab_interface.h"
#include "rikka/channel/host_connection.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget_delegate.h"

namespace rikka {

namespace {

constexpr int kInitialHeight = 720;

}  // namespace

HostedSidePanel::HostedSidePanel(BrowserWindowInterface& browser) : SidePanelUIBase(&browser) {
  if (SidePanelRegistry* registry = SidePanelRegistry::From(&browser)) {
    extensions_ = std::make_unique<extensions::ExtensionSidePanelManager>(&browser, registry);
  }
}

HostedSidePanel::~HostedSidePanel() = default;

void HostedSidePanel::ShowFrom(SidePanelEntryKey entry_key,
                               gfx::Rect starting_bounds_in_browser_coordinates) {
  SidePanelUI::Show(entry_key);
}

void HostedSidePanel::Toggle(SidePanelEntryKey key, SidePanelOpenTrigger open_trigger) {
  if (IsSidePanelEntryShowing(key)) {
    Close(SidePanelEntryHideReason::kSidePanelClosed, /*suppress_animations=*/true);
  } else if (GetUniqueKeyForKey(key)) {
    Show(key, open_trigger, /*suppress_animations=*/true);
  }
}

void HostedSidePanel::Show(const UniqueKey& key,
                           std::optional<SidePanelOpenTrigger> open_trigger,
                           bool suppress_animations) {
  // The panels of Chromium itself have no place in the host.
  if (browser()->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      key.key.id() != SidePanelEntryId::kExtension) {
    return;
  }
  if (current_key() == key) {
    waiter()->ResetLoadingEntryIfNecessary();
    return;
  }
  waiter()->WaitForEntry(
      GetEntryForUniqueKey(key),
      base::BindOnce(&HostedSidePanel::PopulateSidePanel, base::Unretained(this),
                     suppress_animations, key, open_trigger));
}

void HostedSidePanel::PopulateSidePanel(bool suppress_animations,
                                        const UniqueKey& unique_key,
                                        std::optional<SidePanelOpenTrigger> open_trigger,
                                        SidePanelEntry* entry,
                                        std::optional<SidePanelNativeView> content_view) {
  Clear(SidePanelEntryHideReason::kReplaced);

  auto holder = std::make_unique<views::View>();
  holder->SetLayoutManager(std::make_unique<views::FillLayout>());
  content_ = holder->AddChildView(content_view ? std::move(*content_view) : entry->GetContent());
  content_->SetVisible(true);

  delegate_ = std::make_unique<views::WidgetDelegate>();
  delegate_->SetCanResize(true);
  delegate_->SetCanActivate(true);
  delegate_->SetContentsView(std::move(holder));
  views::Widget::InitParams params(views::Widget::InitParams::CLIENT_OWNS_WIDGET,
                                   views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.name = "RikkaSidePanel";
  params.delegate = delegate_.get();
  params.bounds = gfx::Rect(entry->GetDefaultContentWidth(), kInitialHeight);
  widget_ = std::make_unique<views::Widget>();
  widget_->Init(std::move(params));
  widget_->MakeCloseSynchronous(
      base::BindOnce(&HostedSidePanel::OnCloseRequested, base::Unretained(this)));

  engine::FromEngine message;
  engine::SidePanelOpened* opened = message.mutable_side_panel_opened();
  opened->set_tab(sessions::SessionTabHelper::IdForTab(
                      browser()->GetActiveTabInterface()->GetContents())
                      .id());
  opened->set_view(
      static_cast<uint32_t>(widget_->GetNativeWindow()->GetHost()->GetAcceleratedWidget()));
  opened->set_extension(entry->key().extension_id().value_or(std::string()));
  HostConnection::Get().Send(message);
  widget_->Show();

  SetCurrentKey(unique_key);
  if (SidePanelRegistry* registry = GetActiveContextualRegistry()) {
    registry->ResetActiveEntry();
  }
  entry->OnEntryShown();
  NotifyShownCallbacks();
}

void HostedSidePanel::MaybeShowEntryOnTabStripModelChanged(
    SidePanelRegistry* old_contextual_registry,
    SidePanelRegistry* new_contextual_registry) {
  std::optional<UniqueKey> key = IsSidePanelShowing() ? GetNewActiveKeyOnTabChanged()
                                                      : std::nullopt;
  if (!key && new_contextual_registry && new_contextual_registry->GetActiveEntry()) {
    key = UniqueKey{browser()->GetActiveTabInterface()->GetHandle(),
                    (*new_contextual_registry->GetActiveEntry())->key()};
  }
  if (key) {
    Show(*key, SidePanelOpenTrigger::kTabChanged, /*suppress_animations=*/true);
  } else {
    Clear(SidePanelEntryHideReason::kBackgrounded);
  }
}

void HostedSidePanel::Close(SidePanelEntryHideReason hide_reason, bool suppress_animations) {
  if (!IsSidePanelShowing()) {
    return;
  }
  Clear(hide_reason);
  if (SidePanelRegistry* registry = GetActiveContextualRegistry()) {
    registry->ResetActiveEntry();
  }
  SidePanelRegistry::From(browser())->ResetActiveEntry();
}

void HostedSidePanel::OnCloseRequested(views::Widget::ClosedReason reason) {
  Close(SidePanelEntryHideReason::kSidePanelClosed, /*suppress_animations=*/true);
}

void HostedSidePanel::Clear(SidePanelEntryHideReason reason) {
  if (!IsSidePanelShowing()) {
    return;
  }
  SidePanelEntry* entry = GetEntryForUniqueKey(*current_key());
  if (entry) {
    entry->OnEntryWillHide(reason);
  }
  views::View* content = std::exchange(content_, nullptr);
  std::unique_ptr<views::View> taken = content->parent()->RemoveChildViewT(content);
  if (entry) {
    entry->CacheView(std::move(taken));
  }
  SetCurrentKey(std::nullopt);
  widget_.reset();
  delegate_.reset();
  if (entry) {
    entry->OnEntryHidden();
  }
}

void HostedSidePanel::OverrideContentsWidth(int width) {}
void HostedSidePanel::ResetContentsWidthOverride() {}

content::WebContents* HostedSidePanel::GetWebContentsForTest(SidePanelEntryId id) {
  return nullptr;
}

void HostedSidePanel::DisableAnimationsForTesting() {}
void HostedSidePanel::SetNoDelaysForTesting(bool no_delays_for_testing) {}

}  // namespace rikka
