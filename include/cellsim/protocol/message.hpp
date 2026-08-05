#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

#include "cellsim/core/id.hpp"
#include "cellsim/core/result.hpp"
#include "cellsim/net/socket.hpp"

namespace cellsim::protocol {

inline constexpr std::uint32_t kProtocolVersion = 1;

/// Version 1 application message catalogue.
enum class MessageType {
  tower_register,
  tower_registered,
  tower_heartbeat,
  heartbeat_ack,
  discover,
  discover_result,
  session_create,
  session_created,
  client_attach,
  client_attached,
  data,
  data_ack,
  handover_request,
  handover_granted,
  handover_rejected,
  handover_attach,
  handover_validate,
  handover_valid,
  handover_complete,
  client_detach,
  detached,
  ping,
  pong,
  error,
};

/// Stable application protocol failure codes.
enum class ProtocolErrorCode {
  malformed_frame,
  frame_too_large,
  invalid_json,
  unsupported_version,
  unknown_message_type,
  invalid_payload,
  unauthorized_session,
  unknown_tower,
  tower_unavailable,
  target_at_capacity,
  handover_not_better,
  transfer_expired,
  transfer_already_used,
  sequence_mismatch,
  timeout,
  internal_error,
};

/// Validated protocol metadata and type-specific JSON payload.
struct Envelope {
  std::uint32_t protocol_version{kProtocolVersion};
  MessageType type{MessageType::error};
  core::MessageId message_id;
  std::optional<core::MessageId> correlation_id;
  std::int64_t sent_at_ms{};
  nlohmann::json payload{nlohmann::json::object()};
};

/// Returns a stable message type name.
[[nodiscard]] std::string_view to_string(MessageType type) noexcept;
/// Returns a stable protocol error name.
[[nodiscard]] std::string_view to_string(ProtocolErrorCode code) noexcept;
/// Parses a stable message type name.
[[nodiscard]] core::Result<MessageType> parse_message_type(std::string_view text);

/// Validates the required fields and limits for a type-specific payload.
[[nodiscard]] core::Result<void> validate_payload(MessageType type, const nlohmann::json& payload);
/// Validates envelope metadata, correlation rules, and its payload.
[[nodiscard]] core::Result<void> validate_envelope(const Envelope& envelope);
/// Parses and validates a UTF-8 JSON envelope.
[[nodiscard]] core::Result<Envelope> parse_envelope(std::string_view json_text);
/// Serializes a validated envelope to compact JSON.
[[nodiscard]] core::Result<std::string> serialize_envelope(const Envelope& envelope);
/// Reads, parses, and validates one envelope from a framed socket.
[[nodiscard]] core::Result<Envelope> read_envelope(const net::Socket& socket);
/// Validates, serializes, and writes one framed envelope.
[[nodiscard]] core::Result<void> write_envelope(const net::Socket& socket,
                                                const Envelope& envelope);

}  // namespace cellsim::protocol
