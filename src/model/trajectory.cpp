#include "cellsim/model/trajectory.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cellsim::model {

core::Result<Trajectory> Trajectory::create(std::vector<Waypoint> waypoints) {
  if (waypoints.size() < 2) {
    return core::Result<Trajectory>::failure(core::make_error(
        core::ErrorCode::invalid_argument, "Trajectory requires at least two waypoints"));
  }
  if (waypoints.front().at_ms != 0) {
    return core::Result<Trajectory>::failure(core::make_error(
        core::ErrorCode::invalid_argument, "Trajectory must begin at simulation time zero"));
  }

  for (std::size_t index = 0; index < waypoints.size(); ++index) {
    const Waypoint& waypoint = waypoints[index];
    if (waypoint.at_ms < 0 || !std::isfinite(waypoint.position.x_m) ||
        !std::isfinite(waypoint.position.y_m)) {
      return core::Result<Trajectory>::failure(core::make_error(
          core::ErrorCode::invalid_argument, "Trajectory contains invalid time or coordinate"));
    }
    if (index > 0 && waypoint.at_ms <= waypoints[index - 1].at_ms) {
      return core::Result<Trajectory>::failure(core::make_error(
          core::ErrorCode::invalid_argument, "Trajectory times must be strictly increasing"));
    }
  }
  return core::Result<Trajectory>::success(Trajectory(std::move(waypoints)));
}

Position Trajectory::position_at(const std::int64_t simulation_time_ms) const noexcept {
  if (simulation_time_ms <= waypoints_.front().at_ms) {
    return waypoints_.front().position;
  }
  if (simulation_time_ms >= waypoints_.back().at_ms) {
    return waypoints_.back().position;
  }

  const auto upper = std::upper_bound(
      waypoints_.begin(), waypoints_.end(), simulation_time_ms,
      [](const std::int64_t time, const Waypoint& waypoint) { return time < waypoint.at_ms; });
  const Waypoint& next = *upper;
  const Waypoint& previous = *(upper - 1);
  const double elapsed = static_cast<double>(simulation_time_ms - previous.at_ms);
  const double duration = static_cast<double>(next.at_ms - previous.at_ms);
  const double fraction = elapsed / duration;
  return Position{
      .x_m = previous.position.x_m + (next.position.x_m - previous.position.x_m) * fraction,
      .y_m = previous.position.y_m + (next.position.y_m - previous.position.y_m) * fraction,
  };
}

std::span<const Waypoint> Trajectory::waypoints() const noexcept { return waypoints_; }

Trajectory::Trajectory(std::vector<Waypoint> waypoints) : waypoints_(std::move(waypoints)) {}

}  // namespace cellsim::model
