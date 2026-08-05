#include "cellsim/client/mobile_client.hpp"

#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "cellsim/core/error.hpp"
#include "cellsim/core/id.hpp"
#include "cellsim/protocol/message.hpp"

namespace cellsim::client {

MobileClient::MobileClient(std::string client_id, net::Ipv4Endpoint controller_endpoint)
    : client_id_(std::move(client_id)), controller_(std::move(controller_endpoint)) {}

MobileClient::~MobileClient() { static_cast<void>(close()); }

core::Result<void> MobileClient::create_session() {
  auto created = controller_.create_session(client_id_);
  if (!created) {
    return core::Result<void>::failure(created.error());
  }
  session_id_ = created.value().session_id;
  session_token_ = created.value().session_token;
  next_sequence_ = 1;
  return core::Result<void>::success();
}

core::Result<void> MobileClient::attach(const controller::TowerRecord& tower) {
  return attach_impl(tower, false);
}

core::Result<void> MobileClient::recover(const controller::TowerRecord& tower) {
  static_cast<void>(serving_socket_.shutdown_both());
  static_cast<void>(serving_socket_.close());
  serving_tower_id_.clear();
  decision_engine_.reset_candidate();
  return attach_impl(tower, true);
}

core::Result<void> MobileClient::attach_impl(const controller::TowerRecord& tower,
                                             const bool recovery) {
  if (session_id_.empty() || serving_socket_.valid()) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Client cannot attach now"));
  }
  auto created = net::Socket::create_tcp_ipv4();
  if (!created) {
    return core::Result<void>::failure(created.error());
  }
  net::Socket candidate = std::move(created).value();
  const auto endpoint = net::Ipv4Endpoint::create(tower.registration.host, tower.registration.port);
  if (!endpoint) {
    return core::Result<void>::failure(endpoint.error());
  }
  const auto connected = net::connect(candidate, endpoint.value());
  if (!connected) {
    return connected;
  }
  const protocol::Envelope attach_request =
      request(protocol::MessageType::client_attach, {{"client_id", client_id_},
                                                     {"session_id", session_id_},
                                                     {"session_token", session_token_},
                                                     {"recovery", recovery},
                                                     {"last_acked_seq", next_sequence_ - 1}});
  const auto written = protocol::write_envelope(candidate, attach_request);
  if (!written) {
    return written;
  }
  auto response = protocol::read_envelope(candidate);
  if (!response || response.value().type != protocol::MessageType::client_attached ||
      response.value().payload.at("next_seq").get<std::uint64_t>() != next_sequence_) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Tower attach rejected"));
  }
  serving_socket_ = std::move(candidate);
  serving_tower_id_ = tower.registration.tower_id;
  return core::Result<void>::success();
}

core::Result<std::uint64_t> MobileClient::send_data(const std::string_view body) {
  if (!serving_socket_.valid() || body.empty() ||
      next_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
    return core::Result<std::uint64_t>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Client cannot send DATA"));
  }
  const protocol::Envelope data =
      request(protocol::MessageType::data,
              {{"session_id", session_id_}, {"seq", next_sequence_}, {"body", body}});
  const auto written = protocol::write_envelope(serving_socket_, data);
  if (!written) {
    return core::Result<std::uint64_t>::failure(written.error());
  }
  auto acknowledgement = protocol::read_envelope(serving_socket_);
  if (!acknowledgement || acknowledgement.value().type != protocol::MessageType::data_ack ||
      acknowledgement.value().payload.at("session_id").get<std::string>() != session_id_ ||
      acknowledgement.value().payload.at("seq").get<std::uint64_t>() != next_sequence_) {
    return core::Result<std::uint64_t>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid DATA acknowledgement"));
  }
  const std::uint64_t acknowledged = next_sequence_++;
  return core::Result<std::uint64_t>::success(acknowledged);
}

core::Result<model::HandoverDecision> MobileClient::evaluate_handover(
    const std::int64_t simulation_time_ms, const std::span<const model::TowerCandidate> candidates,
    const model::RadioParameters& parameters, const bool failure_recovery) {
  const std::optional<std::string_view> serving =
      connected() ? std::optional<std::string_view>(serving_tower_id_) : std::nullopt;
  return decision_engine_.evaluate(simulation_time_ms, serving, candidates, parameters,
                                   failure_recovery);
}

core::Result<controller::HandoverGrant> MobileClient::request_handover(
    const controller::TowerRecord& target, const double serving_score_db,
    const double target_score_db) {
  if (!connected()) {
    return core::Result<controller::HandoverGrant>::failure(core::make_error(
        core::ErrorCode::invalid_argument, "Disconnected client cannot hand over"));
  }
  return controller_.request_handover(session_id_, session_token_, serving_tower_id_,
                                      target.registration.tower_id, serving_score_db,
                                      target_score_db, next_sequence_ - 1);
}

core::Result<void> MobileClient::execute_handover(const std::string_view target_tower_id,
                                                  const controller::HandoverGrant& grant,
                                                  const std::int64_t simulation_time_ms) {
  auto created = net::Socket::create_tcp_ipv4();
  if (!created) {
    return core::Result<void>::failure(created.error());
  }
  net::Socket target = std::move(created).value();
  const auto endpoint = net::Ipv4Endpoint::create(grant.target_host, grant.target_port);
  if (!endpoint) {
    return core::Result<void>::failure(endpoint.error());
  }
  const auto connected_to_target = net::connect(target, endpoint.value());
  if (!connected_to_target) {
    return connected_to_target;
  }
  const protocol::Envelope attach =
      request(protocol::MessageType::handover_attach, {{"session_id", session_id_},
                                                       {"session_token", session_token_},
                                                       {"transfer_token", grant.transfer_token},
                                                       {"last_acked_seq", next_sequence_ - 1}});
  const auto written = protocol::write_envelope(target, attach);
  if (!written) {
    return written;
  }
  auto completed = protocol::read_envelope(target);
  if (!completed || completed.value().type != protocol::MessageType::handover_complete ||
      completed.value().payload.at("serving_tower_id").get<std::string>() != target_tower_id ||
      completed.value().payload.at("next_seq").get<std::uint64_t>() != next_sequence_) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Target handover attach rejected"));
  }
  static_cast<void>(serving_socket_.shutdown_both());
  static_cast<void>(serving_socket_.close());
  serving_socket_ = std::move(target);
  serving_tower_id_ = std::string(target_tower_id);
  decision_engine_.record_success(simulation_time_ms);
  return core::Result<void>::success();
}

core::Result<void> MobileClient::close() {
  if (!serving_socket_.valid()) {
    return core::Result<void>::success();
  }
  const protocol::Envelope detach =
      request(protocol::MessageType::client_detach,
              {{"session_id", session_id_}, {"reason", "client-stop"}});
  const auto written = protocol::write_envelope(serving_socket_, detach);
  if (!written) {
    static_cast<void>(serving_socket_.close());
    serving_tower_id_.clear();
    return written;
  }
  auto response = protocol::read_envelope(serving_socket_);
  static_cast<void>(serving_socket_.shutdown_both());
  static_cast<void>(serving_socket_.close());
  serving_tower_id_.clear();
  if (!response || response.value().type != protocol::MessageType::detached) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Tower detach failed"));
  }
  return core::Result<void>::success();
}

bool MobileClient::connected() const noexcept { return serving_socket_.valid(); }

std::string_view MobileClient::serving_tower_id() const noexcept { return serving_tower_id_; }

std::uint64_t MobileClient::last_acked_seq() const noexcept { return next_sequence_ - 1; }

std::string_view MobileClient::session_id() const noexcept { return session_id_; }

protocol::Envelope MobileClient::request(const protocol::MessageType type, nlohmann::json payload) {
  const std::string id = "client-" + std::to_string(next_message_id_++);
  return protocol::Envelope{
      .protocol_version = protocol::kProtocolVersion,
      .type = type,
      .message_id = core::MessageId::parse(id).value(),
      .correlation_id = std::nullopt,
      .sent_at_ms = 0,
      .payload = std::move(payload),
  };
}

}  // namespace cellsim::client
