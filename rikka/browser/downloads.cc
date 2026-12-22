#include "rikka/browser/downloads.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_item_utils.h"
#include "rikka/browser/tab_page.h"
#include "rikka/channel/host_connection.h"
#include "url/gurl.h"

namespace rikka {

namespace {

engine::DownloadChanged::State StateOf(const download::DownloadItem& item) {
  using Changed = engine::DownloadChanged;
  switch (item.GetState()) {
    case download::DownloadItem::IN_PROGRESS:
      return item.IsPaused() ? Changed::STATE_PAUSED : Changed::STATE_RUNNING;
    case download::DownloadItem::COMPLETE:
      return Changed::STATE_FINISHED;
    case download::DownloadItem::CANCELLED:
      return Changed::STATE_CANCELLED;
    default:
      return Changed::STATE_FAILED;
  }
}

}  // namespace

Downloads::Downloads(content::DownloadManager& manager) {
  manager_observation_.Observe(&manager);
}

Downloads::~Downloads() = default;

void Downloads::Command(const engine::CommandDownload& request) {
  using Download = engine::CommandDownload;
  content::DownloadManager* manager = manager_observation_.GetSource();
  if (!manager) {
    return;
  }
  std::vector<raw_ptr<download::DownloadItem, VectorExperimental>> items;
  manager->GetAllDownloads(&items);
  auto found = std::ranges::find(items, request.download(), &download::DownloadItem::GetGuid);
  if (found == items.end()) {
    return;
  }
  download::DownloadItem* item = *found;
  switch (request.command()) {
    case Download::COMMAND_PAUSE:
      item->Pause();
      break;
    case Download::COMMAND_RESUME:
      item->Resume(/*user_resume=*/true);
      break;
    case Download::COMMAND_CANCEL:
      item->Cancel(/*user_cancel=*/true);
      break;
    case Download::COMMAND_REMOVE:
      item->Remove();
      break;
    case Download::COMMAND_KEEP:
      if (item->IsInsecure()) {
        item->ValidateInsecureDownload();
      } else if (item->IsDangerous()) {
        item->ValidateDangerousDownload();
      }
      break;
    default:
      break;
  }
}

void Downloads::OnDownloadCreated(content::DownloadManager* manager, download::DownloadItem* item) {
  // The host keeps its own list of what is over.
  if (item->GetState() == download::DownloadItem::IN_PROGRESS) {
    item_observations_.AddObservation(item);
    OnDownloadUpdated(item);
  }
}

void Downloads::ManagerGoingDown(content::DownloadManager* manager) {
  item_observations_.RemoveAllObservations();
  manager_observation_.Reset();
}

void Downloads::OnDownloadUpdated(download::DownloadItem* item) {
  engine::FromEngine message;
  engine::DownloadChanged* changed = message.mutable_download_changed();
  changed->set_download(item->GetGuid());
  if (const TabPage* page = TabPage::Showing(content::DownloadItemUtils::GetWebContents(item))) {
    changed->set_tab(page->id());
  }
  changed->set_state(StateOf(*item));
  changed->set_url(item->GetURL().spec());
  changed->set_path(item->GetTargetFilePath().value());
  changed->set_mime_type(item->GetMimeType());
  changed->set_received(static_cast<uint64_t>(item->GetReceivedBytes()));
  changed->set_total(static_cast<uint64_t>(item->GetTotalBytes()));
  changed->set_dangerous(item->IsDangerous() || item->IsInsecure());
  changed->set_incognito(
      content::DownloadItemUtils::GetBrowserContext(item)->IsOffTheRecord());
  HostConnection::Get().Send(message);
}

void Downloads::OnDownloadRemoved(download::DownloadItem* item) {
  engine::FromEngine message;
  message.mutable_download_removed()->set_download(item->GetGuid());
  HostConnection::Get().Send(message);
}

void Downloads::OnDownloadDestroyed(download::DownloadItem* item) {
  item_observations_.RemoveObservation(item);
}

}  // namespace rikka
