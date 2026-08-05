#include "cellsim/controller/client.hpp"

#include <atomic>
#include <optional>
#include <string>
#include <utility>

#include "cellsim/core/error.hpp"
#include "cellsim/core/id.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/message.hpp"

namespace cellsim::controller {
namespace {

core::Error controller_error(const protocol::Envelope& response) {
  std::string message = "Controller rejected request";
  if (response.payload.contains("message") && response.payload["message"].is_string()) {
    message = response.payload["message"].get<std::string>();
  } else if (response.payload.contains("code") && response.payload["code"].is_string()) {
    message += ": " + response.payload["code"].get<std::string>();
  }
  return core::make_error(core::ErrorCode::invalid_argument, std::move(message));
}

}  // namespace

ControllerClient::ControllerClient(net::Ipv4Endpoint endpoint) : endpoint_(std::move(endpoint)) {}

core::Result<void> ControllerClient::register_tower(const TowerRegistration& registration) {
  auto response =
      call(protocol::MessageType::tower_register, {{"id", registration.tower_id},
                                                   {"host", registration.host},
                                                   {"port", registration.port},
                                                   {"x_m", registration.position.x_m},
                                                   {"y_m", registration.position.y_m},
                                                   {"tx_power_dbm", registration.tx_power_dbm},
                                                   {"capacity", registration.capacity}});
  if (!response) {
    return core::Result<void>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::tower_registered) {
    return core::Result<void>::failure(controller_error(response.value()));
  }
  return core::Result<void>::success();
}

core::Result<void> ControllerClient::heartbeat(const std::string_view tower_id,
                                               const std::size_t active_clients) {
  auto response = call(protocol::MessageType::tower_heartbeat,
                       {{"tower_id", tower_id}, {"active_clients", active_clients}});
  if (!response) {
    return core::Result<void>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::heartbeat_ack) {
    return core::Result<void>::failure(controller_error(response.value()));
  }
  return core::Result<void>::success();
}

core::Result<std::vector<TowerRecord>> ControllerClient::discover(const std::string_view client_id,
                                                                  const model::Position position) {
  auto response = call(protocol::MessageType::discover,
                       {{"client_id", client_id}, {"x_m", position.x_m}, {"y_m", position.y_m}});
  if (!response) {
    return core::Result<std::vector<TowerRecord>>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::discover_result) {
    return core::Result<std::vector<TowerRecord>>::failure(controller_error(response.value()));
  }
  try {
    std::vector<TowerRecord> towers;
    for (const auto& entry : response.value().payload.at("towers")) {
      towers.push_back(TowerRecord{
          .registration = {.tower_id = entry.at("tower_id").get<std::string>(),
                           .host = entry.at("host").get<std::string>(),
                           .port = entry.at("port").get<std::uint16_t>(),
                           .position = {.x_m = entry.at("x_m").get<double>(),
                                        .y_m = entry.at("y_m").get<double>()},
                           .tx_power_dbm = entry.at("tx_power_dbm").get<double>(),
                           .capacity = entry.at("capacity").get<std::size_t>()},
          .status = TowerStatus::live,
          .active_clients = entry.at("active_clients").get<std::size_t>(),
          .reserved_slots = entry.at("reserved_slots").get<std::size_t>(),
          .last_heartbeat_ms = 0,
      });
    }
    return core::Result<std::vector<TowerRecord>>::success(std::move(towers));
  } catch (const nlohmann::json::exception&) {
    return core::Result<std::vector<TowerRecord>>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid discovery response"));
  }
}

core::Result<SessionCreated> ControllerClient::create_session(const std::string_view client_id) {
  auto response = call(protocol::MessageType::session_create, {{"client_id", client_id}});
  if (!response) {
    return core::Result<SessionCreated>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::session_created) {
    return core::Result<SessionCreated>::failure(controller_error(response.value()));
  }
  return core::Result<SessionCreated>::success({
      .session_id = response.value().payload.at("session_id").get<std::string>(),
      .session_token = response.value().payload.at("session_token").get<std::string>(),
  });
}

core::Result<SessionRecord> ControllerClient::activate_session(const std::string_view client_id,
                                                               const std::string_view session_id,
                                                               const std::string_view session_token,
                                                               const std::string_view tower_id,
                                                               const std::uint64_t last_acked_seq,
                                                               const bool recovery) {
  auto response = call(protocol::MessageType::client_attach, {{"client_id", client_id},
                                                              {"session_id", session_id},
                                                              {"session_token", session_token},
                                                              {"tower_id", tower_id},
                                                              {"recovery", recovery},
                                                              {"last_acked_seq", last_acked_seq}});
  if (!response) {
    return core::Result<SessionRecord>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::client_attached) {
    return core::Result<SessionRecord>::failure(controller_error(response.value()));
  }
  return core::Result<SessionRecord>::success(SessionRecord{
      .session_id = std::string(session_id),
      .client_id = std::string(client_id),
      .session_token = std::string(session_token),
      .serving_tower_id = std::string(tower_id),
      .last_acked_seq = last_acked_seq,
      .state = SessionState::active,
  });
}

core::Result<HandoverGrant> ControllerClient::request_handover(const std::string_view session_id,
                                                               const std::string_view session_token,
                                                               const std::string_view from_tower_id,
                                                               const std::string_view to_tower_id,
                                                               const double serving_score_db,
                                                               const double target_score_db,
                                                               const std::uint64_t last_acked_seq) {
  auto response =
      call(protocol::MessageType::handover_request, {{"session_id", session_id},
                                                     {"session_token", session_token},
                                                     {"from_tower_id", from_tower_id},
                                                     {"to_tower_id", to_tower_id},
                                                     {"serving_score_db", serving_score_db},
                                                     {"target_score_db", target_score_db},
                                                     {"last_acked_seq", last_acked_seq}});
  if (!response) {
    return core::Result<HandoverGrant>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::handover_granted) {
    return core::Result<HandoverGrant>::failure(controller_error(response.value()));
  }
  return core::Result<HandoverGrant>::success({
      .transfer_token = response.value().payload.at("transfer_token").get<std::string>(),
      .target_host = response.value().payload.at("target_host").get<std::string>(),
      .target_port = response.value().payload.at("target_port").get<std::uint16_t>(),
      .expires_at_ms = response.value().payload.at("expires_at_ms").get<std::int64_t>(),
  });
}

core::Result<HandoverValidation> ControllerClient::validate_handover(
    const std::string_view session_id, const std::string_view transfer_token,
    const std::string_view target_tower_id) {
  auto response =
      call(protocol::MessageType::handover_validate, {{"session_id", session_id},
                                                      {"transfer_token", transfer_token},
                                                      {"target_tower_id", target_tower_id}});
  if (!response) {
    return core::Result<HandoverValidation>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::handover_valid) {
    return core::Result<HandoverValidation>::failure(controller_error(response.value()));
  }
  return core::Result<HandoverValidation>::success({
      .client_id = response.value().payload.at("client_id").get<std::string>(),
      .next_seq = response.value().payload.at("next_seq").get<std::uint64_t>(),
  });
}

core::Result<void> ControllerClient::close_session(const std::string_view session_id,
                                                   const std::string_view session_token) {
  auto response = call(
      protocol::MessageType::client_detach,
      {{"session_id", session_id}, {"session_token", session_token}, {"reason", "client-stop"}});
  if (!response) {
    return core::Result<void>::failure(response.error());
  }
  if (response.value().type != protocol::MessageType::detached) {
    return core::Result<void>::failure(controller_error(response.value()));
  }
  return core::Result<void>::success();
}

core::Result<protocol::Envelope> ControllerClient::call(const protocol::MessageType type,
                                                        nlohmann::json payload) {
  auto created = net::Socket::create_tcp_ipv4();
  if (!created) {
    return core::Result<protocol::Envelope>::failure(created.error());
  }
  net::Socket socket = std::move(created).value();
  const auto connected = net::connect(socket, endpoint_);
  if (!connected) {
    return core::Result<protocol::Envelope>::failure(connected.error());
  }
  const std::string id = "rpc-" + std::to_string(next_message_id_.fetch_add(1));
  const protocol::Envelope request{
      .protocol_version = protocol::kProtocolVersion,
      .type = type,
      .message_id = core::MessageId::parse(id).value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 0,
      .payload = std::move(payload),
  };
  const auto written = protocol::write_envelope(socket, request);
  if (!written) {
    return core::Result<protocol::Envelope>::failure(written.error());
  }
  auto response = protocol::read_envelope(socket);
  if (!response) {
    return core::Result<protocol::Envelope>::failure(response.error());
  }
  if (!response.value().correlation_id ||
      response.value().correlation_id->value() != request.message_id.value()) {
    return core::Result<protocol::Envelope>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Controller correlation mismatch"));
  }
  return response;
}

}  // namespace cellsim::controller
