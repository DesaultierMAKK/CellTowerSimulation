#pragma once

#include <netinet/in.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "cellsim/core/result.hpp"
#include "cellsim/net/socket.hpp"

namespace cellsim::net {

/// Numeric IPv4 socket address and port in native representation.
class Ipv4Endpoint {
 public:
  /// Parses a numeric dotted-quad IPv4 address.
  [[nodiscard]] static core::Result<Ipv4Endpoint> create(std::string_view address,
                                                         std::uint16_t port);
  /// Creates a 127.0.0.1 endpoint.
  [[nodiscard]] static Ipv4Endpoint loopback(std::uint16_t port) noexcept;
  /// Wraps an existing native IPv4 address value.
  [[nodiscard]] static Ipv4Endpoint from_native(sockaddr_in address) noexcept;

  [[nodiscard]] std::string address() const;
  [[nodiscard]] std::uint16_t port() const noexcept;
  [[nodiscard]] const sockaddr_in& native() const noexcept;

 private:
  explicit Ipv4Endpoint(sockaddr_in address) noexcept;

  sockaddr_in address_{};
};

/// Binds a socket to an endpoint.
[[nodiscard]] core::Result<void> bind(const Socket& socket, const Ipv4Endpoint& endpoint);
/// Marks a bound socket as a listener.
[[nodiscard]] core::Result<void> listen(const Socket& socket, int backlog);
/// Accepts one incoming TCP connection.
[[nodiscard]] core::Result<Socket> accept(const Socket& socket);
/// Connects a socket to a remote endpoint.
[[nodiscard]] core::Result<void> connect(const Socket& socket, const Ipv4Endpoint& endpoint);
/// Returns the endpoint assigned to a bound socket.
[[nodiscard]] core::Result<Ipv4Endpoint> local_endpoint(const Socket& socket);

}  // namespace cellsim::net
