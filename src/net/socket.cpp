#include "cellsim/net/socket.hpp"

#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <utility>

namespace cellsim::net {

Socket::Socket(const int native_handle) noexcept : native_handle_(native_handle) {}

Socket::~Socket() { close_ignoring_errors(); }

Socket::Socket(Socket&& other) noexcept : native_handle_(other.release()) {}

Socket& Socket::operator=(Socket&& other) noexcept {
  if (this != &other) {
    close_ignoring_errors();
    native_handle_ = other.release();
  }
  return *this;
}

core::Result<Socket> Socket::create_tcp_ipv4() {
  const int handle = ::socket(AF_INET, SOCK_STREAM, 0);
  if (handle == kInvalidHandle) {
    return core::Result<Socket>::failure(core::make_system_error("socket"));
  }
  return core::Result<Socket>::success(Socket(handle));
}

bool Socket::valid() const noexcept { return native_handle_ != kInvalidHandle; }

int Socket::native_handle() const noexcept { return native_handle_; }

int Socket::release() noexcept { return std::exchange(native_handle_, kInvalidHandle); }

core::Result<void> Socket::close() noexcept {
  if (!valid()) {
    return core::Result<void>::success();
  }

  const int handle = release();
  if (::close(handle) == 0) {
    return core::Result<void>::success();
  }
  return core::Result<void>::failure(core::make_system_error("close"));
}

core::Result<void> Socket::shutdown_both() noexcept {
  if (!valid()) {
    return core::Result<void>::success();
  }
  if (::shutdown(native_handle_, SHUT_RDWR) == 0) {
    return core::Result<void>::success();
  }
  if (errno == ENOTCONN || errno == EINVAL) {
    return core::Result<void>::success();
  }
  return core::Result<void>::failure(core::make_system_error("shutdown"));
}

void Socket::close_ignoring_errors() noexcept {
  if (valid()) {
    const int handle = release();
    static_cast<void>(::close(handle));
  }
}

}  // namespace cellsim::net
