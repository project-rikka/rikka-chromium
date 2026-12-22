#ifndef RIKKA_BROWSER_HOST_REQUESTS_H_
#define RIKKA_BROWSER_HOST_REQUESTS_H_

#include <cstdint>

#include "base/functional/callback.h"
#include "rikka/protocol/engine.pb.h"

namespace content {
class WebContents;
}  // namespace content

namespace rikka {

// A question to the host, which waits for its answer as long as this lives and withdraws it after.
class HostRequest {
 public:
  using AnswerCallback = base::OnceCallback<void(const engine::Answer&)>;

  HostRequest();
  // Asks about the page. The callback may destroy the request.
  HostRequest(content::WebContents* contents, engine::Request question, AnswerCallback callback);
  HostRequest(HostRequest&& other);
  HostRequest& operator=(HostRequest&& other);
  ~HostRequest();

  // Hands an answer of the host to the request that waits for it.
  static void Deliver(const engine::Answer& answer);

 private:
  void Withdraw();

  // Zero for a request that waits for nothing.
  uint32_t id_ = 0;
  int32_t tab_ = 0;
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_HOST_REQUESTS_H_
