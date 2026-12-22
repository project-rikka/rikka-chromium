#ifndef RIKKA_OZONE_CLIPBOARD_H_
#define RIKKA_OZONE_CLIPBOARD_H_

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "rikka/channel/packet.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/ozone/public/platform_clipboard.h"

namespace rikka {

// The clipboard of the session and the selection that follows marked text, both through the host.
class Clipboard : public ui::PlatformClipboard {
 public:
  Clipboard();
  Clipboard(const Clipboard&) = delete;
  Clipboard& operator=(const Clipboard&) = delete;
  ~Clipboard() override;

  void Handle(const engine::ToEngine& message, Packet& packet);

  // ui::PlatformClipboard:
  void OfferClipboardData(ui::ClipboardBuffer buffer, const DataMap& data_map) override;
  void RequestClipboardData(ui::ClipboardBuffer buffer,
                            const std::string& mime_type,
                            RequestDataClosure callback) override;
  void GetAvailableMimeTypes(ui::ClipboardBuffer buffer, GetMimeTypesClosure callback) override;
  void IsSelectionOwner(ui::ClipboardBuffer buffer, IsSelectionOwnerClosure callback) override;
  void SetClipboardDataChangedCallback(ClipboardDataChangedCallback callback) override;
  bool IsSelectionBufferAvailable() const override;

 private:
  struct Selection {
    Selection();
    ~Selection();

    // What the engine itself offers; empty while another client owns the selection.
    DataMap own;
    std::vector<std::string> offered;
    // The type under which another client offers text, which Chromium asks for as plain text alone.
    std::string text;
  };

  void OnOffered(const engine::SelectionOffered& offer);
  void OnData(const engine::SelectionData& data, Packet& packet);

  std::map<ui::ClipboardBuffer, Selection> selections_;
  std::map<uint32_t, RequestDataClosure> wanted_;
  uint32_t last_request_ = 0;
  ClipboardDataChangedCallback on_changed_;
};

}  // namespace rikka

#endif  // RIKKA_OZONE_CLIPBOARD_H_
