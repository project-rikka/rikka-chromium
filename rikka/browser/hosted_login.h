#ifndef RIKKA_BROWSER_HOSTED_LOGIN_H_
#define RIKKA_BROWSER_HOSTED_LOGIN_H_

#include <string>

#include "chrome/browser/ui/login/login_handler.h"
#include "rikka/browser/host_requests.h"

namespace rikka {

// Has the host ask for the name and password that a server or proxy demands.
class HostedLogin : public LoginHandler {
 public:
  HostedLogin(const net::AuthChallengeInfo& challenge,
              content::WebContents* contents,
              content::LoginDelegate::LoginAuthRequiredCallback callback);
  HostedLogin(const HostedLogin&) = delete;
  HostedLogin& operator=(const HostedLogin&) = delete;
  ~HostedLogin() override;

 protected:
  // LoginHandler:
  bool BuildViewImpl(const std::u16string& authority,
                     const std::u16string& explanation,
                     LoginModelData* login_model_data) override;
  void CloseDialog() override;

 private:
  void OnAnswer(const engine::Answer& answer);

  HostRequest request_;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOSTED_LOGIN_H_
