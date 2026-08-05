#include <atomic>
#include <barrier>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "cellsim/controller/server.hpp"
#include "cellsim/controller/state.hpp"
#include "cellsim/core/id.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/message.hpp"

namespace {

using cellsim::controller::ControllerState;
using cellsim::controller::HandoverGrant;
using cellsim::controller::TowerRegistration;

int fail(const std::string_view message) {
  std::cerr << "Phase 3 smoke failure: " << message << '\n';
  return 1;
}

cellsim::controller::IdentifierGenerator deterministic_identifiers() {
  auto counter = std::make_shared<std::atomic<std::uint64_t>>(1);
  return [counter](const std::string_view prefix) {
    return cellsim::core::Result<std::string>::success(std::string(prefix) + '-' +
                                                       std::to_string(counter->fetch_add(1)));
  };
}

TowerRegistration tower(const std::string& id, const std::uint16_t port,
                        const std::size_t capacity) {
  return TowerRegistration{
      .tower_id = id,
      .host = "127.0.0.1",
      .port = port,
      .position = {.x_m = static_cast<double>(port), .y_m = 0.0},
      .tx_power_dbm = 43.0,
      .capacity = capacity,
  };
}

bool test_state_race_and_token_lifecycle() {
  ControllerState state(deterministic_identifiers());
  if (!state.register_tower(tower("tower-a", 6001, 10), 0) ||
      !state.register_tower(tower("tower-b", 6002, 1), 0) ||
      !state.register_tower(tower("tower-c", 6003, 1), 0)) {
    return false;
  }

  const auto first = state.create_session("client-1", 0);
  const auto second = state.create_session("client-2", 0);
  if (!first || !second ||
      !state.activate_session(first.value().session_id, first.value().session_token, "tower-a",
                              4) ||
      !state.activate_session(second.value().session_id, second.value().session_token, "tower-a",
                              7)) {
    return false;
  }

  std::barrier start_line(3);
  std::mutex grants_mutex;
  std::vector<std::pair<std::string, HandoverGrant>> grants;
  const auto contender = [&](const cellsim::controller::SessionCreated& session,
                             const std::uint64_t sequence) {
    start_line.arrive_and_wait();
    auto result = state.request_handover(session.session_id, session.session_token, "tower-a",
                                         "tower-b", -90.0, -70.0, 3.0, sequence, 100, 500);
    if (result) {
      std::scoped_lock lock(grants_mutex);
      grants.emplace_back(session.session_id, result.value());
    }
  };
  std::jthread first_thread(contender, first.value(), 4);
  std::jthread second_thread(contender, second.value(), 7);
  start_line.arrive_and_wait();
  first_thread.join();
  second_thread.join();

  const auto target_before = state.tower("tower-b");
  if (grants.size() != 1 || !target_before || target_before->active_clients != 0 ||
      target_before->reserved_slots != 1 ||
      target_before->active_clients + target_before->reserved_slots >
          target_before->registration.capacity) {
    return false;
  }

  const std::string winner_session = grants.front().first;
  const HandoverGrant& grant = grants.front().second;
  const auto validated =
      state.validate_handover(winner_session, grant.transfer_token, "tower-b", 200);
  const auto duplicate =
      state.validate_handover(winner_session, grant.transfer_token, "tower-b", 201);
  const auto wrong_target =
      state.validate_handover(winner_session, grant.transfer_token, "tower-c", 201);
  const auto target_after = state.tower("tower-b");
  if (!validated || !duplicate || wrong_target ||
      validated.value().next_seq != duplicate.value().next_seq || !target_after ||
      target_after->active_clients != 1 || target_after->reserved_slots != 0) {
    return false;
  }

  const auto third = state.create_session("client-3", 0);
  if (!third || !state.activate_session(third.value().session_id, third.value().session_token,
                                        "tower-a", 10)) {
    return false;
  }
  const auto expiring =
      state.request_handover(third.value().session_id, third.value().session_token, "tower-a",
                             "tower-c", -90.0, -60.0, 3.0, 10, 300, 25);
  if (!expiring || state.expire_reservations(325) != 1 ||
      state.validate_handover(third.value().session_id, expiring.value().transfer_token, "tower-c",
                              326)) {
    return false;
  }
  const auto after_expiry = state.tower("tower-c");
  const auto third_session = state.session(third.value().session_id);
  if (!after_expiry || after_expiry->reserved_slots != 0 || !third_session ||
      third_session->state != cellsim::controller::SessionState::active) {
    return false;
  }

  const auto cancellable =
      state.request_handover(third.value().session_id, third.value().session_token, "tower-a",
                             "tower-c", -90.0, -60.0, 3.0, 11, 400, 100);
  if (!cancellable ||
      !state.cancel_reservation(third.value().session_id, cancellable.value().transfer_token) ||
      !state.cancel_reservation(third.value().session_id, cancellable.value().transfer_token)) {
    return false;
  }
  const auto sequence_replay =
      state.activate_session(third.value().session_id, third.value().session_token, "tower-a", 9);
  const auto recovering =
      state.begin_recovery(third.value().session_id, third.value().session_token, 11);
  const auto reattached =
      state.activate_session(third.value().session_id, third.value().session_token, "tower-a", 11);
  const auto closed = state.close_session(third.value().session_id, third.value().session_token);
  const auto replacement = state.create_session("client-3", 500);
  return !sequence_replay && recovering &&
         recovering.value().state == cellsim::controller::SessionState::recovering && reattached &&
         closed && replacement && state.tower("tower-c")->reserved_slots == 0;
}

bool test_liveness_state() {
  ControllerState state(deterministic_identifiers());
  if (!state.register_tower(tower("tower-live", 6101, 2), 100)) {
    return false;
  }
  const auto session = state.create_session("client-live", 100);
  if (!session || !state.activate_session(session.value().session_id, session.value().session_token,
                                          "tower-live", 2)) {
    return false;
  }
  if (state.discover(150, 100).size() != 1 || state.expire_liveness(201, 100) != 1 ||
      !state.discover(201, 100).empty()) {
    return false;
  }
  const auto recovering = state.session(session.value().session_id);
  if (!recovering || recovering->state != cellsim::controller::SessionState::recovering) {
    return false;
  }
  const auto heartbeat = state.heartbeat("tower-live", 0, 202);
  return heartbeat && state.discover(202, 100).size() == 1;
}

std::optional<cellsim::protocol::Envelope> rpc(const cellsim::net::Ipv4Endpoint& endpoint,
                                               const cellsim::protocol::MessageType type,
                                               nlohmann::json payload,
                                               const std::uint64_t request_number) {
  auto created = cellsim::net::Socket::create_tcp_ipv4();
  if (!created) {
    return std::nullopt;
  }
  cellsim::net::Socket socket = std::move(created).value();
  if (!cellsim::net::connect(socket, endpoint)) {
    return std::nullopt;
  }
  const std::string id = "request-" + std::to_string(request_number);
  const cellsim::protocol::Envelope request{
      .protocol_version = cellsim::protocol::kProtocolVersion,
      .type = type,
      .message_id = cellsim::core::MessageId::parse(id).value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 0,
      .payload = std::move(payload),
  };
  if (!cellsim::protocol::write_envelope(socket, request)) {
    return std::nullopt;
  }
  auto reply = cellsim::protocol::read_envelope(socket);
  if (!reply || !reply.value().correlation_id ||
      reply.value().correlation_id->value() != request.message_id.value()) {
    return std::nullopt;
  }
  return std::move(reply).value();
}

bool test_loopback_controller_service() {
  cellsim::controller::ControllerServer server(
      cellsim::controller::ControllerServerConfig{
          .endpoint = cellsim::net::Ipv4Endpoint::loopback(0),
          .heartbeat_interval_ms = 50,
          .heartbeat_timeout_ms = 100,
          .transfer_timeout_ms = 500,
          .handover_hysteresis_db = 3.0,
          .maximum_connections = 16,
          .listen_backlog = 8,
      },
      deterministic_identifiers());
  if (!server.start()) {
    return false;
  }
  const auto endpoint = server.bound_endpoint();
  if (!endpoint || endpoint->address() != "127.0.0.1" || endpoint->port() == 0) {
    return false;
  }

  const auto registration = rpc(*endpoint, cellsim::protocol::MessageType::tower_register,
                                {{"id", "tower-net"},
                                 {"host", "127.0.0.1"},
                                 {"port", 6201},
                                 {"x_m", 10.0},
                                 {"y_m", 20.0},
                                 {"tx_power_dbm", 43.0},
                                 {"capacity", 4}},
                                1);
  const auto discovered = rpc(*endpoint, cellsim::protocol::MessageType::discover,
                              {{"client_id", "client-net"}, {"x_m", 0.0}, {"y_m", 0.0}}, 2);
  if (!registration || registration->type != cellsim::protocol::MessageType::tower_registered ||
      !discovered || discovered->type != cellsim::protocol::MessageType::discover_result ||
      discovered->payload.at("towers").size() != 1) {
    return false;
  }

  static_cast<void>(server.state().expire_liveness(1'000, 100));
  const auto unavailable = rpc(*endpoint, cellsim::protocol::MessageType::discover,
                               {{"client_id", "client-net"}, {"x_m", 0.0}, {"y_m", 0.0}}, 3);
  const auto heartbeat = rpc(*endpoint, cellsim::protocol::MessageType::tower_heartbeat,
                             {{"tower_id", "tower-net"}, {"active_clients", 0}}, 4);
  const auto recovered = rpc(*endpoint, cellsim::protocol::MessageType::discover,
                             {{"client_id", "client-net"}, {"x_m", 0.0}, {"y_m", 0.0}}, 5);
  server.stop();
  return unavailable && unavailable->payload.at("towers").empty() && heartbeat &&
         heartbeat->type == cellsim::protocol::MessageType::heartbeat_ack && recovered &&
         recovered->payload.at("towers").size() == 1 && !server.running();
}

}  // namespace

int main() {
  if (!test_state_race_and_token_lifecycle()) {
    return fail("state race, capacity, sequence, or transfer lifecycle failed");
  }
  if (!test_liveness_state()) {
    return fail("tower liveness expiry or recovery failed");
  }
  if (!test_loopback_controller_service()) {
    return fail("controller framed-JSON loopback service failed");
  }
  return 0;
}
