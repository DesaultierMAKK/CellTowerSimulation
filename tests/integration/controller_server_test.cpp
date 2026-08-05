#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "cellsim/controller/server.hpp"
#include "cellsim/core/id.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/message.hpp"

namespace {

cellsim::protocol::Envelope call(const cellsim::net::Ipv4Endpoint& endpoint,
                                 const cellsim::protocol::MessageType type, nlohmann::json payload,
                                 const std::string& id) {
  auto created = cellsim::net::Socket::create_tcp_ipv4();
  EXPECT_TRUE(created);
  cellsim::net::Socket socket = std::move(created).value();
  EXPECT_TRUE(cellsim::net::connect(socket, endpoint));
  const cellsim::protocol::Envelope request{
      .protocol_version = cellsim::protocol::kProtocolVersion,
      .type = type,
      .message_id = cellsim::core::MessageId::parse(id).value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 0,
      .payload = std::move(payload),
  };
  EXPECT_TRUE(cellsim::protocol::write_envelope(socket, request));
  auto response = cellsim::protocol::read_envelope(socket);
  EXPECT_TRUE(response);
  return std::move(response).value();
}

TEST(ControllerServerTest, RegistersAndDiscoversTowerOverLoopbackTcp) {
  cellsim::controller::ControllerServer server({});
  ASSERT_TRUE(server.start());
  const auto endpoint = server.bound_endpoint();
  ASSERT_TRUE(endpoint);

  const auto registered = call(*endpoint, cellsim::protocol::MessageType::tower_register,
                               {{"id", "tower-loopback"},
                                {"host", "127.0.0.1"},
                                {"port", 7101},
                                {"x_m", 0.0},
                                {"y_m", 0.0},
                                {"tx_power_dbm", 43.0},
                                {"capacity", 8}},
                               "integration-1");
  EXPECT_EQ(registered.type, cellsim::protocol::MessageType::tower_registered);

  const auto discovered =
      call(*endpoint, cellsim::protocol::MessageType::discover,
           {{"client_id", "client-loopback"}, {"x_m", 10.0}, {"y_m", 10.0}}, "integration-2");
  EXPECT_EQ(discovered.type, cellsim::protocol::MessageType::discover_result);
  ASSERT_EQ(discovered.payload.at("towers").size(), 1U);
  EXPECT_EQ(discovered.payload.at("towers").at(0).at("tower_id"), "tower-loopback");
}

}  // namespace
