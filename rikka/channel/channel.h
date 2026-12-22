#ifndef RIKKA_CHANNEL_CHANNEL_H_
#define RIKKA_CHANNEL_CHANNEL_H_

#include "base/files/scoped_file.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/threading/sequence_bound.h"
#include "rikka/channel/packet.h"

namespace rikka {

// Sends and receives packets over a socket. The socket is served by one thread that all channels of the process
// share, so a busy owner never holds up the peer and a slow peer never blocks the owner.
class Channel {
 public:
  using PacketCallback = base::RepeatingCallback<void(Packet)>;

  // Both callbacks run on the sequence that creates the channel, and never after its destruction.
  Channel(base::ScopedFD socket, PacketCallback on_packet, base::OnceClosure on_closed);
  Channel(const Channel&) = delete;
  Channel& operator=(const Channel&) = delete;
  ~Channel();

  void Send(Packet packet);

 private:
  class Transport;

  void OnPacket(Packet packet);
  void OnClosed();

  PacketCallback on_packet_;
  base::OnceClosure on_closed_;
  base::SequenceBound<Transport> transport_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<Channel> weak_factory_{this};
};

}  // namespace rikka

#endif  // RIKKA_CHANNEL_CHANNEL_H_
