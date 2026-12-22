#include "rikka/browser/profile_messages.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/browsing_data/chrome_browsing_data_remover_constants.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/predictors/loading_predictor.h"
#include "chrome/browser/predictors/loading_predictor_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/content_settings/core/browser/content_settings_info.h"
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
#include "rikka/browser/appearance.h"
#include "rikka/browser/profile_service.h"
#include "rikka/channel/host_connection.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace rikka {

namespace {

using Remover = content::BrowsingDataRemover;

// The profile of the folder, or the incognito one beside it, which is null unless a window needs it.
Profile* ProfileOf(bool incognito) {
  Profile* profile = ProfileManager::GetLastUsedProfile();
  return incognito ? profile->GetPrimaryOTRProfile(/*create_if_needed=*/false) : profile;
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
  const content_settings::ContentSettingsInfo* values =
      info ? content_settings::ContentSettingsRegistry::GetInstance()->Get(info->type()) : nullptr;
  const ContentSetting setting = ToSetting(request.permission());
  const bool valid =
      values && (setting == CONTENT_SETTING_DEFAULT ||
                 (request.origin().empty() ? values->IsDefaultSettingValid(setting)
                                           : values->IsSettingValid(setting)));
  if (!valid) {
    LOG(ERROR) << "unusable permission " << request.name();
    return;
  }
  Profile* profile = ProfileOf(request.incognito());
  if (!profile) {
    return;
  }
  HostContentSettingsMap* settings = HostContentSettingsMapFactory::GetForProfile(profile);
  if (request.origin().empty()) {
    settings->SetDefaultContentSetting(info->type(), setting);
    return;
  }
  const GURL site(request.origin());
  settings->SetContentSettingDefaultScope(site, site, info->type(), setting);
}

void ListPermissions(const engine::ListPermissions& request) {
  engine::FromEngine message;
  engine::Permissions* permissions = message.mutable_permissions();
  permissions->set_request(request.request());
  Profile* profile = ProfileOf(request.incognito());
  if (!profile) {
    HostConnection::Get().Send(message);
    return;
  }
  HostContentSettingsMap* settings = HostContentSettingsMapFactory::GetForProfile(profile);
  for (const content_settings::WebsiteSettingsInfo* info :
       *content_settings::WebsiteSettingsRegistry::GetInstance()) {
    const bool asked = permissions::IsRequestablePermissionType(info->type()) ||
                       info->type() == ContentSettingsType::POPUPS;
    if (!asked || !content_settings::ContentSettingsRegistry::GetInstance()->Get(info->type())) {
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

void Preconnect(const engine::Preconnect& request) {
  Profile* profile = ProfileOf(request.incognito());
  predictors::LoadingPredictor* predictor =
      profile ? predictors::LoadingPredictorFactory::GetForProfile(profile) : nullptr;
  if (predictor) {
    predictor->PrepareForPageLoad(/*initiator_origin=*/std::nullopt, GURL(request.url()),
                                  predictors::HintOrigin::OMNIBOX,
                                  base::UnguessableToken::Null(), /*preconnectable=*/true);
  }
}

// Clears what the host names, tells it and is gone.
class Clearing : public Remover::Observer {
 public:
  static void Start(const engine::ClearData& request) {
    if (Profile* profile = ProfileOf(request.incognito())) {
      (new Clearing(request.request(), *profile->GetBrowsingDataRemover()))->Run(request);
    } else {
      SendCleared(request.request());
    }
  }

  // content::BrowsingDataRemover::Observer:
  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    SendCleared(request_);
    delete this;
  }

 private:
  Clearing(uint32_t request, Remover& remover) : request_(request) { remover_.Observe(&remover); }

  static void SendCleared(uint32_t request) {
    engine::FromEngine message;
    message.mutable_data_cleared()->set_request(request);
    HostConnection::Get().Send(message);
  }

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
    Remover& remover = *remover_.GetSource();
    if (request.site().empty()) {
      remover.RemoveAndReply(from, to, kinds, Remover::ORIGIN_TYPE_UNPROTECTED_WEB, this);
    } else {
      remover.RemoveWithFilterAndReply(
          from, to, kinds & chrome_browsing_data_remover::FILTERABLE_DATA_TYPES,
          Remover::ORIGIN_TYPE_UNPROTECTED_WEB, Filter(request.site()), this);
    }
  }

  const uint32_t request_;
  base::ScopedObservation<Remover, Remover::Observer> remover_{this};
};

}  // namespace

void HandleProfileMessage(const engine::ToEngine& message) {
  switch (message.message_case()) {
    case engine::ToEngine::kSetPreference:
      SetPreference(message.set_preference());
      break;
    case engine::ToEngine::kSetAppearance:
      Appearance::Get().SetDark(message.set_appearance().dark());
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
    case engine::ToEngine::kPreconnect:
      Preconnect(message.preconnect());
      break;
    case engine::ToEngine::kStartDownload:
      Downloads::Start(message.start_download());
      break;
    case engine::ToEngine::kCommandDownload:
      for (bool incognito : {false, true}) {
        if (Profile* profile = ProfileOf(incognito)) {
          ProfileService::Ensure(*profile).downloads().Command(message.command_download());
        }
      }
      break;
    case engine::ToEngine::kCommandExtension:
      ProfileService::Ensure(*ProfileOf(/*incognito=*/false)).extensions()->Command(message.command_extension());
      break;
    default:
      break;
  }
}

}  // namespace rikka
