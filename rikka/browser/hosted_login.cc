#include "rikka/browser/hosted_login.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/auth.h"
#include "url/scheme_host_port.h"
#include "url/url_constants.h"

namespace rikka {

HostedLogin::HostedLogin(const net::AuthChallengeInfo& challenge,
                         content::WebContents* contents,
                         content::LoginDelegate::LoginAuthRequiredCallback callback)
    : LoginHandler(challenge, contents, std::move(callback)) {}

HostedLogin::~HostedLogin() = default;

bool HostedLogin::BuildViewImpl(const std::u16string& authority,
                                const std::u16string& explanation,
                                LoginModelData* login_model_data) {
  engine::Request question;
  engine::SignInRequest* sign_in = question.mutable_sign_in();
  sign_in->set_origin(auth_info().challenger.Serialize());
  sign_in->set_realm(auth_info().realm);
  sign_in->set_proxy(auth_info().is_proxy);
  sign_in->set_insecure(auth_info().challenger.scheme() == url::kHttpScheme);
  request_ = HostRequest(web_contents(), std::move(question),
                         base::BindOnce(&HostedLogin::OnAnswer, base::Unretained(this)));
  return true;
}

void HostedLogin::CloseDialog() {
  request_ = HostRequest();
}

void HostedLogin::OnAnswer(const engine::Answer& answer) {
  // Either call may destroy this.
  if (answer.has_sign_in()) {
    SetAuth(base::UTF8ToUTF16(answer.sign_in().username()),
            base::UTF8ToUTF16(answer.sign_in().password()));
  } else {
    CancelAuth(/*notify_others=*/true);
  }
}

}  // namespace rikka
