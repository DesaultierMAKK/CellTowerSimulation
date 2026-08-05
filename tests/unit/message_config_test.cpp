#include <gtest/gtest.h>

#include <filesystem>

#include "cellsim/model/config.hpp"
#include "cellsim/protocol/message.hpp"

TEST(MessageTest, RoundTripsValidatedEnvelope) {
  const auto message_id = cellsim::core::MessageId::parse("msg-001");
  ASSERT_TRUE(message_id);
  const cellsim::protocol::Envelope envelope{
      .protocol_version = 1,
      .type = cellsim::protocol::MessageType::session_create,
      .message_id = message_id.value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 0,
      .payload = {{"client_id", "client-01"}},
  };
  const auto serialized = cellsim::protocol::serialize_envelope(envelope);
  ASSERT_TRUE(serialized);
  const auto parsed = cellsim::protocol::parse_envelope(serialized.value());
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed.value().type, cellsim::protocol::MessageType::session_create);
  EXPECT_EQ(parsed.value().payload.at("client_id"), "client-01");
}

TEST(MessageTest, RejectsWrongVersionUnknownTypeAndInvalidPayload) {
  EXPECT_FALSE(cellsim::protocol::parse_envelope(
      R"({"protocol_version":2,"type":"SESSION_CREATE","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{"client_id":"client-01"}})"));
  EXPECT_FALSE(cellsim::protocol::parse_envelope(
      R"({"protocol_version":1,"type":"UNKNOWN","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{}})"));
  EXPECT_FALSE(cellsim::protocol::parse_envelope(
      R"({"protocol_version":1,"type":"DATA","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{"session_id":"session-1"}})"));
}

TEST(ConfigTest, LoadsCheckedInDemoStrictly) {
  const auto result = cellsim::model::load_scenario(
      std::filesystem::path(CELLSIM_SOURCE_DIR) / "configs" / "demo.json", true);
  ASSERT_TRUE(result);
  EXPECT_TRUE(result.value().warnings.empty());
  EXPECT_EQ(result.value().scenario.schema_version, 1);
  EXPECT_EQ(result.value().scenario.towers.size(), 3);
  EXPECT_EQ(result.value().scenario.clients.size(), 1);
  EXPECT_EQ(result.value().scenario.clients.front().trajectory.position_at(15'000).x_m, 500.0);
}
