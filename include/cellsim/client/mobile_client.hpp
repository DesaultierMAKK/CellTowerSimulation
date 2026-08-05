#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "cellsim/controller/client.hpp"
#include "cellsim/controller/state.hpp"
#include "cellsim/core/result.hpp"
#include "cellsim/model/handover.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/socket.hpp"

namespace cellsim::client {

/// Stateful mobile peer that owns one logical session and serving socket.
class MobileClient {
 public:
  MobileClient(std::string client_id, net::Ipv4Endpoint controller_endpoint);
  ~MobileClient();

  MobileClient(const MobileClient&) = delete;
  MobileClient& operator=(const MobileClient&) = delete;

  /// Creates this client's logical session through the controller.
  [[nodiscard]] core::Result<void> create_session();
  /// Performs the initial application attach to a tower.
  [[nodiscard]] core::Result<void> attach(const controller::TowerRecord& tower);
  /// Reattaches the existing session after serving-tower failure.
  [[nodiscard]] core::Result<void> recover(const controller::TowerRecord& tower);
  /// Sends one numbered application DATA message and validates its ACK.
  [[nodiscard]] core::Result<std::uint64_t> send_data(std::string_view body);
  /// Evaluates the pure handover policy against discovered candidates.
  [[nodiscard]] core::Result<model::HandoverDecision> evaluate_handover(
      std::int64_t simulation_time_ms, std::span<const model::TowerCandidate> candidates,
      const model::RadioParameters& parameters, bool failure_recovery = false);
  /// Obtains a capacity reservation and target transfer authorization.
  [[nodiscard]] core::Result<controller::HandoverGrant> request_handover(
      const controller::TowerRecord& target, double serving_score_db, double target_score_db);
  /// Performs make-before-break target attach and atomic socket switch.
  [[nodiscard]] core::Result<void> execute_handover(std::string_view target_tower_id,
                                                    const controller::HandoverGrant& grant,
                                                    std::int64_t simulation_time_ms);
  /// Closes the serving connection and logical session.
  [[nodiscard]] core::Result<void> close();

  [[nodiscard]] bool connected() const noexcept;
  [[nodiscard]] std::string_view serving_tower_id() const noexcept;
  [[nodiscard]] std::uint64_t last_acked_seq() const noexcept;
  [[nodiscard]] std::string_view session_id() const noexcept;

 private:
  [[nodiscard]] core::Result<void> attach_impl(const controller::TowerRecord& tower, bool recovery);
  [[nodiscard]] protocol::Envelope request(protocol::MessageType type, nlohmann::json payload);

  std::string client_id_;
  controller::ControllerClient controller_;
  model::HandoverDecisionEngine decision_engine_;
  std::string session_id_;
  std::string session_token_;
  std::string serving_tower_id_;
  std::uint64_t next_sequence_{1};
  std::uint64_t next_message_id_{1};
  net::Socket serving_socket_;
};

}  // namespace cellsim::client
