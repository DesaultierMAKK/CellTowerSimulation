#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "cellsim/controller/state.hpp"
#include "cellsim/core/result.hpp"
#include "cellsim/model/trajectory.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/protocol/message.hpp"

namespace cellsim::controller {

/// Synchronous one-request-per-connection controller RPC client.
class ControllerClient {
 public:
  explicit ControllerClient(net::Ipv4Endpoint endpoint);

  /// Registers a tower and its fixed capacity/location.
  [[nodiscard]] core::Result<void> register_tower(const TowerRegistration& registration);
  /// Reports tower liveness and active-client count.
  [[nodiscard]] core::Result<void> heartbeat(std::string_view tower_id, std::size_t active_clients);
  /// Discovers the current live tower snapshot for a client position.
  [[nodiscard]] core::Result<std::vector<TowerRecord>> discover(std::string_view client_id,
                                                                model::Position position);
  /// Creates a new authenticated logical session.
  [[nodiscard]] core::Result<SessionCreated> create_session(std::string_view client_id);
  /// Activates or recovers a session at a serving tower.
  [[nodiscard]] core::Result<SessionRecord> activate_session(
      std::string_view client_id, std::string_view session_id, std::string_view session_token,
      std::string_view tower_id, std::uint64_t last_acked_seq, bool recovery = false);
  /// Requests a capacity-safe target reservation.
  [[nodiscard]] core::Result<HandoverGrant> request_handover(
      std::string_view session_id, std::string_view session_token, std::string_view from_tower_id,
      std::string_view to_tower_id, double serving_score_db, double target_score_db,
      std::uint64_t last_acked_seq);
  /// Validates a one-time transfer authorization for the target tower.
  [[nodiscard]] core::Result<HandoverValidation> validate_handover(
      std::string_view session_id, std::string_view transfer_token,
      std::string_view target_tower_id);
  /// Authenticates and closes a logical session.
  [[nodiscard]] core::Result<void> close_session(std::string_view session_id,
                                                 std::string_view session_token);

 private:
  [[nodiscard]] core::Result<protocol::Envelope> call(protocol::MessageType type,
                                                      nlohmann::json payload);

  net::Ipv4Endpoint endpoint_;
  std::atomic<std::uint64_t> next_message_id_{1};
};

}  // namespace cellsim::controller
