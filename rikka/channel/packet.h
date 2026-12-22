#ifndef RIKKA_CHANNEL_PACKET_H_
#define RIKKA_CHANNEL_PACKET_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/files/scoped_file.h"
#include "third_party/protobuf/src/google/protobuf/message_lite.h"

namespace rikka {

// One message of a socket and the file descriptors that travel with it.
struct Packet {
  Packet();
  explicit Packet(const google::protobuf::MessageLite& message);
  Packet(Packet&&);
  Packet& operator=(Packet&&);
  ~Packet();

  // Adds a descriptor and returns the index by which the message names it.
  uint32_t Attach(base::ScopedFD descriptor);

  // Takes the descriptor with the index, which is invalid if there is none.
  base::ScopedFD Take(uint32_t index);

  std::string body;
  std::vector<base::ScopedFD> descriptors;
};

enum class TransferResult {
  kDone,
  kWouldBlock,
  kClosed,
};

// Both leave the socket as it is when they would block.
TransferResult SendPacket(int socket, const Packet& packet);
TransferResult ReceivePacket(int socket, Packet& packet);

struct SocketPair {
  base::ScopedFD ours;
  base::ScopedFD theirs;
};
std::optional<SocketPair> CreateSocketPair();

}  // namespace rikka

#endif  // RIKKA_CHANNEL_PACKET_H_
