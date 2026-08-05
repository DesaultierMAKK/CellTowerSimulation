#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "cellsim/client/mobile_client.hpp"
#include "cellsim/controller/client.hpp"
#include "cellsim/controller/server.hpp"
#include "cellsim/controller/state.hpp"
#include "cellsim/core/id.hpp"
#include "cellsim/model/handover.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/io.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/frame.hpp"
#include "cellsim/protocol/message.hpp"
#include "cellsim/tower/server.hpp"

namespace {

int fail(const std::string_view message) {
  std::cerr << "Phase 5 smoke failure: " << message << '\n';
  return 1;
}

cellsim::controller::TowerRegistration registration(const std::string& id, const double x_m,
                                                    const std::size_t capacity) {
  return {
      .tower_id = id,
      .host = "127.0.0.1",
      .port = 0,
      .position = {.x_m = x_m, .y_m = 0.0},
      .tx_power_dbm = 43.0,
      .capacity = capacity,
  };
}

std::optional<cellsim::controller::TowerRecord> find_tower(
    const std::vector<cellsim::controller::TowerRecord>& towers, const std::string_view id) {
  for (const auto& tower : towers) {
    if (tower.registration.tower_id == id) {
      return tower;
    }
  }
  return std::nullopt;
}

bool send_replayed_attach(const cellsim::controller::TowerRecord& target,
                          const std::string_view session_id, const std::string_view transfer_token,
                          const std::uint64_t last_acked_seq) {
  auto created = cellsim::net::Socket::create_tcp_ipv4();
  if (!created) {
    return false;
  }
  cellsim::net::Socket socket = std::move(created).value();
  const auto endpoint =
      cellsim::net::Ipv4Endpoint::create(target.registration.host, target.registration.port);
  if (!endpoint || !cellsim::net::connect(socket, endpoint.value())) {
    return false;
  }
  const cellsim::protocol::Envelope replay{
      .protocol_version = cellsim::protocol::kProtocolVersion,
      .type = cellsim::protocol::MessageType::handover_attach,
      .message_id = cellsim::core::MessageId::parse("replay-1").value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 0,
      .payload = {{"session_id", session_id},
                  {"transfer_token", transfer_token},
                  {"last_acked_seq", last_acked_seq}},
  };
  if (!cellsim::protocol::write_envelope(socket, replay)) {
    return false;
  }
  return !cellsim::protocol::read_envelope(socket);
}

bool test_data_handover_abort_and_replay() {
  cellsim::controller::ControllerServer controller({
      .endpoint = cellsim::net::Ipv4Endpoint::loopback(0),
      .heartbeat_interval_ms = 100,
      .heartbeat_timeout_ms = 1'000,
      .transfer_timeout_ms = 100,
      .handover_hysteresis_db = 3.0,
      .maximum_connections = 128,
      .listen_backlog = 64,
  });
  if (!controller.start()) {
    return false;
  }
  const auto controller_endpoint = controller.bound_endpoint();
  if (!controller_endpoint) {
    return false;
  }

  cellsim::tower::TowerServer tower_a({
      .registration = registration("tower-a", 0.0, 64),
      .controller_endpoint = *controller_endpoint,
      .heartbeat_interval_ms = 100,
      .maximum_connections = 128,
      .listen_backlog = 64,
  });
  cellsim::tower::TowerServer tower_b({
      .registration = registration("tower-b", 500.0, 64),
      .controller_endpoint = *controller_endpoint,
      .heartbeat_interval_ms = 100,
      .maximum_connections = 128,
      .listen_backlog = 64,
  });
  cellsim::tower::TowerServer tower_c({
      .registration = registration("tower-c", 1'000.0, 2),
      .controller_endpoint = *controller_endpoint,
      .heartbeat_interval_ms = 100,
      .maximum_connections = 8,
      .listen_backlog = 8,
  });
  if (!tower_a.start() || !tower_b.start() || !tower_c.start()) {
    return false;
  }

  cellsim::controller::ControllerClient control(*controller_endpoint);
  const auto discovered = control.discover("main-client", {.x_m = 0.0, .y_m = 0.0});
  if (!discovered || discovered.value().size() != 3) {
    return false;
  }
  const auto record_a = find_tower(discovered.value(), "tower-a");
  const auto record_b = find_tower(discovered.value(), "tower-b");
  const auto record_c = find_tower(discovered.value(), "tower-c");
  if (!record_a || !record_b || !record_c) {
    return false;
  }

  cellsim::client::MobileClient client("main-client", *controller_endpoint);
  if (!client.create_session() || !client.attach(*record_a)) {
    return false;
  }
  for (std::uint64_t sequence = 1; sequence <= 50; ++sequence) {
    const auto acknowledged = client.send_data("phase-five-payload");
    if (!acknowledged || acknowledged.value() != sequence) {
      return false;
    }
  }

  const std::vector<cellsim::model::TowerCandidate> candidates{
      {.tower_id = "tower-a",
       .rsrp_dbm = -90.0,
       .score_db = -90.0,
       .available = true,
       .active_clients = 1,
       .reserved_slots = 0,
       .capacity = 64},
      {.tower_id = "tower-b",
       .rsrp_dbm = -60.0,
       .score_db = -60.0,
       .available = true,
       .active_clients = 0,
       .reserved_slots = 0,
       .capacity = 64},
  };
  const cellsim::model::RadioParameters radio;
  const auto before_ttt = client.evaluate_handover(0, candidates, radio);
  const auto after_ttt = client.evaluate_handover(1'000, candidates, radio);
  if (!before_ttt || before_ttt.value().kind != cellsim::model::HandoverDecisionKind::none ||
      !after_ttt ||
      after_ttt.value().kind != cellsim::model::HandoverDecisionKind::request_handover) {
    return false;
  }

  const auto grant = client.request_handover(*record_b, -90.0, -60.0);
  if (!grant || !client.execute_handover("tower-b", grant.value(), 1'000) ||
      client.serving_tower_id() != "tower-b") {
    return false;
  }
  if (!send_replayed_attach(*record_b, client.session_id(), grant.value().transfer_token, 50) ||
      tower_b.active_clients() != 1) {
    return false;
  }
  for (std::uint64_t sequence = 51; sequence <= 100; ++sequence) {
    const auto acknowledged = client.send_data("continuous-payload");
    if (!acknowledged || acknowledged.value() != sequence) {
      return false;
    }
  }

  tower_c.stop();
  const auto abort_grant = client.request_handover(*record_c, -90.0, -50.0);
  if (!abort_grant || client.execute_handover("tower-c", abort_grant.value(), 2'000) ||
      client.serving_tower_id() != "tower-b") {
    return false;
  }
  const auto after_abort = client.send_data("source-still-active");
  if (!after_abort || after_abort.value() != 101) {
    return false;
  }
  static_cast<void>(controller.state().expire_reservations(1'000'000));
  const auto tower_c_state = controller.state().tower("tower-c");
  const auto session_state = controller.state().session(client.session_id());
  if (!tower_c_state || tower_c_state->reserved_slots != 0 || !session_state ||
      session_state->serving_tower_id != "tower-b") {
    return false;
  }
  return client.close() && client.last_acked_seq() == 101;
}

bool test_concurrent_clients_and_bounded_stop() {
  cellsim::controller::ControllerServer controller({});
  if (!controller.start()) {
    return false;
  }
  const auto controller_endpoint = controller.bound_endpoint();
  if (!controller_endpoint) {
    return false;
  }
  cellsim::tower::TowerServer tower({
      .registration = registration("tower-load", 0.0, 40),
      .controller_endpoint = *controller_endpoint,
      .heartbeat_interval_ms = 200,
      .maximum_connections = 64,
      .listen_backlog = 64,
  });
  if (!tower.start()) {
    return false;
  }
  cellsim::controller::ControllerClient control(*controller_endpoint);
  const auto discovered = control.discover("load-probe", {.x_m = 0.0, .y_m = 0.0});
  if (!discovered || discovered.value().size() != 1) {
    return false;
  }
  const auto target = discovered.value().front();

  auto malformed = cellsim::net::Socket::create_tcp_ipv4();
  const auto tower_endpoint = tower.bound_endpoint();
  if (!malformed || !tower_endpoint || !cellsim::net::connect(malformed.value(), *tower_endpoint)) {
    return false;
  }
  const auto oversized = cellsim::protocol::encode_body_length(65'537);
  if (!cellsim::net::send_all(malformed.value(), oversized)) {
    return false;
  }
  static_cast<void>(malformed.value().shutdown_both());

  std::atomic<std::size_t> successes{0};
  std::vector<std::jthread> clients;
  for (std::size_t index = 0; index < 25; ++index) {
    clients.emplace_back([&, index] {
      cellsim::client::MobileClient client("load-client-" + std::to_string(index),
                                           *controller_endpoint);
      if (!client.create_session() || !client.attach(target)) {
        return;
      }
      for (std::size_t message = 0; message < 5; ++message) {
        if (!client.send_data("load")) {
          return;
        }
      }
      if (client.close()) {
        ++successes;
      }
    });
  }
  for (std::jthread& thread : clients) {
    thread.join();
  }
  if (successes.load() != 25) {
    return false;
  }

  auto idle = cellsim::net::Socket::create_tcp_ipv4();
  if (!idle || !tower.bound_endpoint() ||
      !cellsim::net::connect(idle.value(), *tower.bound_endpoint())) {
    return false;
  }
  const auto before = std::chrono::steady_clock::now();
  tower.stop();
  const auto elapsed = std::chrono::steady_clock::now() - before;
  return elapsed < std::chrono::milliseconds(1'500) && !tower.running();
}

}  // namespace

int main() {
  if (!test_data_handover_abort_and_replay()) {
    return fail("DATA continuity, handover, replay, or abort recovery failed");
  }
  if (!test_concurrent_clients_and_bounded_stop()) {
    return fail("concurrent clients or bounded blocked-recv shutdown failed");
  }
  return 0;
}
