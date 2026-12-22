#include "rikka/browser/hosted_permission_prompt.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "components/content_settings/core/browser/website_settings_info.h"
#include "components/content_settings/core/browser/website_settings_registry.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_uma_constants.h"
#include "components/permissions/request_type.h"
#include "components/permissions/resolvers/permission_prompt_options.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace rikka {

HostedPermissionPrompt::HostedPermissionPrompt(content::WebContents* contents, Delegate* delegate)
    : delegate_(delegate) {
  engine::Request question;
  engine::PermissionRequest* permission = question.mutable_permission();
  permission->set_origin(url::Origin::Create(delegate->GetRequestingOrigin()).Serialize());
  permission->set_embedding_origin(url::Origin::Create(delegate->GetEmbeddingOrigin()).Serialize());
  for (const std::unique_ptr<permissions::PermissionRequest>& request : delegate->Requests()) {
    engine::PermissionRequest::Permission* wanted = permission->add_permissions();
    if (const std::optional<ContentSettingsType> type =
            permissions::RequestTypeToContentSettingsType(request->request_type())) {
      const content_settings::WebsiteSettingsInfo* info =
          content_settings::WebsiteSettingsRegistry::GetInstance()->Get(*type);
      wanted->set_name(info ? info->name() : std::string());
    }
    wanted->set_description(base::UTF16ToUTF8(request->GetMessageTextFragment()));
  }
  request_ = HostRequest(contents, std::move(question),
                         base::BindOnce(&HostedPermissionPrompt::OnAnswer, base::Unretained(this)));
}

HostedPermissionPrompt::~HostedPermissionPrompt() = default;

void HostedPermissionPrompt::OnAnswer(const engine::Answer& answer) {
  // A site that wants the exact position gets it with the person's consent.
  PromptOptions options = std::monostate();
  if (delegate_->GetGeolocationPromptType()) {
    options = GeolocationPromptOptions{.selected_accuracy =
                                           delegate_->GetInitialGeolocationAccuracySelection()};
  }
  // Each call destroys this.
  switch (answer.permission().decision()) {
    case engine::PermissionAnswer::DECISION_ALLOW:
      delegate_->Accept(options);
      break;
    case engine::PermissionAnswer::DECISION_ALLOW_ONCE:
      delegate_->AcceptThisTime(options);
      break;
    case engine::PermissionAnswer::DECISION_BLOCK:
      delegate_->Deny(options);
      break;
    default:
      delegate_->Dismiss(options);
      break;
  }
}

bool HostedPermissionPrompt::UpdateAnchor() {
  return true;
}

permissions::PermissionPrompt::TabSwitchingBehavior
HostedPermissionPrompt::GetTabSwitchingBehavior() {
  return TabSwitchingBehavior::kKeepPromptAlive;
}

permissions::PermissionPromptDisposition HostedPermissionPrompt::GetPromptDisposition() const {
  return permissions::PermissionPromptDisposition::ANCHORED_BUBBLE;
}

bool HostedPermissionPrompt::IsAskPrompt() const {
  return true;
}

std::optional<gfx::Rect> HostedPermissionPrompt::GetViewBoundsInScreen() const {
  return std::nullopt;
}

std::vector<permissions::ElementAnchoredBubbleVariant> HostedPermissionPrompt::GetPromptVariants()
    const {
  return {};
}

std::optional<permissions::feature_params::PermissionElementPromptPosition>
HostedPermissionPrompt::GetPromptPosition() const {
  return std::nullopt;
}

}  // namespace rikka
