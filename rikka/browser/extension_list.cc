#include "rikka/browser/extension_list.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/extensions/extension_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/extensions/extension_enable_flow.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/image_loader.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/ui_util.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_set.h"
#include "extensions/common/icons/extension_icon_set.h"
#include "extensions/common/manifest_handlers/description_info.h"
#include "extensions/common/manifest_handlers/icons_handler.h"
#include "extensions/common/manifest_handlers/options_page_info.h"
#include "extensions/common/manifest_handlers/manifest_url_handlers.h"
#include "rikka/browser/images.h"
#include "rikka/channel/host_connection.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"

namespace rikka {

namespace {

constexpr int kIconSize = 48;

std::string IconKey(const extensions::Extension& extension) {
  return base::StrCat({extension.id(), " ", extension.VersionString()});
}

}  // namespace

ExtensionList::ExtensionList(Profile& profile) : profile_(profile) {
  observation_.Observe(extensions::ExtensionRegistry::Get(&profile));
  Update();
}

ExtensionList::~ExtensionList() = default;

void ExtensionList::Command(const engine::CommandExtension& request) {
  using Extension = engine::CommandExtension;
  auto* registrar = extensions::ExtensionRegistrar::Get(&*profile_);
  const std::string& id = request.extension();
  if (!observation_.IsObserving() || !observation_.GetSource()->GetInstalledExtension(id)) {
    return;
  }
  switch (request.command()) {
    case Extension::COMMAND_ENABLE:
      // Asks the person when the extension wants more than it was granted.
      enabling_ = std::make_unique<ExtensionEnableFlow>(&*profile_, id, this);
      enabling_->Start();
      break;
    case Extension::COMMAND_DISABLE:
      registrar->DisableExtension(id, {extensions::disable_reason::DISABLE_USER_ACTION});
      break;
    case Extension::COMMAND_UNINSTALL: {
      std::u16string error;
      if (!registrar->UninstallExtension(id, extensions::UNINSTALL_REASON_USER_INITIATED, &error)) {
        LOG(ERROR) << "failed to uninstall the extension " << id << ": " << error;
      }
      break;
    }
    case Extension::COMMAND_ALLOW_INCOGNITO:
      extensions::util::SetIsIncognitoEnabled(id, &*profile_, true);
      Update();
      break;
    case Extension::COMMAND_FORBID_INCOGNITO:
      extensions::util::SetIsIncognitoEnabled(id, &*profile_, false);
      Update();
      break;
    default:
      break;
  }
}

void ExtensionList::Update() {
  if (!update_factory_.HasWeakPtrs()) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ExtensionList::Send, update_factory_.GetWeakPtr()));
  }
}

void ExtensionList::Send() {
  update_factory_.InvalidateWeakPtrs();
  if (!observation_.IsObserving()) {
    return;
  }
  extensions::ExtensionRegistry& registry = *observation_.GetSource();
  const extensions::ManagementPolicy* policy =
      extensions::ExtensionSystem::Get(&*profile_)->management_policy();
  engine::FromEngine message;
  engine::Extensions* list = message.mutable_extensions();
  for (const scoped_refptr<const extensions::Extension>& extension :
       registry.GenerateInstalledExtensionsSet()) {
    if (!extensions::ui_util::ShouldDisplayInExtensionSettings(*extension)) {
      continue;
    }
    engine::Extension* sent = list->add_extensions();
    sent->set_extension(extension->id());
    sent->set_name(extension->name());
    sent->set_version(extension->GetVersionForDisplay());
    sent->set_description(extensions::DescriptionInfo::GetDescription(*extension));
    sent->set_enabled(registry.enabled_extensions().Contains(extension->id()));
    sent->set_required(policy && !policy->UserMayModifySettings(extension.get(), nullptr));
    sent->set_allowed_incognito(extensions::util::IsIncognitoEnabled(extension->id(), &*profile_));
    sent->set_options_url(
        extensions::OptionsPageInfo::GetOptionsPage(extension.get()).possibly_invalid_spec());
    sent->set_homepage_url(
        extensions::ManifestURL::GetHomepageURL(extension.get()).possibly_invalid_spec());
    auto icon = icons_.find(IconKey(*extension));
    if (icon == icons_.end()) {
      LoadIcon(*extension);
    } else {
      sent->set_icon(icon->second);
    }
  }
  HostConnection::Get().Send(message);
}

void ExtensionList::LoadIcon(const extensions::Extension& extension) {
  const std::string key = IconKey(extension);
  icons_[key] = std::string();
  extensions::ImageLoader::Get(&*profile_)
      ->LoadImageAsync(&extension,
                       extensions::IconsInfo::GetIconResource(&extension, kIconSize,
                                                              ExtensionIconSet::Match::kBigger),
                       gfx::Size(kIconSize, kIconSize),
                       base::BindOnce(&ExtensionList::OnIconLoaded, icon_factory_.GetWeakPtr(), key));
}

void ExtensionList::OnIconLoaded(const std::string& key, const gfx::Image& icon) {
  if (!icon.IsEmpty()) {
    icons_[key] = EncodeImage(icon.AsImageSkia());
    Update();
  }
}

void ExtensionList::OnExtensionLoaded(content::BrowserContext* context,
                                      const extensions::Extension* extension) {
  Update();
}

void ExtensionList::OnExtensionUnloaded(content::BrowserContext* context,
                                        const extensions::Extension* extension,
                                        extensions::UnloadedExtensionReason reason) {
  Update();
}

void ExtensionList::OnExtensionInstalled(content::BrowserContext* context,
                                         const extensions::Extension* extension,
                                         bool is_update) {
  Update();
}

void ExtensionList::OnExtensionUninstalled(content::BrowserContext* context,
                                           const extensions::Extension* extension,
                                           extensions::UninstallReason reason) {
  icons_.erase(IconKey(*extension));
  Update();
}

void ExtensionList::OnShutdown(extensions::ExtensionRegistry* registry) {
  observation_.Reset();
}

void ExtensionList::ExtensionEnableFlowFinished() {
  Update();
}

void ExtensionList::ExtensionEnableFlowAborted(bool user_initiated) {
  Update();
}

}  // namespace rikka
