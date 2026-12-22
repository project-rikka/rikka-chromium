#ifndef RIKKA_BROWSER_DOWNLOADS_H_
#define RIKKA_BROWSER_DOWNLOADS_H_

#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "rikka/protocol/engine.pb.h"

namespace rikka {

// Tells the host how the downloads of a profile go.
class Downloads : public content::DownloadManager::Observer, public download::DownloadItem::Observer {
 public:
  explicit Downloads(content::DownloadManager& manager);
  Downloads(const Downloads&) = delete;
  Downloads& operator=(const Downloads&) = delete;
  ~Downloads() override;

  // Downloads the address as if the page of the tab linked to it.
  static void Start(const engine::StartDownload& request);

  void Command(const engine::CommandDownload& request);

  // content::DownloadManager::Observer:
  void OnDownloadCreated(content::DownloadManager* manager, download::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

  // download::DownloadItem::Observer:
  void OnDownloadUpdated(download::DownloadItem* item) override;
  void OnDownloadRemoved(download::DownloadItem* item) override;
  void OnDownloadDestroyed(download::DownloadItem* item) override;

 private:
  base::ScopedObservation<content::DownloadManager, content::DownloadManager::Observer>
      manager_observation_{this};
  base::ScopedMultiSourceObservation<download::DownloadItem, download::DownloadItem::Observer>
      item_observations_{this};
};

}  // namespace rikka

#endif  // RIKKA_BROWSER_DOWNLOADS_H_
