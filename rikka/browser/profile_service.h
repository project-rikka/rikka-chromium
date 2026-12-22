#ifndef RIKKA_BROWSER_PROFILE_SERVICE_H_
#define RIKKA_BROWSER_PROFILE_SERVICE_H_

#include <optional>

#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "rikka/browser/downloads.h"
#include "rikka/browser/extension_list.h"

namespace rikka {

// What the host learns about a profile, for as long as the profile lasts.
class ProfileService : public ProfileObserver {
 public:
  static ProfileService& Ensure(Profile& profile);

  explicit ProfileService(Profile& profile);
  ProfileService(const ProfileService&) = delete;
  ProfileService& operator=(const ProfileService&) = delete;
  ~ProfileService() override;

  Downloads& downloads() { return downloads_; }
  // Null for an incognito profile, which uses the extensions of the other.
  ExtensionList* extensions() { return extensions_ ? &*extensions_ : nullptr; }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

 private:
  // Whether incognito asks where to save is the host's choice, which it makes for the other profile.
  void FollowDownloadPrompt(Profile& profile);

  Downloads downloads_;
  PrefChangeRegistrar original_preferences_;
  std::optional<ExtensionList> extensions_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_PROFILE_SERVICE_H_
