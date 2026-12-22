#include "rikka/browser/host_requests.h"

#include <map>
#include <utility>

#include "base/no_destructor.h"
#include "rikka/browser/tab_page.h"
#include "rikka/channel/host_connection.h"

namespace rikka {

namespace {

std::map<uint32_t, HostRequest::AnswerCallback>& Waiting() {
  static base::NoDestructor<std::map<uint32_t, HostRequest::AnswerCallback>> waiting;
  return *waiting;
}

uint32_t g_last_request = 0;

}  // namespace

HostRequest::HostRequest() = default;

HostRequest::HostRequest(content::WebContents* contents,
                         engine::Request question,
                         AnswerCallback callback)
    : id_(++g_last_request) {
  Waiting().emplace(id_, std::move(callback));
  question.set_request(id_);
  if (const TabPage* page = TabPage::Showing(contents)) {
    question.set_tab(page->id());
  }
  engine::FromEngine message;
  *message.mutable_request() = std::move(question);
  HostConnection::Get().Send(message);
}

HostRequest::HostRequest(HostRequest&& other) : id_(std::exchange(other.id_, 0)) {}

HostRequest& HostRequest::operator=(HostRequest&& other) {
  Withdraw();
  id_ = std::exchange(other.id_, 0);
  return *this;
}

HostRequest::~HostRequest() {
  Withdraw();
}

void HostRequest::Deliver(const engine::Answer& answer) {
  // The request may have been withdrawn while the answer was on its way.
  auto waiting = Waiting().find(answer.request());
  if (waiting != Waiting().end()) {
    AnswerCallback callback = std::move(waiting->second);
    Waiting().erase(waiting);
    std::move(callback).Run(answer);
  }
}

void HostRequest::Withdraw() {
  if (id_ && Waiting().erase(id_)) {
    engine::FromEngine message;
    message.mutable_request_withdrawn()->set_request(id_);
    HostConnection::Get().Send(message);
  }
  id_ = 0;
}

}  // namespace rikka
