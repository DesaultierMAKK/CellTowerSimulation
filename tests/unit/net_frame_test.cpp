#include <gtest/gtest.h>
#include <sys/socket.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "cellsim/core/id.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/io.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/frame.hpp"

namespace {

std::array<cellsim::net::Socket, 2> make_socket_pair() {
  std::array<int, 2> handles{};
  EXPECT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, handles.data()), 0);
  return {cellsim::net::Socket(handles[0]), cellsim::net::Socket(handles[1])};
}

std::vector<std::byte> bytes(const std::string_view text) {
  const auto view = std::as_bytes(std::span(text.data(), text.size()));
  return {view.begin(), view.end()};
}

}  // namespace

TEST(LengthPrefixTest, RoundTripsBoundaryValues) {
  constexpr std::array<std::uint32_t, 6> values{0U, 1U, 255U, 256U, 65'536U, 0xFFFFFFFFU};
  for (const std::uint32_t value : values) {
    EXPECT_EQ(cellsim::protocol::decode_body_length(cellsim::protocol::encode_body_length(value)),
              value);
  }
}

TEST(SocketTest, IsMoveOnlyAndCloseIsIdempotent) {
  auto sockets = make_socket_pair();
  const int handle = sockets[0].native_handle();
  cellsim::net::Socket moved(std::move(sockets[0]));

  EXPECT_FALSE(sockets[0].valid());
  EXPECT_EQ(moved.native_handle(), handle);
  EXPECT_TRUE(moved.close());
  EXPECT_TRUE(moved.close());
}

TEST(ExactIoTest, ReceivesDeliberatelyFragmentedWrites) {
  auto sockets = make_socket_pair();
  const auto expected = bytes("fragmented");
  for (const std::byte value : expected) {
    const std::array<std::byte, 1> fragment{value};
    ASSERT_TRUE(cellsim::net::send_all(sockets[0], fragment));
  }

  std::vector<std::byte> actual(expected.size());
  const auto result = cellsim::net::recv_exact(sockets[1], actual);
  ASSERT_TRUE(result);
  EXPECT_EQ(result.value(), expected.size());
  EXPECT_EQ(actual, expected);
}

TEST(ExactIoTest, PeerCloseDoesNotRaiseSigpipe) {
  auto sockets = make_socket_pair();
  ASSERT_TRUE(sockets[1].close());
  const std::array<std::byte, 1> payload{std::byte{1}};

  const auto result = cellsim::net::send_all(sockets[0], payload);
  ASSERT_FALSE(result);
  EXPECT_EQ(result.error().code, cellsim::core::ErrorCode::connection_closed);
}

TEST(FrameTest, RoundTripsBody) {
  auto sockets = make_socket_pair();
  const auto expected = bytes(R"({"type":"PING"})");
  ASSERT_TRUE(cellsim::protocol::write_frame(sockets[0], expected));

  const auto result = cellsim::protocol::read_frame(sockets[1]);
  ASSERT_TRUE(result);
  EXPECT_EQ(result.value(), expected);
}

TEST(FrameTest, RejectsOversizedLengthBeforeBodyAllocation) {
  auto sockets = make_socket_pair();
  const auto prefix = cellsim::protocol::encode_body_length(65'537);
  ASSERT_TRUE(cellsim::net::send_all(sockets[0], prefix));

  const auto result = cellsim::protocol::read_frame(sockets[1]);
  ASSERT_FALSE(result);
  EXPECT_EQ(result.error().code, cellsim::core::ErrorCode::frame_too_large);
}

TEST(FrameTest, RejectsEmptyAndOversizedWrites) {
  auto sockets = make_socket_pair();
  const std::vector<std::byte> empty;
  const std::vector<std::byte> oversized(65'537);

  const auto empty_result = cellsim::protocol::write_frame(sockets[0], empty);
  const auto oversized_result = cellsim::protocol::write_frame(sockets[0], oversized);
  ASSERT_FALSE(empty_result);
  ASSERT_FALSE(oversized_result);
  EXPECT_EQ(empty_result.error().code, cellsim::core::ErrorCode::frame_empty);
  EXPECT_EQ(oversized_result.error().code, cellsim::core::ErrorCode::frame_too_large);
}

TEST(FrameTest, DistinguishesCleanEofFromTruncatedBody) {
  auto sockets = make_socket_pair();
  const auto prefix = cellsim::protocol::encode_body_length(5);
  const auto partial = bytes("abc");
  ASSERT_TRUE(cellsim::net::send_all(sockets[0], prefix));
  ASSERT_TRUE(cellsim::net::send_all(sockets[0], partial));
  ASSERT_TRUE(sockets[0].close());

  const auto result = cellsim::protocol::read_frame(sockets[1]);
  ASSERT_FALSE(result);
  EXPECT_EQ(result.error().code, cellsim::core::ErrorCode::truncated_stream);
}

TEST(FrameTest, ReportsTruncatedPrefix) {
  auto sockets = make_socket_pair();
  const std::array<std::byte, 2> partial_prefix{std::byte{0}, std::byte{0}};
  ASSERT_TRUE(cellsim::net::send_all(sockets[0], partial_prefix));
  ASSERT_TRUE(sockets[0].close());

  const auto result = cellsim::protocol::read_frame(sockets[1]);
  ASSERT_FALSE(result);
  EXPECT_EQ(result.error().code, cellsim::core::ErrorCode::truncated_stream);
}

TEST(StrongIdTest, ValidatesPortableIdentifiers) {
  const auto valid = cellsim::core::TowerId::parse("tower-a");
  const auto invalid = cellsim::core::TowerId::parse("tower a");
  ASSERT_TRUE(valid);
  EXPECT_EQ(valid.value().value(), "tower-a");
  EXPECT_FALSE(invalid);
}

TEST(EndpointTest, BindsAndReportsAnEphemeralLoopbackPort) {
  auto socket_result = cellsim::net::Socket::create_tcp_ipv4();
  ASSERT_TRUE(socket_result);
  auto socket = std::move(socket_result).value();
  ASSERT_TRUE(cellsim::net::bind(socket, cellsim::net::Ipv4Endpoint::loopback(0)));

  const auto endpoint = cellsim::net::local_endpoint(socket);
  ASSERT_TRUE(endpoint);
  EXPECT_EQ(endpoint.value().address(), "127.0.0.1");
  EXPECT_NE(endpoint.value().port(), 0);
}
