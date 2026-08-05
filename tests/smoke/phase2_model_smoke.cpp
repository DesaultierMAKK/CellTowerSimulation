#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "cellsim/app/application_cli.hpp"
#include "cellsim/model/config.hpp"
#include "cellsim/model/handover.hpp"
#include "cellsim/model/signal.hpp"
#include "cellsim/model/trajectory.hpp"
#include "cellsim/protocol/message.hpp"

namespace {

int fail(const std::string_view message) {
  std::cerr << "Phase 2 smoke failure: " << message << '\n';
  return 1;
}

bool close_to(const double actual, const double expected, const double tolerance = 1e-9) {
  return std::abs(actual - expected) <= tolerance;
}

std::string read_text(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

bool test_protocol_envelope() {
  const auto message_id = cellsim::core::MessageId::parse("msg-client-001");
  if (!message_id) {
    return false;
  }
  const cellsim::protocol::Envelope original{
      .protocol_version = 1,
      .type = cellsim::protocol::MessageType::session_create,
      .message_id = message_id.value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 250,
      .payload = {{"client_id", "client-01"}},
  };
  const auto serialized = cellsim::protocol::serialize_envelope(original);
  if (!serialized) {
    return false;
  }
  const auto parsed = cellsim::protocol::parse_envelope(serialized.value());
  if (!parsed || parsed.value().type != cellsim::protocol::MessageType::session_create ||
      parsed.value().message_id.value() != "msg-client-001" ||
      parsed.value().payload.at("client_id") != "client-01") {
    return false;
  }

  const auto bad_version = cellsim::protocol::parse_envelope(
      R"({"protocol_version":2,"type":"SESSION_CREATE","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{"client_id":"client-01"}})");
  const auto unknown_type = cellsim::protocol::parse_envelope(
      R"({"protocol_version":1,"type":"NOT_REAL","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{}})");
  const auto bad_payload = cellsim::protocol::parse_envelope(
      R"({"protocol_version":1,"type":"DATA","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{"session_id":"session-1"}})");
  const auto missing_correlation = cellsim::protocol::parse_envelope(
      R"({"protocol_version":1,"type":"DATA_ACK","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{"session_id":"session-1","seq":1}})");
  std::string nested = "0";
  for (int depth = 0; depth < 18; ++depth) {
    nested = "[" + nested + "]";
  }
  const std::string too_deep =
      R"({"protocol_version":1,"type":"PING","message_id":"msg-1","correlation_id":null,"sent_at_ms":0,"payload":{"nonce":)" +
      nested + "}}";
  return !bad_version && !unknown_type && !bad_payload && !missing_correlation &&
         !cellsim::protocol::parse_envelope(too_deep);
}

bool test_scenarios(const std::filesystem::path& repository_root) {
  for (const std::string_view name : {"demo.json", "capacity.json", "outage.json", "load.json"}) {
    const auto parsed = cellsim::model::load_scenario(repository_root / "configs" / name, true);
    if (!parsed || !parsed.value().warnings.empty() || parsed.value().scenario.towers.size() != 3 ||
        parsed.value().scenario.clients.empty()) {
      return false;
    }
  }

  const std::string demo_text = read_text(repository_root / "configs" / "demo.json");
  nlohmann::json modified = nlohmann::json::parse(demo_text);
  modified["unexpected"] = true;
  const auto permissive = cellsim::model::parse_scenario(modified.dump(), false);
  const auto strict = cellsim::model::parse_scenario(modified.dump(), true);
  if (!permissive || permissive.value().warnings.size() != 1 || strict) {
    return false;
  }

  modified = nlohmann::json::parse(demo_text);
  modified["towers"][1]["port"] = modified["towers"][0]["port"];
  if (cellsim::model::parse_scenario(modified.dump(), true)) {
    return false;
  }
  modified = nlohmann::json::parse(demo_text);
  modified["schema_version"] = 2;
  if (cellsim::model::parse_scenario(modified.dump(), true)) {
    return false;
  }
  modified = nlohmann::json::parse(demo_text);
  modified["clients"][0]["path"][1]["at_ms"] = 0;
  return !cellsim::model::parse_scenario(modified.dump(), true);
}

bool test_validate_cli(const std::filesystem::path& repository_root) {
  const std::string scenario_path = (repository_root / "configs" / "demo.json").string();
  const std::vector<std::string_view> arguments{"validate", "--scenario", scenario_path,
                                                "--strict-config"};
  std::ostringstream output;
  std::ostringstream error;
  const int status = cellsim::app::run_application_cli(arguments, output, error);
  return status == 0 && error.str().empty() &&
         output.str().find("Scenario valid: three-tower-handover") != std::string::npos &&
         output.str().find("Towers: 3 | Clients: 1 | Faults: 0") != std::string::npos;
}

bool test_trajectory_and_signal() {
  auto trajectory = cellsim::model::Trajectory::create({
      {.at_ms = 0, .position = {.x_m = 0.0, .y_m = 10.0}},
      {.at_ms = 1'000, .position = {.x_m = 100.0, .y_m = 30.0}},
  });
  if (!trajectory || trajectory.value().position_at(-1).x_m != 0.0 ||
      trajectory.value().position_at(1'500).x_m != 100.0) {
    return false;
  }
  const cellsim::model::Position midpoint = trajectory.value().position_at(500);
  if (!close_to(midpoint.x_m, 50.0) || !close_to(midpoint.y_m, 20.0)) {
    return false;
  }
  const auto invalid = cellsim::model::Trajectory::create({
      {.at_ms = 1, .position = {}},
      {.at_ms = 2, .position = {}},
  });
  if (invalid) {
    return false;
  }

  const cellsim::model::RadioParameters radio;
  const cellsim::model::TowerSignalInput tower{
      .position = {.x_m = 0.0, .y_m = 0.0},
      .tx_power_dbm = 30.0,
      .capacity = 10,
      .active_clients = 4,
      .reserved_slots = 1,
  };
  const auto signal = cellsim::model::calculate_signal({.x_m = 10.0, .y_m = 0.0}, tower, radio);
  auto invalid_tower = tower;
  invalid_tower.active_clients = 10;
  invalid_tower.reserved_slots = 1;
  return signal && !cellsim::model::calculate_signal({}, invalid_tower, radio) &&
         close_to(signal.value().distance_m, 10.0) && close_to(signal.value().path_loss_db, 59.4) &&
         close_to(signal.value().rsrp_dbm, -29.4) && close_to(signal.value().utilization, 0.5) &&
         close_to(signal.value().score_db, -32.4);
}

bool test_handover_decisions() {
  cellsim::model::RadioParameters radio;
  radio.time_to_trigger_ms = 1'000;
  radio.ping_pong_guard_ms = 3'000;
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
  const auto first = engine.evaluate(0, "tower-a", candidates, radio);
  const auto early = engine.evaluate(999, "tower-a", candidates, radio);
  const auto ready = engine.evaluate(1'000, "tower-a", candidates, radio);
  if (!first || !early || !ready ||
      first.value().kind != cellsim::model::HandoverDecisionKind::none ||
      early.value().kind != cellsim::model::HandoverDecisionKind::none ||
      ready.value().kind != cellsim::model::HandoverDecisionKind::request_handover ||
      ready.value().target_tower_id != "tower-b") {
    return false;
  }

  engine.record_success(1'000);
  const auto guard_start = engine.evaluate(1'100, "tower-a", candidates, radio);
  const auto guarded = engine.evaluate(2'100, "tower-a", candidates, radio);
  const auto guard_done = engine.evaluate(4'000, "tower-a", candidates, radio);
  if (!guard_start || !guarded || !guard_done ||
      guarded.value().kind != cellsim::model::HandoverDecisionKind::none ||
      guard_done.value().kind != cellsim::model::HandoverDecisionKind::request_handover) {
    return false;
  }

  const std::vector<cellsim::model::TowerCandidate> tie{
      candidates[1],
      {.tower_id = "tower-c",
       .rsrp_dbm = -70.0,
       .score_db = -70.0,
       .available = true,
       .active_clients = 0,
       .reserved_slots = 0,
       .capacity = 10},
  };
  cellsim::model::HandoverDecisionEngine recovery_engine;
  const auto attach = recovery_engine.evaluate(0, std::nullopt, tie, radio);
  const auto recovery = recovery_engine.evaluate(1, "tower-a", tie, radio, true);
  auto capacity_candidates = tie;
  capacity_candidates[0].active_clients = capacity_candidates[0].capacity;
  cellsim::model::HandoverDecisionEngine capacity_engine;
  const auto capacity_choice =
      capacity_engine.evaluate(0, std::nullopt, capacity_candidates, radio);
  return attach && recovery && capacity_choice &&
         attach.value().kind == cellsim::model::HandoverDecisionKind::attach &&
         attach.value().target_tower_id == "tower-b" &&
         recovery.value().kind == cellsim::model::HandoverDecisionKind::attach &&
         recovery.value().target_tower_id == "tower-b" &&
         capacity_choice.value().target_tower_id == "tower-c";
}

}  // namespace

int main(const int argc, char* argv[]) {
  const std::filesystem::path repository_root = argc > 1 ? argv[1] : ".";
  if (!test_protocol_envelope()) {
    return fail("protocol envelope validation failed");
  }
  if (!test_scenarios(repository_root)) {
    return fail("scenario parsing or semantic validation failed");
  }
  if (!test_validate_cli(repository_root)) {
    return fail("validate command failed");
  }
  if (!test_trajectory_and_signal()) {
    return fail("trajectory or signal calculation failed");
  }
  if (!test_handover_decisions()) {
    return fail("handover decision logic failed");
  }
  return 0;
}
