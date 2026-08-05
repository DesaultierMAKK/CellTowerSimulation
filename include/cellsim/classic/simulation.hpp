#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cellsim::classic {

inline constexpr double kCityWidth = 800.0;
inline constexpr double kCityHeight = 600.0;
inline constexpr double kVehicleSpeed = 3.0;
inline constexpr double kVehicleTurnDegrees = 5.0;
inline constexpr std::size_t kTowerCount = 7;
inline constexpr std::size_t kTowerCapacity = 10;
inline constexpr std::uint16_t kTowerBasePort = 6'000;
inline constexpr std::uint16_t kTelemetryPort = 6'099;
inline constexpr std::int64_t kShutdownSeconds = 20;

struct Position {
  double x{};
  double y{};
};

struct TowerDefinition {
  std::string id;
  Position position;
  double radius{};
  std::uint16_t port{};
};

[[nodiscard]] std::vector<TowerDefinition> default_towers();
[[nodiscard]] bool within_coverage(Position vehicle, const TowerDefinition& tower) noexcept;
[[nodiscard]] Position move_vehicle(Position position, double direction_degrees) noexcept;
[[nodiscard]] bool outside_city(Position position) noexcept;

int run_simulator(int argc, char* argv[]);
int run_vehicle(int argc, char* argv[]);
int run_generator(int argc, char* argv[]);
int run_stop(int argc, char* argv[]);

}  // namespace cellsim::classic
