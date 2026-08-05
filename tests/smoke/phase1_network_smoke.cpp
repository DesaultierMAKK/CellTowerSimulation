#include <sys/socket.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "cellsim/core/id.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/io.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/frame.hpp"

namespace {

int fail(const std::string_view message) {
  std::cerr << "Phase 1 smoke failure: " << message << '\n';
  return 1;
}

std::array<cellsim::net::Socket, 2> make_socket_pair() {
  std::array<int, 2> handles{};
  if (::socketpair(AF_UNIX, SOCK_STREAM, 0, handles.data()) != 0) {
    return {};
  }
  return {cellsim::net::Socket(handles[0]), cellsim::net::Socket(handles[1])};
}

std::vector<std::byte> bytes(const std::string_view text) {
  const auto characters = std::span(text.data(), text.size());
  const auto view = std::as_bytes(characters);
  return {view.begin(), view.end()};
}

bool test_lengths_and_ids() {
  constexpr std::array<std::uint32_t, 5> lengths{1U, 255U, 256U, 65'536U, 0xFFFFFFFFU};
  for (const std::uint32_t length : lengths) {
    if (cellsim::protocol::decode_body_length(cellsim::protocol::encode_body_length(length)) !=
        length) {
      return false;
    }
  }

  const auto client_id = cellsim::core::ClientId::parse("client-01");
  const auto invalid_id = cellsim::core::ClientId::parse("client 01");
  const auto endpoint = cellsim::net::Ipv4Endpoint::create("127.0.0.1", 5050);
  return client_id && client_id.value().value() == "client-01" && !invalid_id && endpoint &&
         endpoint.value().address() == "127.0.0.1" && endpoint.value().port() == 5050;
}

bool test_socket_ownership() {
  auto sockets = make_socket_pair();
  if (!sockets[0].valid() || !sockets[1].valid()) {
    return false;
  }
  const int original = sockets[0].native_handle();
  cellsim::net::Socket moved(std::move(sockets[0]));
  if (sockets[0].valid() || moved.native_handle() != original) {
    return false;
  }
  const auto first_close = moved.close();
  const auto second_close = moved.close();
  return first_close && second_close && !moved.valid();
}

bool test_fragmented_receive() {
  auto sockets = make_socket_pair();
  if (!sockets[0].valid() || !sockets[1].valid()) {
    return false;
  }

  const std::vector<std::byte> expected = bytes("fragmented-stream");
  bool writer_ok = true;
  std::jthread writer([&] {
    for (const std::byte value : expected) {
      const std::array<std::byte, 1> fragment{value};
      const auto result = cellsim::net::send_all(sockets[0], fragment);
      if (!result) {
        writer_ok = false;
        return;
      }
    }
  });

  std::vector<std::byte> actual(expected.size());
  const auto result = cellsim::net::recv_exact(sockets[1], actual);
  writer.join();
  return writer_ok && result && result.value() == expected.size() && actual == expected;
}

bool test_frame_round_trip() {
  auto sockets = make_socket_pair();
  if (!sockets[0].valid() || !sockets[1].valid()) {
    return false;
  }

  const std::vector<std::byte> expected = bytes(R"({"type":"PING"})");
  bool writer_ok = false;
  std::jthread writer(
      [&] { writer_ok = static_cast<bool>(cellsim::protocol::write_frame(sockets[0], expected)); });
  auto result = cellsim::protocol::read_frame(sockets[1]);
  writer.join();
  return writer_ok && result && result.value() == expected;
}

bool test_eof_classification() {
  {
    auto sockets = make_socket_pair();
    if (!sockets[0].valid() || !sockets[1].valid()) {
      return false;
    }
    static_cast<void>(sockets[0].close());
    std::array<std::byte, 4> prefix{};
    const auto result = cellsim::net::recv_exact(sockets[1], prefix);
    if (result || result.error().code != cellsim::core::ErrorCode::connection_closed) {
      return false;
    }
  }

  {
    auto sockets = make_socket_pair();
    if (!sockets[0].valid() || !sockets[1].valid()) {
      return false;
    }
    const std::array<std::byte, 2> partial_prefix{std::byte{0}, std::byte{0}};
    if (!cellsim::net::send_all(sockets[0], partial_prefix)) {
      return false;
    }
    static_cast<void>(sockets[0].close());
    const auto result = cellsim::protocol::read_frame(sockets[1]);
    if (result || result.error().code != cellsim::core::ErrorCode::truncated_stream) {
      return false;
    }
  }

  auto sockets = make_socket_pair();
  if (!sockets[0].valid() || !sockets[1].valid()) {
    return false;
  }
  const auto prefix = cellsim::protocol::encode_body_length(5);
  const auto partial = bytes("abc");
  if (!cellsim::net::send_all(sockets[0], prefix) || !cellsim::net::send_all(sockets[0], partial)) {
    return false;
  }
  static_cast<void>(sockets[0].close());
  const auto result = cellsim::protocol::read_frame(sockets[1]);
  return !result && result.error().code == cellsim::core::ErrorCode::truncated_stream;
}

bool test_frame_limits() {
  auto sockets = make_socket_pair();
  if (!sockets[0].valid() || !sockets[1].valid()) {
    return false;
  }
  const std::vector<std::byte> empty;
  const std::vector<std::byte> too_large(65'537);
  const auto empty_write = cellsim::protocol::write_frame(sockets[0], empty);
  const auto oversized_write = cellsim::protocol::write_frame(sockets[0], too_large);
  if (empty_write || empty_write.error().code != cellsim::core::ErrorCode::frame_empty ||
      oversized_write ||
      oversized_write.error().code != cellsim::core::ErrorCode::frame_too_large) {
    return false;
  }

  const auto oversized = cellsim::protocol::encode_body_length(65'537);
  if (!cellsim::net::send_all(sockets[0], oversized)) {
    return false;
  }
  const auto result = cellsim::protocol::read_frame(sockets[1]);
  return !result && result.error().code == cellsim::core::ErrorCode::frame_too_large;
}

bool test_ipv4_loopback() {
  auto server_result = cellsim::net::Socket::create_tcp_ipv4();
  if (!server_result) {
    return false;
  }
  cellsim::net::Socket server = std::move(server_result).value();
  if (!cellsim::net::bind(server, cellsim::net::Ipv4Endpoint::loopback(0)) ||
      !cellsim::net::listen(server, 4)) {
    return false;
  }
  const auto bound = cellsim::net::local_endpoint(server);
  if (!bound || bound.value().port() == 0) {
    return false;
  }

  const std::vector<std::byte> expected = bytes(R"({"type":"LOOPBACK"})");
  bool client_ok = false;
  std::jthread client([&] {
    auto client_result = cellsim::net::Socket::create_tcp_ipv4();
    if (!client_result) {
      return;
    }
    cellsim::net::Socket client_socket = std::move(client_result).value();
    client_ok = cellsim::net::connect(client_socket, bound.value()) &&
                cellsim::protocol::write_frame(client_socket, expected);
  });

  auto accepted = cellsim::net::accept(server);
  if (!accepted) {
    client.join();
    return false;
  }
  auto received = cellsim::protocol::read_frame(accepted.value());
  client.join();
  return client_ok && received && received.value() == expected;
}

bool test_send_after_peer_close() {
  auto sockets = make_socket_pair();
  if (!sockets[0].valid() || !sockets[1].valid()) {
    return false;
  }
  static_cast<void>(sockets[1].close());
  const std::array<std::byte, 1> payload{std::byte{1}};
  const auto result = cellsim::net::send_all(sockets[0], payload);
  return !result && result.error().code == cellsim::core::ErrorCode::connection_closed;
}

}  // namespace

int main() {
  if (!test_lengths_and_ids()) {
    return fail("length-prefix or ID/endpoint validation failed");
  }
  if (!test_socket_ownership()) {
    return fail("move-only socket ownership failed");
  }
  if (!test_fragmented_receive()) {
    return fail("fragmented exact receive failed");
  }
  if (!test_frame_round_trip()) {
    return fail("frame round trip failed");
  }
  if (!test_eof_classification()) {
    return fail("EOF classification failed");
  }
  if (!test_frame_limits()) {
    return fail("frame limit validation failed");
  }
  if (!test_ipv4_loopback()) {
    return fail("IPv4 loopback transport failed");
  }
  if (!test_send_after_peer_close()) {
    return fail("peer-close send handling failed");
  }
  return 0;
}
