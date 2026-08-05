#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "cellsim/core/result.hpp"

namespace cellsim::model {

/// Two-dimensional position measured in simulation metres/units.
struct Position {
  double x_m{};
  double y_m{};
};

/// A timestamped point on a deterministic client path.
struct Waypoint {
  std::int64_t at_ms{};
  Position position;
};

/// Piecewise-linear path with clamped start and end positions.
class Trajectory {
 public:
  /// Validates and owns an ordered waypoint sequence.
  [[nodiscard]] static core::Result<Trajectory> create(std::vector<Waypoint> waypoints);

  /// Interpolates the position at logical simulation time.
  [[nodiscard]] Position position_at(std::int64_t simulation_time_ms) const noexcept;
  /// Returns the validated immutable waypoint sequence.
  [[nodiscard]] std::span<const Waypoint> waypoints() const noexcept;

 private:
  explicit Trajectory(std::vector<Waypoint> waypoints);

  std::vector<Waypoint> waypoints_;
};

}  // namespace cellsim::model
