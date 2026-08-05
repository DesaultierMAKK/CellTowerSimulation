#pragma once

#include <cstddef>
#include <span>

#include "cellsim/core/result.hpp"
#include "cellsim/net/socket.hpp"

namespace cellsim::net {

/// Writes every byte unless a typed socket error occurs.
[[nodiscard]] core::Result<std::size_t> send_all(const Socket& socket,
                                                 std::span<const std::byte> bytes);

/// Reads exactly the requested byte count and distinguishes clean/truncated EOF.
[[nodiscard]] core::Result<std::size_t> recv_exact(const Socket& socket,
                                                   std::span<std::byte> destination);

}  // namespace cellsim::net
