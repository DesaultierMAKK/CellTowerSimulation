#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <vector>

#include "cellsim/model/handover.hpp"
#include "cellsim/model/signal.hpp"
#include "cellsim/model/trajectory.hpp"

TEST(TrajectoryTest, InterpolatesAndClamps) {
  auto trajectory = cellsim::model::Trajectory::create({
      {.at_ms = 0, .position = {.x_m = 0.0, .y_m = 10.0}},
      {.at_ms = 1'000, .position = {.x_m = 100.0, .y_m = 30.0}},
  });
  ASSERT_TRUE(trajectory);
  EXPECT_DOUBLE_EQ(trajectory.value().position_at(-1).x_m, 0.0);
  EXPECT_DOUBLE_EQ(trajectory.value().position_at(500).x_m, 50.0);
  EXPECT_DOUBLE_EQ(trajectory.value().position_at(500).y_m, 20.0);
  EXPECT_DOUBLE_EQ(trajectory.value().position_at(1'001).x_m, 100.0);
}

TEST(TrajectoryTest, RejectsInvalidPath) {
  EXPECT_FALSE(cellsim::model::Trajectory::create({
      {.at_ms = 1, .position = {}},
      {.at_ms = 2, .position = {}},
  }));
  EXPECT_FALSE(cellsim::model::Trajectory::create({
      {.at_ms = 0, .position = {}},
      {.at_ms = 0, .position = {}},
  }));
}

TEST(SignalTest, AppliesLogDistanceAndLoadPenalty) {
  const cellsim::model::TowerSignalInput tower{
      .position = {},
      .tx_power_dbm = 30.0,
      .capacity = 10,
      .active_clients = 4,
      .reserved_slots = 1,
  };
  const auto sample = cellsim::model::calculate_signal({.x_m = 10.0, .y_m = 0.0}, tower,
                                                       cellsim::model::RadioParameters{});
  ASSERT_TRUE(sample);
  EXPECT_NEAR(sample.value().path_loss_db, 59.4, 1e-9);
  EXPECT_NEAR(sample.value().rsrp_dbm, -29.4, 1e-9);
  EXPECT_NEAR(sample.value().utilization, 0.5, 1e-9);
  EXPECT_NEAR(sample.value().score_db, -32.4, 1e-9);
}

TEST(HandoverTest, RequiresStableCandidateForTimeToTrigger) {
  cellsim::model::RadioParameters radio;
  radio.time_to_trigger_ms = 1'000;
  const std::vector<cellsim::model::TowerCandidate> candidates{
      {.tower_id = "tower-a",
       .rsrp_dbm = -80.0,
       .score_db = -80.0,
       .available = true,
       .active_clients = 1,
       .reserved_slots = 0,
       .capacity = 10},
      {.tower_id = "tower-b",
       .rsrp_dbm = -70.0,
       .score_db = -70.0,
       .available = true,
       .active_clients = 0,
       .reserved_slots = 0,
       .capacity = 10},
  };
  cellsim::model::HandoverDecisionEngine engine;
  ASSERT_TRUE(engine.evaluate(0, "tower-a", candidates, radio));
  const auto early = engine.evaluate(999, "tower-a", candidates, radio);
  const auto ready = engine.evaluate(1'000, "tower-a", candidates, radio);
  ASSERT_TRUE(early);
  ASSERT_TRUE(ready);
  EXPECT_EQ(early.value().kind, cellsim::model::HandoverDecisionKind::none);
  EXPECT_EQ(ready.value().kind, cellsim::model::HandoverDecisionKind::request_handover);
  EXPECT_EQ(ready.value().target_tower_id, "tower-b");
}

TEST(HandoverTest, UsesDeterministicTieBreakForInitialAttachment) {
  const std::vector<cellsim::model::TowerCandidate> candidates{
      {.tower_id = "tower-b",
       .rsrp_dbm = -70.0,
       .score_db = -70.0,
       .available = true,
       .capacity = 10},
      {.tower_id = "tower-a",
       .rsrp_dbm = -70.0,
       .score_db = -70.0,
       .available = true,
       .capacity = 10},
  };
  cellsim::model::HandoverDecisionEngine engine;
  const auto decision =
      engine.evaluate(0, std::nullopt, candidates, cellsim::model::RadioParameters{});
  ASSERT_TRUE(decision);
  EXPECT_EQ(decision.value().kind, cellsim::model::HandoverDecisionKind::attach);
  EXPECT_EQ(decision.value().target_tower_id, "tower-a");
}
