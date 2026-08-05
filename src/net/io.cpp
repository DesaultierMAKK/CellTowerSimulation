#include "cellsim/net/io.hpp"

#include <sys/socket.h>

#include <cerrno>

namespace cellsim::net {
namespace {

core::Error io_error(const char* operation, const int system_code) {
  if (system_code == EAGAIN || system_code == EWOULDBLOCK || system_code == ETIMEDOUT) {
    return core::Error{
        .code = core::ErrorCode::timed_out,
        .system_code = system_code,
        .message = std::string(operation) + ": timed out",
    };
  }
  if (system_code == EPIPE || system_code == ECONNRESET) {
    return core::Error{
        .code = core::ErrorCode::connection_closed,
        .system_code = system_code,
        .message = std::string(operation) + ": peer closed the connection",
    };
  }
  return core::make_system_error(operation, system_code);
}

}  // namespace

core::Result<std::size_t> send_all(const Socket& socket, const std::span<const std::byte> bytes) {
  if (!socket.valid()) {
    return core::Result<std::size_t>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "send_all requires a valid socket"));
  }

  std::size_t sent = 0;
  while (sent < bytes.size()) {
    const auto* data = bytes.data() + sent;
    const std::size_t remaining = bytes.size() - sent;
    const ssize_t result = ::send(socket.native_handle(), data, remaining, MSG_NOSIGNAL);
    if (result > 0) {
      sent += static_cast<std::size_t>(result);
      continue;
    }
    if (result == 0) {
      return core::Result<std::size_t>::failure(core::make_error(
          core::ErrorCode::connection_closed, "send returned zero before completion"));
    }
    if (errno != EINTR) {
      return core::Result<std::size_t>::failure(io_error("send", errno));
    }
  }
  return core::Result<std::size_t>::success(sent);
}

core::Result<std::size_t> recv_exact(const Socket& socket, const std::span<std::byte> destination) {
  if (!socket.valid()) {
    return core::Result<std::size_t>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "recv_exact requires a valid socket"));
  }

  std::size_t received = 0;
  while (received < destination.size()) {
    auto* data = destination.data() + received;
    const std::size_t remaining = destination.size() - received;
    const ssize_t result = ::recv(socket.native_handle(), data, remaining, 0);
    if (result > 0) {
      received += static_cast<std::size_t>(result);
      continue;
    }
    if (result == 0) {
      const core::ErrorCode code =
          received == 0 ? core::ErrorCode::connection_closed : core::ErrorCode::truncated_stream;
      return core::Result<std::size_t>::failure(
          core::make_error(code, "peer closed before the requested bytes were received"));
    }
    if (errno != EINTR) {
      return core::Result<std::size_t>::failure(io_error("recv", errno));
    }
  }
  return core::Result<std::size_t>::success(received);
}

}  // namespace cellsim::net
