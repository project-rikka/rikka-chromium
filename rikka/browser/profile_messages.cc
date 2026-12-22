#include "rikka/browser/profile_messages.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/memory/raw_ref.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/browsing_data/chrome_browsing_data_remover_constants.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/content_settings/core/browser/content_settings_registry.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/browser/website_settings_info.h"
#include "components/content_settings/core/browser/website_settings_registry.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/permissions/request_type.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browsing_data_filter_builder.h"
#include "content/public/browser/browsing_data_remover.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "rikka/browser/profile_service.h"
#include "rikka/channel/host_connection.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace rikka {

namespace {

using Remover = content::BrowsingDataRemover;

// The profiles whose pages the host shows: the one of the folder and, once a window needed it, its incognito one.
std::vector<Profile*> OpenProfiles() {
  Profile* profile = ProfileManager::GetLastUsedProfile();
  std::vector<Profile*> profiles = {profile};
  if (Profile* incognito = profile->GetPrimaryOTRProfile(/*create_if_needed=*/false)) {
    profiles.push_back(incognito);
  }
  return profiles;
}

void SetPreference(const engine::SetPreference& request) {
  PrefService* const services[] = {ProfileManager::GetLastUsedProfile()->GetPrefs(),
                                   g_browser_process->local_state()};
  for (PrefService* service : services) {
    const PrefService::Preference* preference = service->FindPreference(request.name());
    if (!preference) {
      continue;
    }
    if (request.value().empty()) {
      service->ClearPref(request.name());
      return;
    }
    std::optional<base::Value> value =
        base::JSONReader::Read(request.value(), base::JSON_PARSE_RFC);
    if (!value || value->type() != preference->GetType()) {
      LOG(ERROR) << "unusable value for the preference " << request.name();
      return;
    }
    service->Set(request.name(), std::move(*value));
    return;
  }
  LOG(ERROR) << "unknown preference " << request.name();
}

ContentSetting ToSetting(engine::Permission permission) {
  switch (permission) {
    case engine::PERMISSION_ASK:
      return CONTENT_SETTING_ASK;
    case engine::PERMISSION_ALLOW:
      return CONTENT_SETTING_ALLOW;
    case engine::PERMISSION_BLOCK:
      return CONTENT_SETTING_BLOCK;
    default:
      return CONTENT_SETTING_DEFAULT;
  }
}

engine::Permission ToMessage(ContentSetting setting) {
  switch (setting) {
    case CONTENT_SETTING_ASK:
      return engine::PERMISSION_ASK;
    case CONTENT_SETTING_ALLOW:
      return engine::PERMISSION_ALLOW;
    case CONTENT_SETTING_BLOCK:
      return engine::PERMISSION_BLOCK;
    default:
      return engine::PERMISSION_UNSPECIFIED;
  }
}

void SetPermission(const engine::SetPermission& request) {
  const content_settings::WebsiteSettingsInfo* info =
      content_settings::WebsiteSettingsRegistry::GetInstance()->GetByName(request.name());
  if (!info || !content_settings::ContentSettingsRegistry::GetInstance()->Get(info->type())) {
    LOG(ERROR) << "unknown permission " << request.name();
    return;
  }
  const ContentSetting setting = ToSetting(request.permission());
  for (Profile* profile : OpenProfiles()) {
    HostContentSettingsMap* settings = HostContentSettingsMapFactory::GetForProfile(profile);
    if (!request.origin().empty()) {
      const GURL site(request.origin());
      settings->SetContentSettingDefaultScope(site, site, info->type(), setting);
    } else if (!profile->IsOffTheRecord()) {
      settings->SetDefaultContentSetting(info->type(), setting);
    }
  }
}

void ListPermissions(const engine::ListPermissions& request) {
  engine::FromEngine message;
  engine::Permissions* permissions = message.mutable_permissions();
  permissions->set_request(request.request());
  HostContentSettingsMap* settings =
      HostContentSettingsMapFactory::GetForProfile(ProfileManager::GetLastUsedProfile());
  for (const content_settings::WebsiteSettingsInfo* info :
       *content_settings::WebsiteSettingsRegistry::GetInstance()) {
    if (!permissions::IsRequestablePermissionType(info->type()) ||
        !content_settings::ContentSettingsRegistry::GetInstance()->Get(info->type())) {
      continue;
    }
    for (const ContentSettingPatternSource& given :
         settings->GetSettingsForOneType(info->type())) {
      const GURL site = given.primary_pattern.ToRepresentativeUrl();
      const engine::Permission permission = ToMessage(given.GetContentSetting());
      if (!site.is_valid() || permission == engine::PERMISSION_UNSPECIFIED) {
        continue;
      }
      engine::Permissions::Entry* entry = permissions->add_entries();
      entry->set_name(info->name());
      entry->set_origin(url::Origin::Create(site).Serialize());
      entry->set_permission(permission);
    }
  }
  HostConnection::Get().Send(message);
}

// Clears what the host names, tells it and is gone.
class Clearing : public Remover::Observer {
 public:
  static void Start(const engine::ClearData& request) {
    auto* clearing = new Clearing(request.request(), OpenProfiles());
    clearing->Run(request);
  }

  // content::BrowsingDataRemover::Observer:
  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    if (--waiting_ > 0) {
      return;
    }
    for (Profile* profile : profiles_) {
      profile->GetBrowsingDataRemover()->RemoveObserver(this);
    }
    engine::FromEngine message;
    message.mutable_data_cleared()->set_request(request_);
    HostConnection::Get().Send(message);
    delete this;
  }

 private:
  Clearing(uint32_t request, std::vector<Profile*> profiles)
      : request_(request), profiles_(std::move(profiles)), waiting_(profiles_.size()) {}

  static uint64_t Kinds(const engine::ClearData& request) {
    uint64_t kinds = 0;
    if (request.cookies()) {
      kinds |= Remover::DATA_TYPE_COOKIES | Remover::DATA_TYPE_DEVICE_BOUND_SESSIONS;
    }
    if (request.storage()) {
      kinds |= chrome_browsing_data_remover::DATA_TYPE_SITE_DATA & ~Remover::DATA_TYPE_COOKIES;
    }
    if (request.cache()) {
      kinds |= Remover::DATA_TYPE_CACHE;
    }
    if (request.history()) {
      kinds |= chrome_browsing_data_remover::DATA_TYPE_HISTORY;
    }
    if (request.permissions()) {
      kinds |= chrome_browsing_data_remover::DATA_TYPE_CONTENT_SETTINGS;
    }
    if (request.form_data()) {
      kinds |= chrome_browsing_data_remover::DATA_TYPE_FORM_DATA;
    }
    return kinds;
  }

  static std::unique_ptr<content::BrowsingDataFilterBuilder> Filter(const std::string& site) {
    auto filter = content::BrowsingDataFilterBuilder::Create(
        content::BrowsingDataFilterBuilder::Mode::kDelete);
    const std::string domain = net::registry_controlled_domains::GetDomainAndRegistry(
        site, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
    if (!domain.empty()) {
      filter->AddRegisterableDomain(domain);
    } else {
      filter->AddRegisterableDomain(site);
    }
    return filter;
  }

  void Run(const engine::ClearData& request) {
    const base::Time from = base::Time::FromMillisecondsSinceUnixEpoch(request.from());
    const base::Time to = base::Time::FromMillisecondsSinceUnixEpoch(request.to());
    const uint64_t kinds = Kinds(request);
    for (Profile* profile : profiles_) {
      Remover* remover = profile->GetBrowsingDataRemover();
      remover->AddObserver(this);
      if (request.site().empty()) {
        remover->RemoveAndReply(from, to, kinds, Remover::ORIGIN_TYPE_UNPROTECTED_WEB, this);
      } else {
        remover->RemoveWithFilterAndReply(
            from, to, kinds & chrome_browsing_data_remover::FILTERABLE_DATA_TYPES,
            Remover::ORIGIN_TYPE_UNPROTECTED_WEB, Filter(request.site()), this);
      }
    }
  }

  const uint32_t request_;
  const std::vector<Profile*> profiles_;
  size_t waiting_;
};

}  // namespace

void HandleProfileMessage(const engine::ToEngine& message) {
  switch (message.message_case()) {
    case engine::ToEngine::kSetPreference:
      SetPreference(message.set_preference());
      break;
    case engine::ToEngine::kSetPermission:
      SetPermission(message.set_permission());
      break;
    case engine::ToEngine::kListPermissions:
      ListPermissions(message.list_permissions());
      break;
    case engine::ToEngine::kClearData:
      Clearing::Start(message.clear_data());
      break;
    case engine::ToEngine::kStartDownload:
      Downloads::Start(message.start_download());
      break;
    case engine::ToEngine::kCommandDownload:
      for (Profile* profile : OpenProfiles()) {
        ProfileService::Ensure(*profile).downloads().Command(message.command_download());
      }
      break;
    case engine::ToEngine::kCommandExtension:
      ProfileService::Ensure(*ProfileManager::GetLastUsedProfile())
          .extensions()
          ->Command(message.command_extension());
      break;
    default:
      break;
  }
}

}  // namespace rikka
