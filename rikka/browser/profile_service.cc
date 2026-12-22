#include "rikka/browser/profile_service.h"

#include <map>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"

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
  if (!profile.IsOffTheRecord()) {
    extensions_.emplace(profile);
  }
  observation_.Observe(&profile);
}

ProfileService::~ProfileService() = default;

void ProfileService::OnProfileWillBeDestroyed(Profile* profile) {
  Services().erase(profile);
}

}  // namespace rikka
