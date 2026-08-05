#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "cellsim/core/result.hpp"
#include "cellsim/net/socket.hpp"

namespace cellsim::protocol {

inline constexpr std::size_t kFramePrefixSize = 4;
inline constexpr std::uint32_t kMaximumFrameBodySize = 65'536;

using LengthPrefix = std::array<std::byte, kFramePrefixSize>;
using FrameBody = std::vector<std::byte>;

/// Encodes a body size as a four-byte big-endian prefix.
[[nodiscard]] LengthPrefix encode_body_length(std::uint32_t body_length) noexcept;
/// Decodes a four-byte big-endian body size.
[[nodiscard]] std::uint32_t decode_body_length(const LengthPrefix& prefix) noexcept;

/// Writes one bounded length-prefixed frame.
[[nodiscard]] core::Result<void> write_frame(const net::Socket& socket,
                                             std::span<const std::byte> body);

/// Reads one frame after validating its length before allocation.
[[nodiscard]] core::Result<FrameBody> read_frame(const net::Socket& socket);

}  // namespace cellsim::protocol
