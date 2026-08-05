#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "cellsim/core/result.hpp"
#include "cellsim/model/trajectory.hpp"

namespace cellsim::controller {

/// Stable controller-domain failure categories.
enum class ControllerErrorCode {
  invalid_request,
  duplicate_tower,
  unknown_tower,
  tower_unavailable,
  target_at_capacity,
  session_conflict,
  unauthorized_session,
  handover_not_better,
  transfer_expired,
  transfer_already_used,
  sequence_mismatch,
  internal_error,
};

/// Controller-domain error returned without throwing.
struct ControllerError {
  ControllerErrorCode code{ControllerErrorCode::internal_error};
  std::string message;
  bool retryable{};
};

template <typename T>
using ControllerResult = core::Result<T, ControllerError>;

/// Generates opaque identifiers; injectable for deterministic tests.
using IdentifierGenerator = std::function<core::Result<std::string>(std::string_view prefix)>;

/// Liveness state derived from tower heartbeats.
enum class TowerStatus {
  live,
  unavailable,
};

/// Immutable registration data supplied by a tower.
struct TowerRegistration {
  std::string tower_id;
  std::string host;
  std::uint16_t port{};
  model::Position position;
  double tx_power_dbm{};
  std::size_t capacity{};
};

/// Registered tower plus synchronized liveness and capacity state.
struct TowerRecord {
  TowerRegistration registration;
  TowerStatus status{TowerStatus::live};
  std::size_t active_clients{};
  std::size_t reserved_slots{};
  std::int64_t last_heartbeat_ms{};
};

/// Logical application session lifecycle.
enum class SessionState {
  new_session,
  active,
  handover_pending,
  recovering,
  closed,
};

/// Server-side logical session state and sequence checkpoint.
struct SessionRecord {
  std::string session_id;
  std::string client_id;
  std::string session_token;
  std::optional<std::string> serving_tower_id;
  std::uint64_t last_acked_seq{};
  SessionState state{SessionState::new_session};
};

/// Capacity reservation lifecycle.
enum class ReservationState {
  pending,
  consumed,
  cancelled,
  expired,
};

/// One capacity claim and single-use transfer authorization.
struct HandoverReservation {
  std::string transfer_token;
  std::string session_id;
  std::string from_tower_id;
  std::string to_tower_id;
  std::uint64_t last_acked_seq{};
  std::int64_t expires_at_ms{};
  ReservationState state{ReservationState::pending};
};

/// Opaque credentials returned when a session is created.
struct SessionCreated {
  std::string session_id;
  std::string session_token;
};

/// Target endpoint and one-time authorization returned for handover.
struct HandoverGrant {
  std::string transfer_token;
  std::string target_host;
  std::uint16_t target_port{};
  std::int64_t expires_at_ms{};
};

/// Validated target attach response including the next sequence.
struct HandoverValidation {
  std::string client_id;
  std::uint64_t next_seq{};
};

/// Mutex-protected controller registry, sessions, and reservations.
class ControllerState {
 public:
  /// Creates state with secure default or injected identifier generation.
  explicit ControllerState(IdentifierGenerator identifier_generator = {});

  /// Registers a unique tower.
  [[nodiscard]] ControllerResult<TowerRecord> register_tower(const TowerRegistration& registration,
                                                             std::int64_t now_ms);
  /// Updates a live tower's heartbeat and reported active count.
  [[nodiscard]] ControllerResult<TowerRecord> heartbeat(std::string_view tower_id,
                                                        std::size_t active_clients,
                                                        std::int64_t now_ms);
  /// Returns a consistent tower snapshot after applying liveness expiry.
  [[nodiscard]] std::vector<TowerRecord> discover(std::int64_t now_ms,
                                                  std::int64_t heartbeat_timeout_ms);
  /// Marks overdue towers unavailable and returns the changed count.
  [[nodiscard]] std::size_t expire_liveness(std::int64_t now_ms, std::int64_t heartbeat_timeout_ms);

  /// Creates at most one open logical session per client.
  [[nodiscard]] ControllerResult<SessionCreated> create_session(std::string_view client_id,
                                                                std::int64_t now_ms);
  /// Authenticates and assigns a session to a serving tower.
  [[nodiscard]] ControllerResult<SessionRecord> activate_session(std::string_view session_id,
                                                                 std::string_view session_token,
                                                                 std::string_view tower_id,
                                                                 std::uint64_t last_acked_seq);
  /// Releases the failed serving tower and enters recovery state.
  [[nodiscard]] ControllerResult<SessionRecord> begin_recovery(std::string_view session_id,
                                                               std::string_view session_token,
                                                               std::uint64_t last_acked_seq);
  /// Authenticates and closes a logical session.
  [[nodiscard]] ControllerResult<void> close_session(std::string_view session_id,
                                                     std::string_view session_token);
  /// Atomically checks improvement/capacity and reserves the target.
  [[nodiscard]] ControllerResult<HandoverGrant> request_handover(
      std::string_view session_id, std::string_view session_token, std::string_view from_tower_id,
      std::string_view to_tower_id, double serving_score_db, double target_score_db,
      double hysteresis_db, std::uint64_t last_acked_seq, std::int64_t now_ms,
      std::int64_t transfer_timeout_ms);
  /// Consumes or idempotently revalidates a target transfer token.
  [[nodiscard]] ControllerResult<HandoverValidation> validate_handover(
      std::string_view session_id, std::string_view transfer_token,
      std::string_view target_tower_id, std::int64_t now_ms);
  /// Cancels a pending target reservation.
  [[nodiscard]] ControllerResult<void> cancel_reservation(std::string_view session_id,
                                                          std::string_view transfer_token);
  /// Expires overdue capacity reservations.
  [[nodiscard]] std::size_t expire_reservations(std::int64_t now_ms);

  [[nodiscard]] std::optional<TowerRecord> tower(std::string_view tower_id) const;
  [[nodiscard]] std::optional<SessionRecord> session(std::string_view session_id) const;
  [[nodiscard]] std::optional<HandoverReservation> reservation(
      std::string_view transfer_token) const;

 private:
  [[nodiscard]] static IdentifierGenerator default_identifier_generator();
  [[nodiscard]] static ControllerError error(ControllerErrorCode code, std::string message,
                                             bool retryable = false);
  [[nodiscard]] std::size_t expire_liveness_locked(std::int64_t now_ms,
                                                   std::int64_t heartbeat_timeout_ms);
  [[nodiscard]] std::size_t expire_reservations_locked(std::int64_t now_ms);
  void release_pending_reservation_locked(HandoverReservation& reservation);

  IdentifierGenerator identifier_generator_;
  mutable std::mutex mutex_;
  std::unordered_map<std::string, TowerRecord> towers_;
  std::unordered_map<std::string, SessionRecord> sessions_;
  std::unordered_map<std::string, std::string> client_sessions_;
  std::unordered_map<std::string, HandoverReservation> reservations_;
};

/// Returns the stable protocol-facing name for a controller failure.
[[nodiscard]] std::string_view to_string(ControllerErrorCode code) noexcept;

}  // namespace cellsim::controller
