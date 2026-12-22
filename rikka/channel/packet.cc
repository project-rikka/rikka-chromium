#include "rikka/channel/packet.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cstring>
#include <utility>

#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"

namespace rikka {

namespace {

constexpr size_t kMaxInlineBody = 64 * 1024;
constexpr size_t kMaxMemoryBody = 256 * 1024 * 1024;
constexpr size_t kMaxDescriptors = 16;

constexpr uint8_t kInline = 0;
constexpr uint8_t kInMemory = 1;

base::ScopedFD WriteToMemory(const std::string& body) {
  base::ScopedFD memory(memfd_create("rikka-packet", MFD_CLOEXEC | MFD_ALLOW_SEALING));
  if (!memory.is_valid() ||
      !base::WriteFileDescriptor(memory.get(), base::as_byte_span(body))) {
    return base::ScopedFD();
  }
  fcntl(memory.get(), F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
  return memory;
}

bool ReadFromMemory(int memory, std::string& body) {
  struct stat status;
  if (fstat(memory, &status) != 0 || status.st_size < 0 ||
      static_cast<size_t>(status.st_size) > kMaxMemoryBody) {
    return false;
  }
  body.resize(static_cast<size_t>(status.st_size));
  size_t done = 0;
  while (done < body.size()) {
    auto rest = base::span(body).subspan(done);
    ssize_t count =
        HANDLE_EINTR(pread(memory, rest.data(), rest.size(), static_cast<off_t>(done)));
    if (count <= 0) {
      return false;
    }
    done += static_cast<size_t>(count);
  }
  return true;
}

TransferResult ResultOfErrno() {
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS
             ? TransferResult::kWouldBlock
             : TransferResult::kClosed;
}

}  // namespace

Packet::Packet() = default;

Packet::Packet(const google::protobuf::MessageLite& message)
    : body(message.SerializeAsString()) {}

Packet::Packet(Packet&&) = default;
Packet& Packet::operator=(Packet&&) = default;
Packet::~Packet() = default;

uint32_t Packet::Attach(base::ScopedFD descriptor) {
  descriptors.push_back(std::move(descriptor));
  return static_cast<uint32_t>(descriptors.size() - 1);
}

base::ScopedFD Packet::Take(uint32_t index) {
  return index < descriptors.size() ? std::move(descriptors[index]) : base::ScopedFD();
}

TransferResult SendPacket(int socket, const Packet& packet) {
  std::vector<int> descriptors;
  for (const base::ScopedFD& descriptor : packet.descriptors) {
    descriptors.push_back(descriptor.get());
  }

  uint8_t kind = kInline;
  base::ScopedFD memory;
  if (packet.body.size() > kMaxInlineBody) {
    kind = kInMemory;
    memory = WriteToMemory(packet.body);
    if (!memory.is_valid()) {
      PLOG(ERROR) << "failed to write a packet to memory";
      return TransferResult::kClosed;
    }
    descriptors.push_back(memory.get());
  }
  CHECK_LE(descriptors.size(), kMaxDescriptors);

  std::array<iovec, 2> parts = {{
      {&kind, sizeof(kind)},
      {const_cast<char*>(packet.body.data()), kind == kInline ? packet.body.size() : 0},
  }};
  alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int) * kMaxDescriptors)> control = {};
  msghdr header = {};
  header.msg_iov = parts.data();
  header.msg_iovlen = parts.size();
  if (!descriptors.empty()) {
    const size_t length = sizeof(int) * descriptors.size();
    header.msg_control = control.data();
    header.msg_controllen = CMSG_SPACE(length);
    cmsghdr* rights = CMSG_FIRSTHDR(&header);
    rights->cmsg_level = SOL_SOCKET;
    rights->cmsg_type = SCM_RIGHTS;
    rights->cmsg_len = CMSG_LEN(length);
    UNSAFE_TODO(memcpy(CMSG_DATA(rights), descriptors.data(), length));
  }
  if (HANDLE_EINTR(sendmsg(socket, &header, MSG_NOSIGNAL | MSG_DONTWAIT)) < 0) {
    return ResultOfErrno();
  }
  return TransferResult::kDone;
}

TransferResult ReceivePacket(int socket, Packet& packet) {
  uint8_t kind = kInline;
  packet.body.resize(kMaxInlineBody);
  packet.descriptors.clear();

  std::array<iovec, 2> parts = {{
      {&kind, sizeof(kind)},
      {packet.body.data(), packet.body.size()},
  }};
  alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int) * kMaxDescriptors)> control = {};
  msghdr header = {};
  header.msg_iov = parts.data();
  header.msg_iovlen = parts.size();
  header.msg_control = control.data();
  header.msg_controllen = control.size();
  const ssize_t length =
      HANDLE_EINTR(recvmsg(socket, &header, MSG_CMSG_CLOEXEC));
  if (length < 0) {
    return ResultOfErrno();
  }
  for (cmsghdr* part = CMSG_FIRSTHDR(&header); part; part = CMSG_NXTHDR(&header, part)) {
    if (part->cmsg_level != SOL_SOCKET || part->cmsg_type != SCM_RIGHTS) {
      continue;
    }
    std::vector<int> descriptors((part->cmsg_len - CMSG_LEN(0)) / sizeof(int));
    UNSAFE_TODO(
        memcpy(descriptors.data(), CMSG_DATA(part), descriptors.size() * sizeof(int)));
    for (int descriptor : descriptors) {
      packet.descriptors.emplace_back(descriptor);
    }
  }
  if (length == 0 || (header.msg_flags & (MSG_TRUNC | MSG_CTRUNC))) {
    return TransferResult::kClosed;
  }

  if (kind == kInline) {
    packet.body.resize(static_cast<size_t>(length) - sizeof(kind));
    return TransferResult::kDone;
  }
  if (kind != kInMemory || packet.descriptors.empty()) {
    return TransferResult::kClosed;
  }
  base::ScopedFD memory = std::move(packet.descriptors.back());
  packet.descriptors.pop_back();
  return ReadFromMemory(memory.get(), packet.body) ? TransferResult::kDone
                                                  : TransferResult::kClosed;
}

std::optional<SocketPair> CreateSocketPair() {
  std::array<int, 2> sockets;
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sockets.data()) !=
      0) {
    PLOG(ERROR) << "failed to create a socket pair";
    return std::nullopt;
  }
  return SocketPair{base::ScopedFD(sockets[0]), base::ScopedFD(sockets[1])};
}

}  // namespace rikka
