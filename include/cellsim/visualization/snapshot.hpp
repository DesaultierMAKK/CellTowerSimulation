#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cellsim::visualization {

/// Renderer-independent point measured in simulation units.
struct WorldPoint {
  double x_units{};
  double y_units{};
};

/// Connection state used for pure presentation styling.
enum class ClientConnectionState : std::uint8_t {
  disconnected,
  connected,
};

/// Immutable tower state published to the renderer.
struct TowerVisualState {
  std::string id;
  WorldPoint position;
  std::size_t active_clients{};
  std::size_t capacity{};
  bool available{};
  double coverage_radius_units{};
};

/// Immutable client position and connectivity state published to the renderer.
struct ClientVisualState {
  std::string id;
  WorldPoint position;
  ClientConnectionState connection_state{ClientConnectionState::disconnected};
  std::optional<std::string> serving_tower_id;
  bool handover_in_progress{};
};

/// Complete renderer input for one logical simulation instant.
struct SimulationSnapshot {
  std::int64_t simulation_time_ms{};
  std::vector<TowerVisualState> towers;
  std::vector<ClientVisualState> clients;
};

}  // namespace cellsim::visualization
