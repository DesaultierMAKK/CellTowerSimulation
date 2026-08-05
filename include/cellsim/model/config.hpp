#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "cellsim/core/id.hpp"
#include "cellsim/core/result.hpp"
#include "cellsim/model/signal.hpp"
#include "cellsim/model/trajectory.hpp"

namespace cellsim::model {

/// Global deterministic runtime settings for one scenario.
struct SimulationSettings {
  std::string name;
  std::int64_t duration_ms{};
  std::int64_t tick_ms{};
  std::uint64_t seed{};
  double realtime_factor{};
};

/// Controller endpoint and timeout settings.
struct ControllerSettings {
  std::string host;
  std::uint16_t port{};
  std::int64_t heartbeat_interval_ms{};
  std::int64_t heartbeat_timeout_ms{};
  std::int64_t rpc_timeout_ms{};
  std::int64_t transfer_timeout_ms{};
};

/// Fixed tower configuration in world coordinates.
struct TowerConfig {
  core::TowerId id;
  std::string host;
  std::uint16_t port{};
  Position position;
  double tx_power_dbm{};
  std::size_t capacity{};
};

/// Mobile client traffic interval and deterministic path.
struct ClientConfig {
  core::ClientId id;
  std::int64_t traffic_interval_ms{};
  Trajectory trajectory;
};

/// Supported scheduled fault kinds.
enum class FaultType {
  tower_outage,
};

/// One scheduled deterministic simulation fault.
struct FaultConfig {
  std::int64_t at_ms{};
  FaultType type{FaultType::tower_outage};
  core::TowerId tower_id;
  std::int64_t duration_ms{};
};

/// Fully validated schema version 1 scenario.
struct Scenario {
  std::uint32_t schema_version{};
  SimulationSettings simulation;
  ControllerSettings controller;
  RadioParameters radio;
  std::vector<TowerConfig> towers;
  std::vector<ClientConfig> clients;
  std::vector<FaultConfig> faults;
};

/// Parsed scenario plus non-fatal permissive-mode warnings.
struct ScenarioParseResult {
  Scenario scenario;
  std::vector<std::string> warnings;
};

/// Parses and semantically validates scenario JSON text.
[[nodiscard]] core::Result<ScenarioParseResult> parse_scenario(std::string_view json_text,
                                                               bool strict_config = false);
/// Loads a bounded scenario file and delegates to the strict parser.
[[nodiscard]] core::Result<ScenarioParseResult> load_scenario(const std::filesystem::path& path,
                                                              bool strict_config = false);

}  // namespace cellsim::model
