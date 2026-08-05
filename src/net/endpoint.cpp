#include "cellsim/net/endpoint.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>

namespace cellsim::net {

core::Result<Ipv4Endpoint> Ipv4Endpoint::create(const std::string_view address,
                                                const std::uint16_t port) {
  if (address.empty()) {
    return core::Result<Ipv4Endpoint>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "IPv4 address must not be empty"));
  }

  sockaddr_in native{};
  native.sin_family = AF_INET;
  native.sin_port = htons(port);
  const std::string null_terminated(address);
  const int status = ::inet_pton(AF_INET, null_terminated.c_str(), &native.sin_addr);
  if (status != 1) {
    return core::Result<Ipv4Endpoint>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid numeric IPv4 address"));
  }
  return core::Result<Ipv4Endpoint>::success(Ipv4Endpoint(native));
}

Ipv4Endpoint Ipv4Endpoint::loopback(const std::uint16_t port) noexcept {
  sockaddr_in native{};
  native.sin_family = AF_INET;
  native.sin_port = htons(port);
  native.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return Ipv4Endpoint(native);
}

Ipv4Endpoint Ipv4Endpoint::from_native(const sockaddr_in address) noexcept {
  return Ipv4Endpoint(address);
}

std::string Ipv4Endpoint::address() const {
  char buffer[INET_ADDRSTRLEN]{};
  const char* result = ::inet_ntop(AF_INET, &address_.sin_addr, buffer, sizeof(buffer));
  return result == nullptr ? std::string{} : std::string(result);
}

std::uint16_t Ipv4Endpoint::port() const noexcept { return ntohs(address_.sin_port); }

const sockaddr_in& Ipv4Endpoint::native() const noexcept { return address_; }

Ipv4Endpoint::Ipv4Endpoint(const sockaddr_in address) noexcept : address_(address) {}

core::Result<void> bind(const Socket& socket, const Ipv4Endpoint& endpoint) {
  const auto* address = reinterpret_cast<const sockaddr*>(&endpoint.native());
  if (::bind(socket.native_handle(), address, sizeof(sockaddr_in)) != 0) {
    return core::Result<void>::failure(core::make_system_error("bind"));
  }
  return core::Result<void>::success();
}

core::Result<void> listen(const Socket& socket, const int backlog) {
  if (backlog <= 0) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Listen backlog must be positive"));
  }
  if (::listen(socket.native_handle(), backlog) != 0) {
    return core::Result<void>::failure(core::make_system_error("listen"));
  }
  return core::Result<void>::success();
}

core::Result<Socket> accept(const Socket& socket) {
  for (;;) {
    const int handle = ::accept(socket.native_handle(), nullptr, nullptr);
    if (handle >= 0) {
      return core::Result<Socket>::success(Socket(handle));
    }
    if (errno != EINTR) {
      return core::Result<Socket>::failure(core::make_system_error("accept"));
    }
  }
}

core::Result<void> connect(const Socket& socket, const Ipv4Endpoint& endpoint) {
  const auto* address = reinterpret_cast<const sockaddr*>(&endpoint.native());
  for (;;) {
    if (::connect(socket.native_handle(), address, sizeof(sockaddr_in)) == 0) {
      return core::Result<void>::success();
    }
    if (errno != EINTR) {
      return core::Result<void>::failure(core::make_system_error("connect"));
    }
  }
}

core::Result<Ipv4Endpoint> local_endpoint(const Socket& socket) {
  sockaddr_in address{};
  socklen_t address_length = sizeof(address);
  auto* native = reinterpret_cast<sockaddr*>(&address);
  if (::getsockname(socket.native_handle(), native, &address_length) != 0) {
    return core::Result<Ipv4Endpoint>::failure(core::make_system_error("getsockname"));
  }
  if (address_length != sizeof(sockaddr_in) || address.sin_family != AF_INET) {
    return core::Result<Ipv4Endpoint>::failure(core::make_error(
        core::ErrorCode::system_error, "getsockname returned a non-IPv4 endpoint"));
  }
  return core::Result<Ipv4Endpoint>::success(Ipv4Endpoint::from_native(address));
}

}  // namespace cellsim::net
