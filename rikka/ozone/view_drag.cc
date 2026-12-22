#include "rikka/ozone/view_drag.h"

#include <utility>

#include "base/run_loop.h"
#include "rikka/channel/host_connection.h"
#include "rikka/ozone/input.h"
#include "rikka/ozone/transfer.h"
#include "rikka/ozone/view.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/platform_window/wm/wm_drop_handler.h"

namespace rikka {

ViewDrag::ViewDrag(View& view) : view_(view) {}

ViewDrag::~ViewDrag() {
  if (quit_) {
    std::move(quit_).Run();
  }
}

void ViewDrag::Handle(const engine::ToEngine& message, Packet& packet) {
  ui::WmDropHandler* drop = ui::GetWmDropHandler(*view_);
  switch (message.message_case()) {
    case engine::ToEngine::kDragEntered:
      Enter(message.drag_entered(), packet);
      break;
    case engine::ToEngine::kDragMoved:
      Move(message.drag_moved().position(), FromMessage(message.drag_moved().actions()),
           ToEventFlags(message.drag_moved().modifiers()));
      break;
    case engine::ToEngine::kDragLeft:
      if (drop) {
        drop->OnDragLeave();
      }
      break;
    case engine::ToEngine::kDragDropped:
      if (drop) {
        drop->OnDragDrop(ToEventFlags(message.drag_dropped().modifiers()));
      }
      break;
    case engine::ToEngine::kDragEnded:
      End(FromMessage(message.drag_ended().action()));
      break;
    default:
      break;
  }
}

void ViewDrag::Enter(const engine::DragEntered& entered, Packet& packet) {
  ui::WmDropHandler* drop = ui::GetWmDropHandler(*view_);
  if (!drop) {
    return;
  }
  const gfx::PointF position(entered.position().x() / view_->scale(),
                             entered.position().y() / view_->scale());
  const int operations = FromMessage(entered.actions());
  const int flags = ToEventFlags(entered.modifiers());
  auto alive = weak_factory_.GetWeakPtr();
  accepted_.reset();
  drop->OnDragEnter(position, operations, flags);
  if (alive) {
    drop->OnDragDataAvailable(ReadExchangeData(entered.data(), packet));
  }
  if (alive) {
    Move(entered.position(), operations, flags);
  }
}

void ViewDrag::Move(const engine::Point& position, int operations, int flags) {
  ui::WmDropHandler* drop = ui::GetWmDropHandler(*view_);
  if (!drop) {
    return;
  }
  auto alive = weak_factory_.GetWeakPtr();
  const int accepted = drop->OnDragMotion(
      gfx::PointF(position.x() / view_->scale(), position.y() / view_->scale()), operations, flags);
  if (!alive || accepted_ == accepted) {
    return;
  }
  accepted_ = accepted;
  engine::FromEngine message;
  message.mutable_drag_accepted()->set_view(view_->id());
  *message.mutable_drag_accepted()->mutable_action() = ToMessage(accepted);
  HostConnection::Get().Send(message);
}

bool ViewDrag::StartDrag(const ui::OSExchangeData& data,
                         int operations,
                         ui::mojom::DragEventSource source,
                         gfx::NativeCursor cursor,
                         bool can_grab_pointer,
                         base::OnceClosure drag_started_callback,
                         DragFinishedCallback drag_finished_callback,
                         LocationDelegate* location_delegate) {
  if (quit_) {
    return false;
  }
  engine::FromEngine message;
  engine::DragStarted* started = message.mutable_drag_started();
  started->set_view(view_->id());
  *started->mutable_actions() = ToMessage(operations);
  TransferWriter writer(*started->mutable_data());
  WriteExchangeData(data, writer);
  base::ScopedFD pixels;
  if (const gfx::ImageSkia image = data.provider().GetDragImage(); !image.isNull()) {
    pixels = WriteBitmap(image.GetRepresentation(view_->scale()).GetBitmap(),
                         *started->mutable_image());
    const gfx::Vector2d offset = data.provider().GetDragImageOffset();
    started->mutable_image_offset()->set_x(static_cast<float>(offset.x()) * view_->scale());
    started->mutable_image_offset()->set_y(static_cast<float>(offset.y()) * view_->scale());
  }
  if (pixels.is_valid()) {
    started->mutable_image()->set_fd(writer.file_count());
  } else {
    started->clear_image();
  }
  Packet packet(message);
  writer.AttachTo(packet);
  if (pixels.is_valid()) {
    packet.Attach(std::move(pixels));
  }
  HostConnection::Get().Send(std::move(packet));

  on_finished_ = std::move(drag_finished_callback);
  base::RunLoop loop(base::RunLoop::Type::kNestableTasksAllowed);
  quit_ = loop.QuitClosure();
  auto alive = weak_factory_.GetWeakPtr();
  std::move(drag_started_callback).Run();
  // The end of the drag may destroy the view.
  bool succeeded = false;
  succeeded_ = &succeeded;
  loop.Run();
  if (alive) {
    succeeded_ = nullptr;
  }
  return succeeded;
}

void ViewDrag::CancelDrag() {
  End(ui::DragDropTypes::DRAG_NONE);
}

void ViewDrag::UpdateDragImage(const gfx::ImageSkia& image, const gfx::Vector2d& offset) {}

void ViewDrag::End(int operation) {
  if (!quit_) {
    return;
  }
  base::OnceClosure quit = std::move(quit_);
  auto alive = weak_factory_.GetWeakPtr();
  if (operation != ui::DragDropTypes::DRAG_NONE) {
    *succeeded_ = true;
  }
  std::move(on_finished_).Run(static_cast<ui::mojom::DragOperation>(operation));
  if (alive) {
    // The session took the pointer away, so the page saw no button go up.
    view_->ReleaseButtons();
  }
  std::move(quit).Run();
}

}  // namespace rikka
