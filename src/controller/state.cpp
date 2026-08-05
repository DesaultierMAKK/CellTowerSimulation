#include "cellsim/controller/state.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "cellsim/core/id.hpp"
#include "cellsim/core/secure_random.hpp"
#include "cellsim/net/endpoint.hpp"

namespace cellsim::controller {
namespace {

bool valid_time(const std::int64_t value) { return value >= 0; }

}  // namespace

ControllerState::ControllerState(IdentifierGenerator identifier_generator)
    : identifier_generator_(identifier_generator ? std::move(identifier_generator)
                                                 : default_identifier_generator()) {}

ControllerResult<TowerRecord> ControllerState::register_tower(const TowerRegistration& registration,
                                                              const std::int64_t now_ms) {
  const auto tower_id = core::TowerId::parse(registration.tower_id);
  const auto endpoint = net::Ipv4Endpoint::create(registration.host, registration.port);
  if (!tower_id || !endpoint || !valid_time(now_ms) || registration.capacity == 0 ||
      registration.capacity > 1'000 || !std::isfinite(registration.position.x_m) ||
      !std::isfinite(registration.position.y_m) || !std::isfinite(registration.tx_power_dbm)) {
    return ControllerResult<TowerRecord>::failure(
        error(ControllerErrorCode::invalid_request, "Invalid tower registration"));
  }

  std::scoped_lock lock(mutex_);
  const auto existing = towers_.find(registration.tower_id);
  if (existing != towers_.end() && existing->second.status == TowerStatus::live) {
    return ControllerResult<TowerRecord>::failure(
        error(ControllerErrorCode::duplicate_tower, "Duplicate live tower ID"));
  }
  TowerRecord record{
      .registration = registration,
      .status = TowerStatus::live,
      .active_clients = 0,
      .reserved_slots = 0,
      .last_heartbeat_ms = now_ms,
  };
  towers_.insert_or_assign(registration.tower_id, record);
  return ControllerResult<TowerRecord>::success(std::move(record));
}

ControllerResult<TowerRecord> ControllerState::heartbeat(const std::string_view tower_id,
                                                         const std::size_t active_clients,
                                                         const std::int64_t now_ms) {
  if (!valid_time(now_ms)) {
    return ControllerResult<TowerRecord>::failure(
        error(ControllerErrorCode::invalid_request, "Invalid heartbeat time"));
  }
  std::scoped_lock lock(mutex_);
  const auto iterator = towers_.find(std::string(tower_id));
  if (iterator == towers_.end()) {
    return ControllerResult<TowerRecord>::failure(
        error(ControllerErrorCode::unknown_tower, "Heartbeat references unknown tower"));
  }
  TowerRecord& record = iterator->second;
  if (active_clients > record.registration.capacity ||
      record.reserved_slots > record.registration.capacity - active_clients) {
    return ControllerResult<TowerRecord>::failure(
        error(ControllerErrorCode::target_at_capacity, "Heartbeat would violate capacity"));
  }
  record.active_clients = active_clients;
  record.last_heartbeat_ms = now_ms;
  record.status = TowerStatus::live;
  return ControllerResult<TowerRecord>::success(record);
}

std::vector<TowerRecord> ControllerState::discover(const std::int64_t now_ms,
                                                   const std::int64_t heartbeat_timeout_ms) {
  std::scoped_lock lock(mutex_);
  static_cast<void>(expire_reservations_locked(now_ms));
  static_cast<void>(expire_liveness_locked(now_ms, heartbeat_timeout_ms));
  std::vector<TowerRecord> live;
  for (const auto& [id, record] : towers_) {
    static_cast<void>(id);
    if (record.status == TowerStatus::live) {
      live.push_back(record);
    }
  }
  std::ranges::sort(live, {},
                    [](const TowerRecord& record) { return record.registration.tower_id; });
  return live;
}

std::size_t ControllerState::expire_liveness(const std::int64_t now_ms,
                                             const std::int64_t heartbeat_timeout_ms) {
  std::scoped_lock lock(mutex_);
  return expire_liveness_locked(now_ms, heartbeat_timeout_ms);
}

ControllerResult<SessionCreated> ControllerState::create_session(const std::string_view client_id,
                                                                 const std::int64_t now_ms) {
  const auto parsed_client_id = core::ClientId::parse(client_id);
  if (!parsed_client_id || !valid_time(now_ms)) {
    return ControllerResult<SessionCreated>::failure(
        error(ControllerErrorCode::invalid_request, "Invalid client session request"));
  }

  auto session_id = identifier_generator_("session");
  auto session_token = identifier_generator_("session-token");
  if (!session_id || !session_token || !core::SessionId::parse(session_id.value())) {
    return ControllerResult<SessionCreated>::failure(
        error(ControllerErrorCode::internal_error, "Unable to generate session credentials"));
  }

  std::scoped_lock lock(mutex_);
  const auto client_iterator = client_sessions_.find(std::string(client_id));
  if (client_iterator != client_sessions_.end()) {
    const auto session_iterator = sessions_.find(client_iterator->second);
    if (session_iterator != sessions_.end() &&
        session_iterator->second.state != SessionState::closed) {
      return ControllerResult<SessionCreated>::failure(
          error(ControllerErrorCode::session_conflict, "Client already has an open session"));
    }
  }
  if (sessions_.contains(session_id.value())) {
    return ControllerResult<SessionCreated>::failure(
        error(ControllerErrorCode::internal_error, "Generated duplicate session ID"));
  }

  SessionRecord session{
      .session_id = session_id.value(),
      .client_id = std::string(client_id),
      .session_token = session_token.value(),
      .serving_tower_id = std::nullopt,
      .last_acked_seq = 0,
      .state = SessionState::new_session,
  };
  sessions_.emplace(session.session_id, session);
  client_sessions_.insert_or_assign(session.client_id, session.session_id);
  return ControllerResult<SessionCreated>::success(SessionCreated{
      .session_id = session.session_id,
      .session_token = session.session_token,
  });
}

ControllerResult<SessionRecord> ControllerState::activate_session(
    const std::string_view session_id, const std::string_view session_token,
    const std::string_view tower_id, const std::uint64_t last_acked_seq) {
  std::scoped_lock lock(mutex_);
  const auto session_iterator = sessions_.find(std::string(session_id));
  if (session_iterator == sessions_.end() ||
      session_iterator->second.session_token != session_token) {
    return ControllerResult<SessionRecord>::failure(
        error(ControllerErrorCode::unauthorized_session, "Unknown session or invalid token"));
  }
  const auto tower_iterator = towers_.find(std::string(tower_id));
  if (tower_iterator == towers_.end()) {
    return ControllerResult<SessionRecord>::failure(
        error(ControllerErrorCode::unknown_tower, "Initial attach target is unknown"));
  }
  TowerRecord& tower = tower_iterator->second;
  SessionRecord& session = session_iterator->second;
  if (tower.status != TowerStatus::live) {
    return ControllerResult<SessionRecord>::failure(error(
        ControllerErrorCode::tower_unavailable, "Initial attach target is unavailable", true));
  }
  if (last_acked_seq < session.last_acked_seq) {
    return ControllerResult<SessionRecord>::failure(
        error(ControllerErrorCode::sequence_mismatch, "Session sequence cannot decrease"));
  }
  if (session.state == SessionState::active && session.serving_tower_id == tower_id) {
    session.last_acked_seq = last_acked_seq;
    return ControllerResult<SessionRecord>::success(session);
  }
  if (session.state != SessionState::new_session && session.state != SessionState::recovering) {
    return ControllerResult<SessionRecord>::failure(
        error(ControllerErrorCode::session_conflict, "Session cannot attach in its current state"));
  }
  if (tower.active_clients + tower.reserved_slots >= tower.registration.capacity) {
    return ControllerResult<SessionRecord>::failure(error(
        ControllerErrorCode::target_at_capacity, "Initial attach target is at capacity", true));
  }
  if (session.serving_tower_id.has_value() && *session.serving_tower_id != tower_id) {
    const auto previous = towers_.find(*session.serving_tower_id);
    if (previous != towers_.end() && previous->second.active_clients > 0) {
      --previous->second.active_clients;
    }
  }
  ++tower.active_clients;
  session.serving_tower_id = std::string(tower_id);
  session.last_acked_seq = last_acked_seq;
  session.state = SessionState::active;
  return ControllerResult<SessionRecord>::success(session);
}

ControllerResult<SessionRecord> ControllerState::begin_recovery(
    const std::string_view session_id, const std::string_view session_token,
    const std::uint64_t last_acked_seq) {
  std::scoped_lock lock(mutex_);
  const auto iterator = sessions_.find(std::string(session_id));
  if (iterator == sessions_.end() || iterator->second.session_token != session_token) {
    return ControllerResult<SessionRecord>::failure(
        error(ControllerErrorCode::unauthorized_session, "Unknown session or invalid token"));
  }
  SessionRecord& session = iterator->second;
  if (last_acked_seq < session.last_acked_seq) {
    return ControllerResult<SessionRecord>::failure(
        error(ControllerErrorCode::sequence_mismatch, "Session sequence cannot decrease"));
  }
  if (session.state == SessionState::closed || session.state == SessionState::new_session) {
    return ControllerResult<SessionRecord>::failure(error(
        ControllerErrorCode::session_conflict, "Session cannot recover in its current state"));
  }
  if (session.state == SessionState::recovering) {
    session.last_acked_seq = last_acked_seq;
    return ControllerResult<SessionRecord>::success(session);
  }
  for (auto& [token, reservation] : reservations_) {
    static_cast<void>(token);
    if (reservation.session_id == session_id && reservation.state == ReservationState::pending) {
      release_pending_reservation_locked(reservation);
      reservation.state = ReservationState::cancelled;
    }
  }
  if (session.serving_tower_id.has_value()) {
    const auto tower_iterator = towers_.find(*session.serving_tower_id);
    if (tower_iterator != towers_.end() && tower_iterator->second.active_clients > 0) {
      --tower_iterator->second.active_clients;
    }
  }
  session.last_acked_seq = last_acked_seq;
  session.state = SessionState::recovering;
  return ControllerResult<SessionRecord>::success(session);
}

ControllerResult<void> ControllerState::close_session(const std::string_view session_id,
                                                      const std::string_view session_token) {
  std::scoped_lock lock(mutex_);
  const auto iterator = sessions_.find(std::string(session_id));
  if (iterator == sessions_.end() || iterator->second.session_token != session_token) {
    return ControllerResult<void>::failure(
        error(ControllerErrorCode::unauthorized_session, "Unknown session or invalid token"));
  }
  SessionRecord& session = iterator->second;
  if (session.state == SessionState::closed) {
    return ControllerResult<void>::success();
  }
  const bool counted_on_serving_tower =
      session.state == SessionState::active || session.state == SessionState::handover_pending;
  for (auto& [token, reservation] : reservations_) {
    static_cast<void>(token);
    if (reservation.session_id == session_id && reservation.state == ReservationState::pending) {
      release_pending_reservation_locked(reservation);
      reservation.state = ReservationState::cancelled;
    }
  }
  if (counted_on_serving_tower && session.serving_tower_id.has_value()) {
    const auto tower_iterator = towers_.find(*session.serving_tower_id);
    if (tower_iterator != towers_.end() && tower_iterator->second.active_clients > 0) {
      --tower_iterator->second.active_clients;
    }
  }
  session.state = SessionState::closed;
  return ControllerResult<void>::success();
}

ControllerResult<HandoverGrant> ControllerState::request_handover(
    const std::string_view session_id, const std::string_view session_token,
    const std::string_view from_tower_id, const std::string_view to_tower_id,
    const double serving_score_db, const double target_score_db, const double hysteresis_db,
    const std::uint64_t last_acked_seq, const std::int64_t now_ms,
    const std::int64_t transfer_timeout_ms) {
  if (from_tower_id == to_tower_id || !std::isfinite(serving_score_db) ||
      !std::isfinite(target_score_db) || !std::isfinite(hysteresis_db) || hysteresis_db < 0.0 ||
      !valid_time(now_ms) || transfer_timeout_ms <= 0 ||
      transfer_timeout_ms > std::numeric_limits<std::int64_t>::max() - now_ms) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::invalid_request, "Invalid handover request"));
  }
  auto transfer_token = identifier_generator_("transfer");
  if (!transfer_token) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::internal_error, "Unable to generate transfer token"));
  }

  std::scoped_lock lock(mutex_);
  static_cast<void>(expire_reservations_locked(now_ms));
  const auto session_iterator = sessions_.find(std::string(session_id));
  if (session_iterator == sessions_.end() ||
      session_iterator->second.session_token != session_token) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::unauthorized_session, "Unknown session or invalid token"));
  }
  SessionRecord& session = session_iterator->second;
  if (session.state != SessionState::active || !session.serving_tower_id.has_value() ||
      *session.serving_tower_id != from_tower_id) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::session_conflict, "Session source tower or state is invalid"));
  }
  if (last_acked_seq < session.last_acked_seq) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::sequence_mismatch, "Session sequence cannot decrease"));
  }
  if (target_score_db < serving_score_db + hysteresis_db) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::handover_not_better, "Target does not satisfy hysteresis"));
  }
  const auto source_iterator = towers_.find(std::string(from_tower_id));
  const auto target_iterator = towers_.find(std::string(to_tower_id));
  if (source_iterator == towers_.end() || target_iterator == towers_.end()) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::unknown_tower, "Handover references unknown tower"));
  }
  TowerRecord& target = target_iterator->second;
  if (target.status != TowerStatus::live) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::tower_unavailable, "Target tower is unavailable", true));
  }
  if (target.active_clients + target.reserved_slots >= target.registration.capacity) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::target_at_capacity, "Target tower is at capacity", true));
  }
  if (reservations_.contains(transfer_token.value())) {
    return ControllerResult<HandoverGrant>::failure(
        error(ControllerErrorCode::internal_error, "Generated duplicate transfer token"));
  }

  const std::int64_t expires_at_ms = now_ms + transfer_timeout_ms;
  ++target.reserved_slots;
  session.state = SessionState::handover_pending;
  session.last_acked_seq = last_acked_seq;
  reservations_.emplace(transfer_token.value(), HandoverReservation{
                                                    .transfer_token = transfer_token.value(),
                                                    .session_id = std::string(session_id),
                                                    .from_tower_id = std::string(from_tower_id),
                                                    .to_tower_id = std::string(to_tower_id),
                                                    .last_acked_seq = last_acked_seq,
                                                    .expires_at_ms = expires_at_ms,
                                                    .state = ReservationState::pending,
                                                });
  return ControllerResult<HandoverGrant>::success(HandoverGrant{
      .transfer_token = transfer_token.value(),
      .target_host = target.registration.host,
      .target_port = target.registration.port,
      .expires_at_ms = expires_at_ms,
  });
}

ControllerResult<HandoverValidation> ControllerState::validate_handover(
    const std::string_view session_id, const std::string_view transfer_token,
    const std::string_view target_tower_id, const std::int64_t now_ms) {
  std::scoped_lock lock(mutex_);
  static_cast<void>(expire_reservations_locked(now_ms));
  const auto reservation_iterator = reservations_.find(std::string(transfer_token));
  if (reservation_iterator == reservations_.end()) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::transfer_expired, "Unknown or expired transfer token"));
  }
  HandoverReservation& reservation = reservation_iterator->second;
  if (reservation.session_id != session_id || reservation.to_tower_id != target_tower_id) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::transfer_already_used,
              "Transfer token does not match session or target"));
  }
  const auto session_iterator = sessions_.find(std::string(session_id));
  if (session_iterator == sessions_.end()) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::unauthorized_session, "Transfer session no longer exists"));
  }
  SessionRecord& session = session_iterator->second;
  if (reservation.state == ReservationState::consumed) {
    if (reservation.last_acked_seq == std::numeric_limits<std::uint64_t>::max()) {
      return ControllerResult<HandoverValidation>::failure(
          error(ControllerErrorCode::sequence_mismatch, "Next sequence would overflow"));
    }
    return ControllerResult<HandoverValidation>::success(HandoverValidation{
        .client_id = session.client_id,
        .next_seq = reservation.last_acked_seq + 1,
    });
  }
  if (reservation.state == ReservationState::expired) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::transfer_expired, "Transfer token expired"));
  }
  if (reservation.state != ReservationState::pending) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::transfer_already_used, "Transfer token is no longer usable"));
  }
  if (reservation.last_acked_seq == std::numeric_limits<std::uint64_t>::max()) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::sequence_mismatch, "Next sequence would overflow"));
  }
  const auto target_iterator = towers_.find(std::string(target_tower_id));
  if (target_iterator == towers_.end()) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::unknown_tower, "Transfer target no longer exists"));
  }
  TowerRecord& target = target_iterator->second;
  if (target.status != TowerStatus::live) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::tower_unavailable, "Transfer target is unavailable", true));
  }
  if (target.reserved_slots == 0) {
    return ControllerResult<HandoverValidation>::failure(
        error(ControllerErrorCode::internal_error, "Reserved capacity accounting drift"));
  }

  --target.reserved_slots;
  ++target.active_clients;
  const auto source_iterator = towers_.find(reservation.from_tower_id);
  if (source_iterator != towers_.end() && source_iterator->second.active_clients > 0) {
    --source_iterator->second.active_clients;
  }
  reservation.state = ReservationState::consumed;
  session.serving_tower_id = reservation.to_tower_id;
  session.last_acked_seq = reservation.last_acked_seq;
  session.state = SessionState::active;
  return ControllerResult<HandoverValidation>::success(HandoverValidation{
      .client_id = session.client_id,
      .next_seq = reservation.last_acked_seq + 1,
  });
}

ControllerResult<void> ControllerState::cancel_reservation(const std::string_view session_id,
                                                           const std::string_view transfer_token) {
  std::scoped_lock lock(mutex_);
  const auto iterator = reservations_.find(std::string(transfer_token));
  if (iterator == reservations_.end() || iterator->second.session_id != session_id) {
    return ControllerResult<void>::failure(
        error(ControllerErrorCode::transfer_expired, "Unknown transfer reservation"));
  }
  HandoverReservation& reservation = iterator->second;
  if (reservation.state == ReservationState::cancelled) {
    return ControllerResult<void>::success();
  }
  if (reservation.state == ReservationState::expired) {
    return ControllerResult<void>::failure(
        error(ControllerErrorCode::transfer_expired, "Transfer reservation expired"));
  }
  if (reservation.state != ReservationState::pending) {
    return ControllerResult<void>::failure(
        error(ControllerErrorCode::transfer_already_used, "Transfer reservation was consumed"));
  }
  release_pending_reservation_locked(reservation);
  reservation.state = ReservationState::cancelled;
  return ControllerResult<void>::success();
}

std::size_t ControllerState::expire_reservations(const std::int64_t now_ms) {
  std::scoped_lock lock(mutex_);
  return expire_reservations_locked(now_ms);
}

std::optional<TowerRecord> ControllerState::tower(const std::string_view tower_id) const {
  std::scoped_lock lock(mutex_);
  const auto iterator = towers_.find(std::string(tower_id));
  return iterator == towers_.end() ? std::nullopt : std::optional<TowerRecord>(iterator->second);
}

std::optional<SessionRecord> ControllerState::session(const std::string_view session_id) const {
  std::scoped_lock lock(mutex_);
  const auto iterator = sessions_.find(std::string(session_id));
  return iterator == sessions_.end() ? std::nullopt
                                     : std::optional<SessionRecord>(iterator->second);
}

std::optional<HandoverReservation> ControllerState::reservation(
    const std::string_view transfer_token) const {
  std::scoped_lock lock(mutex_);
  const auto iterator = reservations_.find(std::string(transfer_token));
  return iterator == reservations_.end() ? std::nullopt
                                         : std::optional<HandoverReservation>(iterator->second);
}

IdentifierGenerator ControllerState::default_identifier_generator() {
  return [](const std::string_view prefix) {
    const std::size_t bytes = prefix == "session" ? 16 : 24;
    return core::secure_identifier(prefix, bytes);
  };
}

ControllerError ControllerState::error(const ControllerErrorCode code, std::string message,
                                       const bool retryable) {
  return ControllerError{.code = code, .message = std::move(message), .retryable = retryable};
}

std::size_t ControllerState::expire_liveness_locked(const std::int64_t now_ms,
                                                    const std::int64_t heartbeat_timeout_ms) {
  if (!valid_time(now_ms) || heartbeat_timeout_ms <= 0) {
    return 0;
  }
  std::size_t expired = 0;
  for (auto& [tower_id, tower] : towers_) {
    if (tower.status != TowerStatus::live || now_ms < tower.last_heartbeat_ms ||
        now_ms - tower.last_heartbeat_ms <= heartbeat_timeout_ms) {
      continue;
    }
    tower.status = TowerStatus::unavailable;
    ++expired;
    for (auto& [token, reservation] : reservations_) {
      static_cast<void>(token);
      if (reservation.state == ReservationState::pending && reservation.to_tower_id == tower_id) {
        release_pending_reservation_locked(reservation);
        reservation.state = ReservationState::expired;
      }
    }
    for (auto& [session_id, session] : sessions_) {
      static_cast<void>(session_id);
      if (session.state == SessionState::active && session.serving_tower_id == tower_id) {
        session.state = SessionState::recovering;
      }
    }
    tower.active_clients = 0;
  }
  return expired;
}

std::size_t ControllerState::expire_reservations_locked(const std::int64_t now_ms) {
  if (!valid_time(now_ms)) {
    return 0;
  }
  std::size_t expired = 0;
  for (auto& [token, reservation] : reservations_) {
    static_cast<void>(token);
    if (reservation.state == ReservationState::pending && now_ms >= reservation.expires_at_ms) {
      release_pending_reservation_locked(reservation);
      reservation.state = ReservationState::expired;
      ++expired;
    }
  }
  return expired;
}

void ControllerState::release_pending_reservation_locked(HandoverReservation& reservation) {
  const auto tower_iterator = towers_.find(reservation.to_tower_id);
  if (tower_iterator != towers_.end() && tower_iterator->second.reserved_slots > 0) {
    --tower_iterator->second.reserved_slots;
  }
  const auto session_iterator = sessions_.find(reservation.session_id);
  if (session_iterator != sessions_.end() &&
      session_iterator->second.state == SessionState::handover_pending) {
    session_iterator->second.state = SessionState::active;
  }
}

std::string_view to_string(const ControllerErrorCode code) noexcept {
  switch (code) {
    case ControllerErrorCode::invalid_request:
      return "INVALID_PAYLOAD";
    case ControllerErrorCode::duplicate_tower:
      return "INVALID_PAYLOAD";
    case ControllerErrorCode::unknown_tower:
      return "UNKNOWN_TOWER";
    case ControllerErrorCode::tower_unavailable:
      return "TOWER_UNAVAILABLE";
    case ControllerErrorCode::target_at_capacity:
      return "TARGET_AT_CAPACITY";
    case ControllerErrorCode::session_conflict:
      return "INVALID_PAYLOAD";
    case ControllerErrorCode::unauthorized_session:
      return "UNAUTHORIZED_SESSION";
    case ControllerErrorCode::handover_not_better:
      return "HANDOVER_NOT_BETTER";
    case ControllerErrorCode::transfer_expired:
      return "TRANSFER_EXPIRED";
    case ControllerErrorCode::transfer_already_used:
      return "TRANSFER_ALREADY_USED";
    case ControllerErrorCode::sequence_mismatch:
      return "SEQUENCE_MISMATCH";
    case ControllerErrorCode::internal_error:
      return "INTERNAL_ERROR";
  }
  return "INTERNAL_ERROR";
}

}  // namespace cellsim::controller
