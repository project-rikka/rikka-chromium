#ifndef RIKKA_BROWSER_EXTENSION_LIST_H_
#define RIKKA_BROWSER_EXTENSION_LIST_H_

#include <map>
#include <memory>
#include <string>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/extensions/extension_enable_flow_delegate.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "rikka/protocol/engine.pb.h"

class ExtensionEnableFlow;
class Profile;

namespace gfx {
class Image;
}  // namespace gfx

namespace rikka {

// Tells the host which extensions the profile has.
class ExtensionList : public extensions::ExtensionRegistryObserver, public ExtensionEnableFlowDelegate {
 public:
  explicit ExtensionList(Profile& profile);
  ExtensionList(const ExtensionList&) = delete;
  ExtensionList& operator=(const ExtensionList&) = delete;
  ~ExtensionList() override;

  void Command(const engine::CommandExtension& request);

  // extensions::ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* context,
                         const extensions::Extension* extension) override;
  void OnExtensionUnloaded(content::BrowserContext* context,
                           const extensions::Extension* extension,
                           extensions::UnloadedExtensionReason reason) override;
  void OnExtensionInstalled(content::BrowserContext* context,
                            const extensions::Extension* extension,
                            bool is_update) override;
  void OnExtensionUninstalled(content::BrowserContext* context,
                              const extensions::Extension* extension,
                              extensions::UninstallReason reason) override;
  void OnShutdown(extensions::ExtensionRegistry* registry) override;

  // ExtensionEnableFlowDelegate:
  void ExtensionEnableFlowFinished() override;
  void ExtensionEnableFlowAborted(bool user_initiated) override;

 private:
  void Update();
  void Send();
  void LoadIcon(const extensions::Extension& extension);
  void OnIconLoaded(const std::string& key, const gfx::Image& icon);

  const raw_ref<Profile> profile_;
  // PNGs by id and version; empty while they load.
  std::map<std::string, std::string> icons_;
  std::unique_ptr<ExtensionEnableFlow> enabling_;
  base::ScopedObservation<extensions::ExtensionRegistry, extensions::ExtensionRegistryObserver>
      observation_{this};
  base::WeakPtrFactory<ExtensionList> icon_factory_{this};
  // Its pointers belong to an update that is on its way.
  base::WeakPtrFactory<ExtensionList> update_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_EXTENSION_LIST_H_
