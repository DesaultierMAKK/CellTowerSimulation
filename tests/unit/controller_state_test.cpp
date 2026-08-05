#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cellsim/controller/state.hpp"

namespace {

cellsim::controller::IdentifierGenerator identifiers() {
  auto counter = std::make_shared<std::atomic<std::uint64_t>>(1);
  return [counter](const std::string_view prefix) {
    return cellsim::core::Result<std::string>::success(std::string(prefix) + '-' +
                                                       std::to_string(counter->fetch_add(1)));
  };
}

cellsim::controller::TowerRegistration tower(const std::string& id, const std::uint16_t port,
                                             const std::size_t capacity) {
  return {
      .tower_id = id,
      .host = "127.0.0.1",
      .port = port,
      .position = {.x_m = 0.0, .y_m = 0.0},
      .tx_power_dbm = 43.0,
      .capacity = capacity,
  };
}

TEST(ControllerStateTest, ReservationIsOneTimeAndCapacitySafe) {
  cellsim::controller::ControllerState state(identifiers());
  ASSERT_TRUE(state.register_tower(tower("source", 7001, 2), 0));
  ASSERT_TRUE(state.register_tower(tower("target", 7002, 1), 0));
  const auto session = state.create_session("client-one", 0);
  ASSERT_TRUE(session);
  ASSERT_TRUE(state.activate_session(session.value().session_id, session.value().session_token,
                                     "source", 3));

  const auto grant =
      state.request_handover(session.value().session_id, session.value().session_token, "source",
                             "target", -90.0, -70.0, 3.0, 3, 10, 100);
  ASSERT_TRUE(grant);
  EXPECT_EQ(state.tower("target")->reserved_slots, 1U);

  const auto first = state.validate_handover(session.value().session_id,
                                             grant.value().transfer_token, "target", 20);
  const auto duplicate = state.validate_handover(session.value().session_id,
                                                 grant.value().transfer_token, "target", 21);
  ASSERT_TRUE(first);
  ASSERT_TRUE(duplicate);
  EXPECT_EQ(first.value().next_seq, duplicate.value().next_seq);
  EXPECT_EQ(state.tower("target")->active_clients, 1U);
  EXPECT_EQ(state.tower("target")->reserved_slots, 0U);
}

TEST(ControllerStateTest, ExpiryReleasesReservationAndRejectsSequenceReplay) {
  cellsim::controller::ControllerState state(identifiers());
  ASSERT_TRUE(state.register_tower(tower("source", 7011, 2), 0));
  ASSERT_TRUE(state.register_tower(tower("target", 7012, 1), 0));
  const auto session = state.create_session("client-two", 0);
  ASSERT_TRUE(session);
  ASSERT_TRUE(state.activate_session(session.value().session_id, session.value().session_token,
                                     "source", 9));
  EXPECT_FALSE(state.activate_session(session.value().session_id, session.value().session_token,
                                      "source", 8));

  const auto grant =
      state.request_handover(session.value().session_id, session.value().session_token, "source",
                             "target", -90.0, -70.0, 3.0, 9, 10, 5);
  ASSERT_TRUE(grant);
  EXPECT_EQ(state.expire_reservations(15), 1U);
  EXPECT_EQ(state.tower("target")->reserved_slots, 0U);
  EXPECT_FALSE(state.validate_handover(session.value().session_id, grant.value().transfer_token,
                                       "target", 16));
  const auto recovering =
      state.begin_recovery(session.value().session_id, session.value().session_token, 10);
  ASSERT_TRUE(recovering);
  EXPECT_EQ(recovering.value().state, cellsim::controller::SessionState::recovering);
  EXPECT_TRUE(state.activate_session(session.value().session_id, session.value().session_token,
                                     "source", 10));
  EXPECT_TRUE(state.close_session(session.value().session_id, session.value().session_token));
  EXPECT_TRUE(state.create_session("client-two", 20));
}

}  // namespace
