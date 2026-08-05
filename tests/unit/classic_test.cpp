#include <gtest/gtest.h>

#include <cmath>

#include "cellsim/classic/simulation.hpp"

TEST(ClassicTopologyTest, ProvidesSevenDistinctTowersWithinTheCity) {
  const auto towers = cellsim::classic::default_towers();
  ASSERT_EQ(towers.size(), cellsim::classic::kTowerCount);
  for (std::size_t index = 0; index < towers.size(); ++index) {
    EXPECT_FALSE(towers[index].id.empty());
    EXPECT_EQ(towers[index].port, cellsim::classic::kTowerBasePort + index);
    EXPECT_GT(towers[index].radius, 0.0);
    EXPECT_FALSE(cellsim::classic::outside_city(towers[index].position));
  }
}

TEST(ClassicMovementTest, MovesThreeUnitsInTheRequestedDirection) {
  const cellsim::classic::Position start{100.0, 100.0};
  const auto east = cellsim::classic::move_vehicle(start, 0.0);
  const auto south = cellsim::classic::move_vehicle(start, 90.0);
  EXPECT_NEAR(east.x, 103.0, 1e-9);
  EXPECT_NEAR(east.y, 100.0, 1e-9);
  EXPECT_NEAR(south.x, 100.0, 1e-9);
  EXPECT_NEAR(south.y, 103.0, 1e-9);
}

TEST(ClassicCoverageTest, IncludesTheBoundaryAndRejectsBeyondIt) {
  const cellsim::classic::TowerDefinition tower{
      .id = "tower", .position = {100.0, 100.0}, .radius = 50.0, .port = 6'000};
  EXPECT_TRUE(cellsim::classic::within_coverage({150.0, 100.0}, tower));
  EXPECT_FALSE(cellsim::classic::within_coverage({150.01, 100.0}, tower));
}
