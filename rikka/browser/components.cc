#include "rikka/browser/components.h"

#include "chrome/browser/component_updater/chrome_origin_trials_component_installer.h"
#include "chrome/browser/component_updater/crl_set_component_installer.h"
#include "chrome/browser/component_updater/file_type_policies_component_installer.h"
#include "chrome/browser/component_updater/hyphenation_component_installer.h"
#include "chrome/browser/component_updater/pki_metadata_component_installer.h"
#include "chrome/browser/component_updater/widevine_cdm_component_installer.h"

namespace rikka {

void RegisterComponents(component_updater::ComponentUpdateService* updater) {
  component_updater::RegisterWidevineCdmComponent(updater);
  component_updater::RegisterCRLSetComponent(updater);
  component_updater::MaybeRegisterPKIMetadataComponent(updater);
  component_updater::RegisterFileTypePoliciesComponent(updater);
  component_updater::RegisterOriginTrialsComponent(updater);
  component_updater::RegisterHyphenationComponent(updater);
}

}  // namespace rikka
