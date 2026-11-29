#include "srf/util/base64.hpp"
#include "srf/util/hash.hpp"
#include "srf/viz_web/websocket.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <vector>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace srf::viz_web {

namespace {

constexpr std::size_t kMaxPayload = 4u * 1024u * 1024u;

bool recv_exact(int fd, std::uint8_t* buffer, std::size_t size) {
  std::size_t offset = 0;
  while (offset < size) {
    const ssize_t received = ::recv(fd, buffer + offset, size - offset, 0);
    if (received == 0) {
      return false;
    }
    if (received < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    offset += static_cast<std::size_t>(received);
  }
  return true;
}

bool send_all(int fd, const std::uint8_t* data, std::size_t size) {
  std::size_t offset = 0;
  while (offset < size) {
    const ssize_t sent = ::send(fd, data + offset, size - offset, MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    offset += static_cast<std::size_t>(sent);
  }
  return true;
}

}  // namespace

std::string websocket_accept(const std::string& key) {
  const std::string magic = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  const auto digest = srf::hash::sha1(magic);  // RFC 6455 이 SHA-1 을 정했다
  return srf::base64::encode(digest.data(), digest.size());
}

bool websocket_read_frame(int fd, std::uint8_t& opcode, std::vector<std::uint8_t>& payload) {
  std::uint8_t header[2] = {};
  if (!recv_exact(fd, header, sizeof(header))) {
    return false;
  }
  const bool final = (header[0] & 0x80u) != 0;
  opcode = header[0] & 0x0Fu;
  const bool masked = (header[1] & 0x80u) != 0;
  std::uint64_t length = header[1] & 0x7Fu;
  if (!final || !masked) {
    return false;
  }
  if (length == 126) {
    std::uint8_t extended[2] = {};
    if (!recv_exact(fd, extended, sizeof(extended))) {
      return false;
    }
    length = (static_cast<std::uint64_t>(extended[0]) << 8) | extended[1];
  } else if (length == 127) {
    std::uint8_t extended[8] = {};
    if (!recv_exact(fd, extended, sizeof(extended))) {
      return false;
    }
    length = 0;
    for (std::uint8_t byte : extended) {
      length = (length << 8) | byte;
    }
  }
  if (length > kMaxPayload) {
    return false;
  }
  std::uint8_t mask[4] = {};
  if (!recv_exact(fd, mask, sizeof(mask))) {
    return false;
  }
  payload.resize(static_cast<std::size_t>(length));
  if (!payload.empty() && !recv_exact(fd, payload.data(), payload.size())) {
    return false;
  }
  for (std::size_t index = 0; index < payload.size(); ++index) {
    payload[index] ^= mask[index % 4];
  }
  return true;
}

bool websocket_send_frame(int fd, std::uint8_t opcode, const std::uint8_t* data, std::size_t size) {
  std::uint8_t header[10] = {};
  std::size_t header_size = 2;
  header[0] = static_cast<std::uint8_t>(0x80u | (opcode & 0x0Fu));
  if (size < 126) {
    header[1] = static_cast<std::uint8_t>(size);
  } else if (size <= 0xFFFF) {
    header[1] = 126;
    header[2] = static_cast<std::uint8_t>((size >> 8) & 0xFFu);
    header[3] = static_cast<std::uint8_t>(size & 0xFFu);
    header_size = 4;
  } else {
    header[1] = 127;
    for (int index = 0; index < 8; ++index) {
      header[2 + index] = static_cast<std::uint8_t>((static_cast<std::uint64_t>(size) >> ((7 - index) * 8)) & 0xFFu);
    }
    header_size = 10;
  }
  if (!send_all(fd, header, header_size)) {
    return false;
  }
  return size == 0 || send_all(fd, data, size);
}

bool websocket_send_frame(int fd, std::uint8_t opcode, const std::vector<std::uint8_t>& payload) {
  return websocket_send_frame(fd, opcode, payload.data(), payload.size());
}

}  // namespace srf::viz_web
