#include "rikka/channel/channel.h"

#include <fcntl.h>

#include <memory>
#include <utility>

#include "base/containers/circular_deque.h"
#include "base/files/file_descriptor_watcher_posix.h"
#include "base/functional/bind.h"
#include "base/message_loop/message_pump_type.h"
#include "base/no_destructor.h"
#include "base/task/bind_post_task.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_type.h"
#include "base/threading/thread.h"

namespace rikka {

namespace {

scoped_refptr<base::SingleThreadTaskRunner> TransportRunner() {
  static base::NoDestructor<base::Thread> thread("RikkaChannel");
  static const bool started = [] {
    base::Thread::Options options(base::MessagePumpType::IO, 0);
    options.thread_type = base::ThreadType::kPresentation;
    return thread->StartWithOptions(std::move(options));
  }();
  CHECK(started);
  return thread->task_runner();
}

}  // namespace

class Channel::Transport {
 public:
  Transport(base::ScopedFD socket, PacketCallback on_packet, base::OnceClosure on_closed)
      : socket_(std::move(socket)),
        on_packet_(std::move(on_packet)),
        on_closed_(std::move(on_closed)) {
    fcntl(socket_.get(), F_SETFL, fcntl(socket_.get(), F_GETFL) | O_NONBLOCK);
    readable_ = base::FileDescriptorWatcher::WatchReadable(
        socket_.get(), base::BindRepeating(&Transport::Read, base::Unretained(this)));
  }

  void Send(Packet packet) {
    if (!socket_.is_valid()) {
      return;
    }
    unsent_.push_back(std::move(packet));
    if (!writable_) {
      Write();
    }
  }

 private:
  void Read() {
    while (socket_.is_valid()) {
      Packet packet;
      switch (ReceivePacket(socket_.get(), packet)) {
        case TransferResult::kDone:
          on_packet_.Run(std::move(packet));
          break;
        case TransferResult::kWouldBlock:
          return;
        case TransferResult::kClosed:
          Close();
          return;
      }
    }
  }

  void Write() {
    while (!unsent_.empty()) {
      switch (SendPacket(socket_.get(), unsent_.front())) {
        case TransferResult::kDone:
          unsent_.pop_front();
          break;
        case TransferResult::kWouldBlock:
          if (!writable_) {
            writable_ = base::FileDescriptorWatcher::WatchWritable(
                socket_.get(), base::BindRepeating(&Transport::Write, base::Unretained(this)));
          }
          return;
        case TransferResult::kClosed:
          Close();
          return;
      }
    }
    writable_.reset();
  }

  void Close() {
    readable_.reset();
    writable_.reset();
    unsent_.clear();
    socket_.reset();
    std::move(on_closed_).Run();
  }

  base::ScopedFD socket_;
  PacketCallback on_packet_;
  base::OnceClosure on_closed_;
  base::circular_deque<Packet> unsent_;
  std::unique_ptr<base::FileDescriptorWatcher::Controller> readable_;
  std::unique_ptr<base::FileDescriptorWatcher::Controller> writable_;
};

Channel::Channel(base::ScopedFD socket, PacketCallback on_packet, base::OnceClosure on_closed)
    : on_packet_(std::move(on_packet)), on_closed_(std::move(on_closed)) {
  transport_ = base::SequenceBound<Transport>(
      TransportRunner(), std::move(socket),
      base::BindPostTaskToCurrentDefault(
          base::BindRepeating(&Channel::OnPacket, weak_factory_.GetWeakPtr())),
      base::BindPostTaskToCurrentDefault(
          base::BindOnce(&Channel::OnClosed, weak_factory_.GetWeakPtr())));
}

Channel::~Channel() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void Channel::Send(Packet packet) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  transport_.AsyncCall(&Transport::Send).WithArgs(std::move(packet));
}

void Channel::OnPacket(Packet packet) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  on_packet_.Run(std::move(packet));
}

void Channel::OnClosed() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::move(on_closed_).Run();
}

}  // namespace rikka
