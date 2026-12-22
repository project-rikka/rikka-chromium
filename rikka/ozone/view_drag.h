#ifndef RIKKA_OZONE_VIEW_DRAG_H_
#define RIKKA_OZONE_VIEW_DRAG_H_

#include <optional>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "rikka/channel/packet.h"
#include "rikka/protocol/engine.pb.h"
#include "ui/base/cursor/cursor.h"
#include "ui/platform_window/wm/wm_drag_handler.h"

namespace rikka {

class View;

// Drags that begin in a view, and those that come over it.
class ViewDrag final : public ui::WmDragHandler {
 public:
  explicit ViewDrag(View& view);
  ViewDrag(const ViewDrag&) = delete;
  ViewDrag& operator=(const ViewDrag&) = delete;
  ~ViewDrag();

  void Handle(const engine::ToEngine& message, Packet& packet);

  // ui::WmDragHandler:
  bool StartDrag(const ui::OSExchangeData& data,
                 int operations,
                 ui::mojom::DragEventSource source,
                 gfx::NativeCursor cursor,
                 bool can_grab_pointer,
                 base::OnceClosure drag_started_callback,
                 DragFinishedCallback drag_finished_callback,
                 LocationDelegate* location_delegate) override;
  void CancelDrag() override;
  void UpdateDragImage(const gfx::ImageSkia& image, const gfx::Vector2d& offset) override;

 private:
  void Enter(const engine::DragEntered& entered, Packet& packet);
  void Move(const engine::Point& position, int operations, int flags);
  void End(int operation);

  const raw_ref<View> view_;
  std::optional<int> accepted_;
  // Both are set while a drag of the engine goes on.
  DragFinishedCallback on_finished_;
  base::OnceClosure quit_;
  // Where StartDrag() learns whether something took the data.
  raw_ptr<bool> succeeded_ = nullptr;
  base::WeakPtrFactory<ViewDrag> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_OZONE_VIEW_DRAG_H_
