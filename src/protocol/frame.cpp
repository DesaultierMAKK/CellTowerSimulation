#include "cellsim/protocol/frame.hpp"

#include <limits>

#include "cellsim/net/io.hpp"

namespace cellsim::protocol {

LengthPrefix encode_body_length(const std::uint32_t body_length) noexcept {
  return {
      static_cast<std::byte>((body_length >> 24U) & 0xFFU),
      static_cast<std::byte>((body_length >> 16U) & 0xFFU),
      static_cast<std::byte>((body_length >> 8U) & 0xFFU),
      static_cast<std::byte>(body_length & 0xFFU),
  };
}

std::uint32_t decode_body_length(const LengthPrefix& prefix) noexcept {
  const auto octet = [](const std::byte value) {
    return static_cast<std::uint32_t>(std::to_integer<unsigned int>(value));
  };
  return (octet(prefix[0]) << 24U) | (octet(prefix[1]) << 16U) | (octet(prefix[2]) << 8U) |
         octet(prefix[3]);
}

core::Result<void> write_frame(const net::Socket& socket, const std::span<const std::byte> body) {
  if (body.empty()) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::frame_empty, "Frame body must not be empty"));
  }
  if (body.size() > kMaximumFrameBodySize ||
      body.size() > std::numeric_limits<std::uint32_t>::max()) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::frame_too_large, "Frame body exceeds the 64 KiB limit"));
  }

  const auto prefix = encode_body_length(static_cast<std::uint32_t>(body.size()));
  const auto prefix_result = net::send_all(socket, prefix);
  if (!prefix_result) {
    return core::Result<void>::failure(prefix_result.error());
  }
  const auto body_result = net::send_all(socket, body);
  if (!body_result) {
    return core::Result<void>::failure(body_result.error());
  }
  return core::Result<void>::success();
}

core::Result<FrameBody> read_frame(const net::Socket& socket) {
  LengthPrefix prefix{};
  const auto prefix_result = net::recv_exact(socket, prefix);
  if (!prefix_result) {
    return core::Result<FrameBody>::failure(prefix_result.error());
  }

  const std::uint32_t length = decode_body_length(prefix);
  if (length == 0) {
    return core::Result<FrameBody>::failure(
        core::make_error(core::ErrorCode::frame_empty, "Frame body length is zero"));
  }
  if (length > kMaximumFrameBodySize) {
    return core::Result<FrameBody>::failure(core::make_error(
        core::ErrorCode::frame_too_large, "Frame body length exceeds the 64 KiB limit"));
  }

  FrameBody body(length);
  const auto body_result = net::recv_exact(socket, body);
  if (!body_result) {
    return core::Result<FrameBody>::failure(body_result.error());
  }
  return core::Result<FrameBody>::success(std::move(body));
}

}  // namespace cellsim::protocol
