#ifndef RIKKA_BROWSER_HOSTED_PERMISSION_PROMPT_H_
#define RIKKA_BROWSER_HOSTED_PERMISSION_PROMPT_H_

#include <optional>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "components/permissions/permission_prompt.h"
#include "rikka/browser/host_requests.h"

namespace rikka {

// Has the host ask whether a page may do something.
class HostedPermissionPrompt : public permissions::PermissionPrompt {
 public:
  HostedPermissionPrompt(content::WebContents* contents, Delegate* delegate);
  HostedPermissionPrompt(const HostedPermissionPrompt&) = delete;
  HostedPermissionPrompt& operator=(const HostedPermissionPrompt&) = delete;
  ~HostedPermissionPrompt() override;

  // permissions::PermissionPrompt:
  bool UpdateAnchor() override;
  TabSwitchingBehavior GetTabSwitchingBehavior() override;
  permissions::PermissionPromptDisposition GetPromptDisposition() const override;
  bool IsAskPrompt() const override;
  std::optional<gfx::Rect> GetViewBoundsInScreen() const override;
  std::vector<permissions::ElementAnchoredBubbleVariant> GetPromptVariants() const override;
  std::optional<permissions::feature_params::PermissionElementPromptPosition> GetPromptPosition()
      const override;

 private:
  void OnAnswer(const engine::Answer& answer);

  const raw_ptr<Delegate> delegate_;
  HostRequest request_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_PERMISSION_PROMPT_H_
