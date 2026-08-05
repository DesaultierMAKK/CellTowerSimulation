#include "cellsim/protocol/message.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <utility>

#include "cellsim/protocol/frame.hpp"

namespace cellsim::protocol {
namespace {

using Json = nlohmann::json;

enum class FieldKind {
  string,
  nonnegative_integer,
  number,
  boolean,
  object,
  array,
};

struct RequiredField {
  std::string_view name;
  FieldKind kind;
};

constexpr std::array<std::pair<MessageType, std::string_view>, 24> kMessageNames{{
    {MessageType::tower_register, "TOWER_REGISTER"},
    {MessageType::tower_registered, "TOWER_REGISTERED"},
    {MessageType::tower_heartbeat, "TOWER_HEARTBEAT"},
    {MessageType::heartbeat_ack, "HEARTBEAT_ACK"},
    {MessageType::discover, "DISCOVER"},
    {MessageType::discover_result, "DISCOVER_RESULT"},
    {MessageType::session_create, "SESSION_CREATE"},
    {MessageType::session_created, "SESSION_CREATED"},
    {MessageType::client_attach, "CLIENT_ATTACH"},
    {MessageType::client_attached, "CLIENT_ATTACHED"},
    {MessageType::data, "DATA"},
    {MessageType::data_ack, "DATA_ACK"},
    {MessageType::handover_request, "HANDOVER_REQUEST"},
    {MessageType::handover_granted, "HANDOVER_GRANTED"},
    {MessageType::handover_rejected, "HANDOVER_REJECTED"},
    {MessageType::handover_attach, "HANDOVER_ATTACH"},
    {MessageType::handover_validate, "HANDOVER_VALIDATE"},
    {MessageType::handover_valid, "HANDOVER_VALID"},
    {MessageType::handover_complete, "HANDOVER_COMPLETE"},
    {MessageType::client_detach, "CLIENT_DETACH"},
    {MessageType::detached, "DETACHED"},
    {MessageType::ping, "PING"},
    {MessageType::pong, "PONG"},
    {MessageType::error, "ERROR"},
}};

core::Result<void> invalid_payload(std::string message) {
  return core::Result<void>::failure(
      core::make_error(core::ErrorCode::invalid_argument, std::move(message)));
}

bool field_matches(const Json& value, const FieldKind kind) {
  switch (kind) {
    case FieldKind::string:
      return value.is_string() && !value.get_ref<const std::string&>().empty();
    case FieldKind::nonnegative_integer:
      return value.is_number_unsigned() ||
             (value.is_number_integer() && value.get<std::int64_t>() >= 0);
    case FieldKind::number:
      return value.is_number() && std::isfinite(value.get<double>());
    case FieldKind::boolean:
      return value.is_boolean();
    case FieldKind::object:
      return value.is_object();
    case FieldKind::array:
      return value.is_array();
  }
  return false;
}

core::Result<void> require_fields(const Json& payload,
                                  const std::initializer_list<RequiredField> fields) {
  if (!payload.is_object()) {
    return invalid_payload("payload must be a JSON object");
  }
  for (const RequiredField& field : fields) {
    const auto iterator = payload.find(field.name);
    if (iterator == payload.end()) {
      return invalid_payload("payload is missing required field: " + std::string(field.name));
    }
    if (!field_matches(*iterator, field.kind)) {
      return invalid_payload("payload field has invalid type or value: " + std::string(field.name));
    }
  }
  return core::Result<void>::success();
}

bool response_requires_correlation(const MessageType type) {
  switch (type) {
    case MessageType::tower_registered:
    case MessageType::heartbeat_ack:
    case MessageType::discover_result:
    case MessageType::session_created:
    case MessageType::client_attached:
    case MessageType::data_ack:
    case MessageType::handover_granted:
    case MessageType::handover_rejected:
    case MessageType::handover_valid:
    case MessageType::handover_complete:
    case MessageType::detached:
      return true;
    default:
      return false;
  }
}

bool json_within_limits(const Json& value, const std::size_t depth, std::size_t& nodes) {
  constexpr std::size_t kMaximumDepth = 16;
  constexpr std::size_t kMaximumNodes = 4'096;
  if (depth > kMaximumDepth || ++nodes > kMaximumNodes) {
    return false;
  }
  if (value.is_array()) {
    for (const auto& element : value) {
      if (!json_within_limits(element, depth + 1, nodes)) {
        return false;
      }
    }
  } else if (value.is_object()) {
    for (const auto& [key, element] : value.items()) {
      static_cast<void>(key);
      if (!json_within_limits(element, depth + 1, nodes)) {
        return false;
      }
    }
  }
  return true;
}

core::Result<core::MessageId> parse_message_id_field(const Json& value, const char* name) {
  if (!value.is_string()) {
    return core::Result<core::MessageId>::failure(core::make_error(
        core::ErrorCode::invalid_argument, std::string(name) + " must be a string"));
  }
  return core::MessageId::parse(value.get_ref<const std::string&>());
}

}  // namespace

std::string_view to_string(const MessageType type) noexcept {
  for (const auto& [candidate, name] : kMessageNames) {
    if (candidate == type) {
      return name;
    }
  }
  return "UNKNOWN";
}

std::string_view to_string(const ProtocolErrorCode code) noexcept {
  switch (code) {
    case ProtocolErrorCode::malformed_frame:
      return "MALFORMED_FRAME";
    case ProtocolErrorCode::frame_too_large:
      return "FRAME_TOO_LARGE";
    case ProtocolErrorCode::invalid_json:
      return "INVALID_JSON";
    case ProtocolErrorCode::unsupported_version:
      return "UNSUPPORTED_VERSION";
    case ProtocolErrorCode::unknown_message_type:
      return "UNKNOWN_MESSAGE_TYPE";
    case ProtocolErrorCode::invalid_payload:
      return "INVALID_PAYLOAD";
    case ProtocolErrorCode::unauthorized_session:
      return "UNAUTHORIZED_SESSION";
    case ProtocolErrorCode::unknown_tower:
      return "UNKNOWN_TOWER";
    case ProtocolErrorCode::tower_unavailable:
      return "TOWER_UNAVAILABLE";
    case ProtocolErrorCode::target_at_capacity:
      return "TARGET_AT_CAPACITY";
    case ProtocolErrorCode::handover_not_better:
      return "HANDOVER_NOT_BETTER";
    case ProtocolErrorCode::transfer_expired:
      return "TRANSFER_EXPIRED";
    case ProtocolErrorCode::transfer_already_used:
      return "TRANSFER_ALREADY_USED";
    case ProtocolErrorCode::sequence_mismatch:
      return "SEQUENCE_MISMATCH";
    case ProtocolErrorCode::timeout:
      return "TIMEOUT";
    case ProtocolErrorCode::internal_error:
      return "INTERNAL_ERROR";
  }
  return "INTERNAL_ERROR";
}

core::Result<MessageType> parse_message_type(const std::string_view text) {
  for (const auto& [type, name] : kMessageNames) {
    if (name == text) {
      return core::Result<MessageType>::success(type);
    }
  }
  return core::Result<MessageType>::failure(
      core::make_error(core::ErrorCode::invalid_argument, "Unknown message type"));
}

core::Result<void> validate_payload(const MessageType type, const Json& payload) {
  using enum FieldKind;
  switch (type) {
    case MessageType::tower_register:
      return require_fields(payload, {{"id", string},
                                      {"host", string},
                                      {"port", nonnegative_integer},
                                      {"x_m", number},
                                      {"y_m", number},
                                      {"tx_power_dbm", number},
                                      {"capacity", nonnegative_integer}});
    case MessageType::tower_registered:
      return require_fields(payload,
                            {{"tower_id", string}, {"heartbeat_interval_ms", nonnegative_integer}});
    case MessageType::tower_heartbeat:
      return require_fields(payload,
                            {{"tower_id", string}, {"active_clients", nonnegative_integer}});
    case MessageType::heartbeat_ack:
      return require_fields(payload, {{"tower_id", string}, {"status", string}});
    case MessageType::discover:
      return require_fields(payload, {{"client_id", string}, {"x_m", number}, {"y_m", number}});
    case MessageType::discover_result:
      return require_fields(payload, {{"towers", array}});
    case MessageType::session_create:
      return require_fields(payload, {{"client_id", string}});
    case MessageType::session_created:
      return require_fields(payload, {{"session_id", string}, {"session_token", string}});
    case MessageType::client_attach:
      return require_fields(payload, {{"client_id", string},
                                      {"session_id", string},
                                      {"session_token", string},
                                      {"last_acked_seq", nonnegative_integer}});
    case MessageType::client_attached:
    case MessageType::handover_complete:
      return require_fields(payload, {{"session_id", string},
                                      {"serving_tower_id", string},
                                      {"next_seq", nonnegative_integer}});
    case MessageType::data:
      return require_fields(
          payload, {{"session_id", string}, {"seq", nonnegative_integer}, {"body", string}});
    case MessageType::data_ack:
      return require_fields(payload, {{"session_id", string}, {"seq", nonnegative_integer}});
    case MessageType::handover_request:
      return require_fields(payload, {{"session_id", string},
                                      {"session_token", string},
                                      {"from_tower_id", string},
                                      {"to_tower_id", string},
                                      {"serving_score_db", number},
                                      {"target_score_db", number},
                                      {"last_acked_seq", nonnegative_integer}});
    case MessageType::handover_granted:
      return require_fields(payload, {{"transfer_token", string},
                                      {"target_host", string},
                                      {"target_port", nonnegative_integer},
                                      {"expires_at_ms", nonnegative_integer}});
    case MessageType::handover_rejected:
      return require_fields(payload, {{"code", string}, {"retry_after_ms", nonnegative_integer}});
    case MessageType::handover_attach:
      return require_fields(payload, {{"session_id", string},
                                      {"transfer_token", string},
                                      {"last_acked_seq", nonnegative_integer}});
    case MessageType::handover_validate:
      return require_fields(
          payload,
          {{"session_id", string}, {"transfer_token", string}, {"target_tower_id", string}});
    case MessageType::handover_valid:
      return require_fields(payload, {{"client_id", string}, {"next_seq", nonnegative_integer}});
    case MessageType::client_detach:
      return require_fields(payload, {{"session_id", string}, {"reason", string}});
    case MessageType::detached:
      return require_fields(payload, {{"session_id", string}});
    case MessageType::ping:
    case MessageType::pong:
      return require_fields(payload, {{"nonce", string}});
    case MessageType::error:
      return require_fields(payload,
                            {{"code", string}, {"message", string}, {"retryable", boolean}});
  }
  return invalid_payload("Unknown message type");
}

core::Result<void> validate_envelope(const Envelope& envelope) {
  if (envelope.protocol_version != kProtocolVersion) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Unsupported protocol version"));
  }
  if (envelope.sent_at_ms < 0) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "sent_at_ms must be nonnegative"));
  }
  if (response_requires_correlation(envelope.type) && !envelope.correlation_id.has_value()) {
    return core::Result<void>::failure(core::make_error(
        core::ErrorCode::invalid_argument, "Response message requires correlation_id"));
  }
  return validate_payload(envelope.type, envelope.payload);
}

core::Result<Envelope> parse_envelope(const std::string_view json_text) {
  try {
    const Json root = Json::parse(json_text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
      return core::Result<Envelope>::failure(
          core::make_error(core::ErrorCode::invalid_argument, "Invalid JSON envelope"));
    }
    std::size_t nodes = 0;
    if (!json_within_limits(root, 0, nodes)) {
      return core::Result<Envelope>::failure(core::make_error(
          core::ErrorCode::invalid_argument, "JSON envelope exceeds nesting or node limits"));
    }

    constexpr std::array<std::string_view, 6> required{
        "protocol_version", "type", "message_id", "correlation_id", "sent_at_ms", "payload"};
    if (root.size() != required.size()) {
      return core::Result<Envelope>::failure(core::make_error(
          core::ErrorCode::invalid_argument, "Envelope contains missing or unknown fields"));
    }
    for (const std::string_view field : required) {
      if (!root.contains(field)) {
        return core::Result<Envelope>::failure(core::make_error(
            core::ErrorCode::invalid_argument, "Envelope is missing field: " + std::string(field)));
      }
    }
    if (!root["protocol_version"].is_number_unsigned() &&
        !root["protocol_version"].is_number_integer()) {
      return core::Result<Envelope>::failure(core::make_error(
          core::ErrorCode::invalid_argument, "protocol_version must be an integer"));
    }
    if (!root["type"].is_string() || !root["sent_at_ms"].is_number_integer() ||
        !root["payload"].is_object()) {
      return core::Result<Envelope>::failure(
          core::make_error(core::ErrorCode::invalid_argument, "Envelope field has invalid type"));
    }
    if (root["protocol_version"] != kProtocolVersion) {
      return core::Result<Envelope>::failure(
          core::make_error(core::ErrorCode::invalid_argument, "Unsupported protocol version"));
    }

    const auto type = parse_message_type(root["type"].get_ref<const std::string&>());
    const auto message_id = parse_message_id_field(root["message_id"], "message_id");
    if (!type) {
      return core::Result<Envelope>::failure(type.error());
    }
    if (!message_id) {
      return core::Result<Envelope>::failure(message_id.error());
    }

    std::optional<core::MessageId> correlation_id;
    if (!root["correlation_id"].is_null()) {
      const auto parsed = parse_message_id_field(root["correlation_id"], "correlation_id");
      if (!parsed) {
        return core::Result<Envelope>::failure(parsed.error());
      }
      correlation_id = parsed.value();
    }

    Envelope envelope{
        .protocol_version = root["protocol_version"].get<std::uint32_t>(),
        .type = type.value(),
        .message_id = message_id.value(),
        .correlation_id = std::move(correlation_id),
        .sent_at_ms = root["sent_at_ms"].get<std::int64_t>(),
        .payload = root["payload"],
    };
    const auto validation = validate_envelope(envelope);
    if (!validation) {
      return core::Result<Envelope>::failure(validation.error());
    }
    return core::Result<Envelope>::success(std::move(envelope));
  } catch (const Json::exception& exception) {
    return core::Result<Envelope>::failure(
        core::make_error(core::ErrorCode::invalid_argument,
                         std::string("Invalid JSON envelope value: ") + exception.what()));
  }
}

core::Result<std::string> serialize_envelope(const Envelope& envelope) {
  const auto validation = validate_envelope(envelope);
  if (!validation) {
    return core::Result<std::string>::failure(validation.error());
  }
  const Json root{
      {"protocol_version", envelope.protocol_version},
      {"type", to_string(envelope.type)},
      {"message_id", envelope.message_id.value()},
      {"correlation_id",
       envelope.correlation_id ? Json(envelope.correlation_id->value()) : Json(nullptr)},
      {"sent_at_ms", envelope.sent_at_ms},
      {"payload", envelope.payload},
  };
  std::string serialized = root.dump();
  if (serialized.size() > kMaximumFrameBodySize) {
    return core::Result<std::string>::failure(core::make_error(
        core::ErrorCode::frame_too_large, "Serialized envelope exceeds the frame limit"));
  }
  return core::Result<std::string>::success(std::move(serialized));
}

core::Result<Envelope> read_envelope(const net::Socket& socket) {
  auto body = read_frame(socket);
  if (!body) {
    return core::Result<Envelope>::failure(body.error());
  }
  const auto* data = reinterpret_cast<const char*>(body.value().data());
  return parse_envelope(std::string_view(data, body.value().size()));
}

core::Result<void> write_envelope(const net::Socket& socket, const Envelope& envelope) {
  const auto serialized = serialize_envelope(envelope);
  if (!serialized) {
    return core::Result<void>::failure(serialized.error());
  }
  const auto characters = std::span(serialized.value().data(), serialized.value().size());
  return write_frame(socket, std::as_bytes(characters));
}

}  // namespace cellsim::protocol
