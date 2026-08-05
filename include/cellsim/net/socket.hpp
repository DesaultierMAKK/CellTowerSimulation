#pragma once

#include "cellsim/core/result.hpp"

namespace cellsim::net {

/// Move-only RAII owner for one POSIX socket descriptor.
class Socket {
 public:
  static constexpr int kInvalidHandle = -1;

  Socket() noexcept = default;
  explicit Socket(int native_handle) noexcept;
  ~Socket();

  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;

  Socket(Socket&& other) noexcept;
  Socket& operator=(Socket&& other) noexcept;

  /// Creates an IPv4 TCP stream socket.
  [[nodiscard]] static core::Result<Socket> create_tcp_ipv4();

  [[nodiscard]] bool valid() const noexcept;
  [[nodiscard]] int native_handle() const noexcept;
  /// Relinquishes ownership and returns the native descriptor.
  [[nodiscard]] int release() noexcept;
  /// Closes the descriptor; repeated calls succeed.
  [[nodiscard]] core::Result<void> close() noexcept;
  /// Shuts down reads and writes without releasing descriptor ownership.
  [[nodiscard]] core::Result<void> shutdown_both() noexcept;

 private:
  void close_ignoring_errors() noexcept;

  int native_handle_{kInvalidHandle};
};

}  // namespace cellsim::net
