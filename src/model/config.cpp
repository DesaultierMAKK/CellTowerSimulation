#include "cellsim/model/config.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <nlohmann/json.hpp>
#include <sstream>
#include <unordered_set>
#include <utility>

#include "cellsim/net/endpoint.hpp"

namespace cellsim::model {
namespace {

using Json = nlohmann::json;

core::Error config_error(std::string message) {
  return core::make_error(core::ErrorCode::invalid_argument, std::move(message));
}

core::Result<void> check_keys(const Json& object,
                              const std::initializer_list<std::string_view> allowed,
                              const std::string_view path, const bool strict,
                              std::vector<std::string>& warnings) {
  if (!object.is_object()) {
    return core::Result<void>::failure(config_error(std::string(path) + " must be an object"));
  }
  for (const auto& [key, value] : object.items()) {
    static_cast<void>(value);
    if (std::ranges::find(allowed, key) != allowed.end()) {
      continue;
    }
    std::string message = "Unknown configuration field: " + std::string(path) + "." + key;
    if (strict) {
      return core::Result<void>::failure(config_error(std::move(message)));
    }
    warnings.push_back(std::move(message));
  }
  return core::Result<void>::success();
}

core::Result<const Json*> required(const Json& object, const char* key, const char* path) {
  const auto iterator = object.find(key);
  if (iterator == object.end()) {
    return core::Result<const Json*>::failure(
        config_error(std::string(path) + " is missing required field " + key));
  }
  return core::Result<const Json*>::success(&*iterator);
}

core::Result<std::string> required_string(const Json& object, const char* key, const char* path) {
  const auto value = required(object, key, path);
  if (!value) {
    return core::Result<std::string>::failure(value.error());
  }
  if (!value.value()->is_string() || value.value()->get_ref<const std::string&>().empty()) {
    return core::Result<std::string>::failure(
        config_error(std::string(path) + "." + key + " must be a non-empty string"));
  }
  return core::Result<std::string>::success(value.value()->get<std::string>());
}

core::Result<std::int64_t> required_integer(
    const Json& object, const char* key, const char* path, const std::int64_t minimum,
    const std::int64_t maximum = std::numeric_limits<std::int64_t>::max()) {
  const auto value = required(object, key, path);
  if (!value) {
    return core::Result<std::int64_t>::failure(value.error());
  }
  if (!value.value()->is_number_integer()) {
    return core::Result<std::int64_t>::failure(
        config_error(std::string(path) + "." + key + " must be an integer"));
  }
  const std::int64_t number = value.value()->get<std::int64_t>();
  if (number < minimum || number > maximum) {
    return core::Result<std::int64_t>::failure(
        config_error(std::string(path) + "." + key + " is outside the allowed range"));
  }
  return core::Result<std::int64_t>::success(number);
}

core::Result<double> required_number(const Json& object, const char* key, const char* path) {
  const auto value = required(object, key, path);
  if (!value) {
    return core::Result<double>::failure(value.error());
  }
  if (!value.value()->is_number()) {
    return core::Result<double>::failure(
        config_error(std::string(path) + "." + key + " must be numeric"));
  }
  const double number = value.value()->get<double>();
  if (!std::isfinite(number)) {
    return core::Result<double>::failure(
        config_error(std::string(path) + "." + key + " must be finite"));
  }
  return core::Result<double>::success(number);
}

core::Result<std::uint16_t> required_port(const Json& object, const char* key, const char* path) {
  const auto value = required_integer(object, key, path, 1, 65'535);
  if (!value) {
    return core::Result<std::uint16_t>::failure(value.error());
  }
  return core::Result<std::uint16_t>::success(static_cast<std::uint16_t>(value.value()));
}

core::Result<Trajectory> parse_trajectory(const Json& path_json,
                                          const std::int64_t simulation_duration_ms,
                                          const bool strict, std::vector<std::string>& warnings,
                                          const std::string& path_name) {
  if (!path_json.is_array()) {
    return core::Result<Trajectory>::failure(config_error(path_name + " must be an array"));
  }
  std::vector<Waypoint> waypoints;
  waypoints.reserve(path_json.size());
  for (std::size_t index = 0; index < path_json.size(); ++index) {
    const Json& waypoint = path_json[index];
    const std::string item_path = path_name + "[" + std::to_string(index) + "]";
    const auto keys = check_keys(waypoint, {"at_ms", "x_m", "y_m"}, item_path, strict, warnings);
    if (!keys) {
      return core::Result<Trajectory>::failure(keys.error());
    }
    const auto at_ms = required_integer(waypoint, "at_ms", item_path.c_str(), 0);
    const auto x_m = required_number(waypoint, "x_m", item_path.c_str());
    const auto y_m = required_number(waypoint, "y_m", item_path.c_str());
    if (!at_ms) {
      return core::Result<Trajectory>::failure(at_ms.error());
    }
    if (!x_m) {
      return core::Result<Trajectory>::failure(x_m.error());
    }
    if (!y_m) {
      return core::Result<Trajectory>::failure(y_m.error());
    }
    if (at_ms.value() > simulation_duration_ms) {
      return core::Result<Trajectory>::failure(
          config_error(item_path + ".at_ms exceeds simulation duration"));
    }
    waypoints.push_back({.at_ms = at_ms.value(), .position = {x_m.value(), y_m.value()}});
  }
  return Trajectory::create(std::move(waypoints));
}

core::Result<ScenarioParseResult> parse_scenario_object(const Json& root, const bool strict) {
  if (!root.is_object()) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("Scenario root must be an object"));
  }
  std::vector<std::string> warnings;
  const auto root_keys = check_keys(
      root, {"schema_version", "simulation", "controller", "radio", "towers", "clients", "faults"},
      "scenario", strict, warnings);
  if (!root_keys) {
    return core::Result<ScenarioParseResult>::failure(root_keys.error());
  }

  const auto schema_version = required_integer(root, "schema_version", "scenario", 1, 1);
  const auto simulation_json = required(root, "simulation", "scenario");
  const auto controller_json = required(root, "controller", "scenario");
  const auto radio_json = required(root, "radio", "scenario");
  const auto towers_json = required(root, "towers", "scenario");
  const auto clients_json = required(root, "clients", "scenario");
  const auto faults_json = required(root, "faults", "scenario");
  if (!schema_version) {
    return core::Result<ScenarioParseResult>::failure(schema_version.error());
  }
  for (const auto* result : {&simulation_json, &controller_json, &radio_json, &towers_json,
                             &clients_json, &faults_json}) {
    if (!*result) {
      return core::Result<ScenarioParseResult>::failure(result->error());
    }
  }

  const Json& simulation = *simulation_json.value();
  const auto simulation_keys =
      check_keys(simulation, {"name", "duration_ms", "tick_ms", "seed", "realtime_factor"},
                 "simulation", strict, warnings);
  if (!simulation_keys) {
    return core::Result<ScenarioParseResult>::failure(simulation_keys.error());
  }
  const auto name = required_string(simulation, "name", "simulation");
  const auto duration = required_integer(simulation, "duration_ms", "simulation", 1);
  const auto tick = required_integer(simulation, "tick_ms", "simulation", 1);
  const auto seed = required_integer(simulation, "seed", "simulation", 0);
  const auto realtime = required_number(simulation, "realtime_factor", "simulation");
  if (!name || !duration || !tick || !seed || !realtime) {
    const core::Error& error = !name       ? name.error()
                               : !duration ? duration.error()
                               : !tick     ? tick.error()
                               : !seed     ? seed.error()
                                           : realtime.error();
    return core::Result<ScenarioParseResult>::failure(error);
  }
  if (tick.value() > duration.value() || realtime.value() < 0.0) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("simulation timing or realtime_factor is invalid"));
  }

  const Json& controller = *controller_json.value();
  const auto controller_keys =
      check_keys(controller,
                 {"host", "port", "heartbeat_interval_ms", "heartbeat_timeout_ms", "rpc_timeout_ms",
                  "transfer_timeout_ms"},
                 "controller", strict, warnings);
  if (!controller_keys) {
    return core::Result<ScenarioParseResult>::failure(controller_keys.error());
  }
  const auto controller_host = required_string(controller, "host", "controller");
  const auto controller_port = required_port(controller, "port", "controller");
  const auto heartbeat_interval =
      required_integer(controller, "heartbeat_interval_ms", "controller", 1);
  const auto heartbeat_timeout =
      required_integer(controller, "heartbeat_timeout_ms", "controller", 1);
  const auto rpc_timeout = required_integer(controller, "rpc_timeout_ms", "controller", 1);
  const auto transfer_timeout =
      required_integer(controller, "transfer_timeout_ms", "controller", 1);
  if (!controller_host || !controller_port || !heartbeat_interval || !heartbeat_timeout ||
      !rpc_timeout || !transfer_timeout) {
    const core::Error& error = !controller_host      ? controller_host.error()
                               : !controller_port    ? controller_port.error()
                               : !heartbeat_interval ? heartbeat_interval.error()
                               : !heartbeat_timeout  ? heartbeat_timeout.error()
                               : !rpc_timeout        ? rpc_timeout.error()
                                                     : transfer_timeout.error();
    return core::Result<ScenarioParseResult>::failure(error);
  }
  if (heartbeat_timeout.value() <= heartbeat_interval.value() ||
      !net::Ipv4Endpoint::create(controller_host.value(), controller_port.value())) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("controller heartbeat timing or IPv4 endpoint is invalid"));
  }

  const Json& radio = *radio_json.value();
  const auto radio_keys = check_keys(
      radio,
      {"reference_distance_m", "reference_path_loss_db", "path_loss_exponent", "load_penalty_db",
       "hysteresis_db", "time_to_trigger_ms", "minimum_usable_rsrp_dbm", "ping_pong_guard_ms"},
      "radio", strict, warnings);
  if (!radio_keys) {
    return core::Result<ScenarioParseResult>::failure(radio_keys.error());
  }
  const auto reference_distance = required_number(radio, "reference_distance_m", "radio");
  const auto reference_loss = required_number(radio, "reference_path_loss_db", "radio");
  const auto path_loss_exponent = required_number(radio, "path_loss_exponent", "radio");
  const auto load_penalty = required_number(radio, "load_penalty_db", "radio");
  const auto hysteresis = required_number(radio, "hysteresis_db", "radio");
  const auto time_to_trigger = required_integer(radio, "time_to_trigger_ms", "radio", 0);
  const auto minimum_rsrp = required_number(radio, "minimum_usable_rsrp_dbm", "radio");
  const auto ping_pong_guard = required_integer(radio, "ping_pong_guard_ms", "radio", 0);
  if (!reference_distance || !reference_loss || !path_loss_exponent || !load_penalty ||
      !hysteresis || !time_to_trigger || !minimum_rsrp || !ping_pong_guard) {
    return core::Result<ScenarioParseResult>::failure(config_error("radio field is invalid"));
  }
  RadioParameters radio_parameters{
      .reference_distance_m = reference_distance.value(),
      .reference_path_loss_db = reference_loss.value(),
      .path_loss_exponent = path_loss_exponent.value(),
      .load_penalty_db = load_penalty.value(),
      .hysteresis_db = hysteresis.value(),
      .time_to_trigger_ms = time_to_trigger.value(),
      .minimum_usable_rsrp_dbm = minimum_rsrp.value(),
      .ping_pong_guard_ms = ping_pong_guard.value(),
  };
  const auto radio_validation = validate_radio_parameters(radio_parameters);
  if (!radio_validation) {
    return core::Result<ScenarioParseResult>::failure(radio_validation.error());
  }

  if (!towers_json.value()->is_array() || towers_json.value()->empty()) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("towers must be a non-empty array"));
  }
  std::vector<TowerConfig> towers;
  std::unordered_set<std::string> tower_ids;
  std::unordered_set<std::uint16_t> ports{controller_port.value()};
  for (std::size_t index = 0; index < towers_json.value()->size(); ++index) {
    const Json& tower = (*towers_json.value())[index];
    const std::string path = "towers[" + std::to_string(index) + "]";
    const auto keys =
        check_keys(tower, {"id", "host", "port", "x_m", "y_m", "tx_power_dbm", "capacity"}, path,
                   strict, warnings);
    if (!keys) {
      return core::Result<ScenarioParseResult>::failure(keys.error());
    }
    const auto id_text = required_string(tower, "id", path.c_str());
    const auto host = required_string(tower, "host", path.c_str());
    const auto port = required_port(tower, "port", path.c_str());
    const auto x_m = required_number(tower, "x_m", path.c_str());
    const auto y_m = required_number(tower, "y_m", path.c_str());
    const auto tx_power = required_number(tower, "tx_power_dbm", path.c_str());
    const auto capacity = required_integer(tower, "capacity", path.c_str(), 1, 1'000);
    if (!id_text || !host || !port || !x_m || !y_m || !tx_power || !capacity) {
      return core::Result<ScenarioParseResult>::failure(config_error(path + " is invalid"));
    }
    const auto id = core::TowerId::parse(id_text.value());
    if (!id || !tower_ids.insert(id_text.value()).second || !ports.insert(port.value()).second ||
        !net::Ipv4Endpoint::create(host.value(), port.value())) {
      return core::Result<ScenarioParseResult>::failure(
          config_error(path + " has an invalid or duplicate ID, port, or endpoint"));
    }
    towers.push_back(TowerConfig{
        .id = id.value(),
        .host = host.value(),
        .port = port.value(),
        .position = {.x_m = x_m.value(), .y_m = y_m.value()},
        .tx_power_dbm = tx_power.value(),
        .capacity = static_cast<std::size_t>(capacity.value()),
    });
  }

  if (!clients_json.value()->is_array() || clients_json.value()->empty()) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("clients must be a non-empty array"));
  }
  std::vector<ClientConfig> clients;
  std::unordered_set<std::string> client_ids;
  for (std::size_t index = 0; index < clients_json.value()->size(); ++index) {
    const Json& client = (*clients_json.value())[index];
    const std::string path = "clients[" + std::to_string(index) + "]";
    const auto keys =
        check_keys(client, {"id", "traffic_interval_ms", "path"}, path, strict, warnings);
    if (!keys) {
      return core::Result<ScenarioParseResult>::failure(keys.error());
    }
    const auto id_text = required_string(client, "id", path.c_str());
    const auto traffic_interval = required_integer(client, "traffic_interval_ms", path.c_str(), 1);
    const auto path_json = required(client, "path", path.c_str());
    if (!id_text || !traffic_interval || !path_json) {
      return core::Result<ScenarioParseResult>::failure(config_error(path + " is invalid"));
    }
    const auto id = core::ClientId::parse(id_text.value());
    auto trajectory =
        parse_trajectory(*path_json.value(), duration.value(), strict, warnings, path + ".path");
    if (!id || !client_ids.insert(id_text.value()).second || !trajectory) {
      return core::Result<ScenarioParseResult>::failure(
          config_error(path + " has an invalid ID or trajectory"));
    }
    clients.push_back(ClientConfig{
        .id = id.value(),
        .traffic_interval_ms = traffic_interval.value(),
        .trajectory = std::move(trajectory).value(),
    });
  }

  if (!faults_json.value()->is_array()) {
    return core::Result<ScenarioParseResult>::failure(config_error("faults must be an array"));
  }
  std::vector<FaultConfig> faults;
  for (std::size_t index = 0; index < faults_json.value()->size(); ++index) {
    const Json& fault = (*faults_json.value())[index];
    const std::string path = "faults[" + std::to_string(index) + "]";
    const auto keys =
        check_keys(fault, {"at_ms", "type", "tower_id", "duration_ms"}, path, strict, warnings);
    if (!keys) {
      return core::Result<ScenarioParseResult>::failure(keys.error());
    }
    const auto at_ms = required_integer(fault, "at_ms", path.c_str(), 0);
    const auto type = required_string(fault, "type", path.c_str());
    const auto tower_id_text = required_string(fault, "tower_id", path.c_str());
    const auto fault_duration = required_integer(fault, "duration_ms", path.c_str(), 1);
    if (!at_ms || !type || !tower_id_text || !fault_duration || type.value() != "tower_outage" ||
        at_ms.value() >= duration.value() ||
        fault_duration.value() > duration.value() - at_ms.value() ||
        !tower_ids.contains(tower_id_text.value())) {
      return core::Result<ScenarioParseResult>::failure(config_error(path + " is invalid"));
    }
    const auto tower_id = core::TowerId::parse(tower_id_text.value());
    if (!tower_id) {
      return core::Result<ScenarioParseResult>::failure(tower_id.error());
    }
    faults.push_back(FaultConfig{
        .at_ms = at_ms.value(),
        .type = FaultType::tower_outage,
        .tower_id = tower_id.value(),
        .duration_ms = fault_duration.value(),
    });
  }

  return core::Result<ScenarioParseResult>::success(ScenarioParseResult{
      .scenario =
          Scenario{
              .schema_version = static_cast<std::uint32_t>(schema_version.value()),
              .simulation =
                  SimulationSettings{
                      .name = name.value(),
                      .duration_ms = duration.value(),
                      .tick_ms = tick.value(),
                      .seed = static_cast<std::uint64_t>(seed.value()),
                      .realtime_factor = realtime.value(),
                  },
              .controller =
                  ControllerSettings{
                      .host = controller_host.value(),
                      .port = controller_port.value(),
                      .heartbeat_interval_ms = heartbeat_interval.value(),
                      .heartbeat_timeout_ms = heartbeat_timeout.value(),
                      .rpc_timeout_ms = rpc_timeout.value(),
                      .transfer_timeout_ms = transfer_timeout.value(),
                  },
              .radio = radio_parameters,
              .towers = std::move(towers),
              .clients = std::move(clients),
              .faults = std::move(faults),
          },
      .warnings = std::move(warnings),
  });
}

}  // namespace

core::Result<ScenarioParseResult> parse_scenario(const std::string_view json_text,
                                                 const bool strict_config) {
  try {
    const Json root = Json::parse(json_text, nullptr, false);
    if (root.is_discarded()) {
      return core::Result<ScenarioParseResult>::failure(config_error("Scenario is invalid JSON"));
    }
    return parse_scenario_object(root, strict_config);
  } catch (const Json::exception& exception) {
    return core::Result<ScenarioParseResult>::failure(
        config_error(std::string("Scenario JSON error: ") + exception.what()));
  }
}

core::Result<ScenarioParseResult> load_scenario(const std::filesystem::path& path,
                                                const bool strict_config) {
  constexpr std::uintmax_t kMaximumScenarioBytes = 1U << 20U;
  std::error_code size_error;
  const std::uintmax_t file_size = std::filesystem::file_size(path, size_error);
  if (size_error || file_size > kMaximumScenarioBytes) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("Scenario is missing or exceeds the 1 MiB limit: " + path.string()));
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("Unable to open scenario: " + path.string()));
  }
  std::ostringstream contents;
  contents << input.rdbuf();
  if (!input.good() && !input.eof()) {
    return core::Result<ScenarioParseResult>::failure(
        config_error("Unable to read scenario: " + path.string()));
  }
  return parse_scenario(contents.str(), strict_config);
}

}  // namespace cellsim::model
