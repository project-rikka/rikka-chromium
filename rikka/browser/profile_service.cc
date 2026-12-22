#include "rikka/browser/profile_service.h"

#include <map>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"

namespace rikka {

namespace {

std::map<raw_ptr<Profile>, std::unique_ptr<ProfileService>>& Services() {
  static base::NoDestructor<std::map<raw_ptr<Profile>, std::unique_ptr<ProfileService>>> services;
  return *services;
}

}  // namespace

ProfileService& ProfileService::Ensure(Profile& profile) {
  std::unique_ptr<ProfileService>& service = Services()[&profile];
  if (!service) {
    service = std::make_unique<ProfileService>(profile);
  }
  return *service;
}

ProfileService::ProfileService(Profile& profile)
    : downloads_(*profile.GetDownloadManager()) {
  if (profile.IsOffTheRecord()) {
    FollowDownloadPrompt(profile);
  } else {
    extensions_.emplace(profile);
  }
  observation_.Observe(&profile);
}

ProfileService::~ProfileService() = default;

void ProfileService::FollowDownloadPrompt(Profile& profile) {
  const char* const name = prefs::kPromptForDownload;
  PrefService* original = profile.GetOriginalProfile()->GetPrefs();
  auto follow = base::BindRepeating(
      [](PrefService* from, PrefService* to, const char* name) {
        to->SetBoolean(name, from->GetBoolean(name));
      },
      original, profile.GetPrefs(), name);
  follow.Run();
  original_preferences_.Init(original);
  original_preferences_.Add(name, std::move(follow));
}

void ProfileService::OnProfileWillBeDestroyed(Profile* profile) {
  Services().erase(profile);
}

}  // namespace rikka
