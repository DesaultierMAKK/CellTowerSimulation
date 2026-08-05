#include "cellsim/controller/server.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>

namespace cellsim::controller {
namespace {

class ConnectionCountGuard {
 public:
  explicit ConnectionCountGuard(std::atomic<std::size_t>& count) : count_(count) {}
  ~ConnectionCountGuard() { --count_; }

  ConnectionCountGuard(const ConnectionCountGuard&) = delete;
  ConnectionCountGuard& operator=(const ConnectionCountGuard&) = delete;

 private:
  std::atomic<std::size_t>& count_;
};

core::Result<void> set_reuse_address(const net::Socket& socket) {
  constexpr int enabled = 1;
  if (::setsockopt(socket.native_handle(), SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) !=
      0) {
    return core::Result<void>::failure(core::make_system_error("setsockopt(SO_REUSEADDR)"));
  }
  return core::Result<void>::success();
}

void set_connection_timeouts(const net::Socket& socket) {
  constexpr timeval timeout{.tv_sec = 1, .tv_usec = 0};
  static_cast<void>(
      ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
  static_cast<void>(
      ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)));
}

ControllerError invalid_request(std::string message) {
  return ControllerError{
      .code = ControllerErrorCode::invalid_request,
      .message = std::move(message),
      .retryable = false,
  };
}

}  // namespace

ControllerServer::ControllerServer(ControllerServerConfig config,
                                   IdentifierGenerator identifier_generator)
    : config_(std::move(config)), state_(std::move(identifier_generator)) {}

ControllerServer::~ControllerServer() { stop(); }

core::Result<void> ControllerServer::start() {
  std::scoped_lock lock(lifecycle_mutex_);
  if (running_.load()) {
    return core::Result<void>::failure(core::make_error(core::ErrorCode::invalid_argument,
                                                        "Controller server is already running"));
  }
  if (config_.heartbeat_interval_ms <= 0 || config_.heartbeat_timeout_ms <= 0 ||
      config_.transfer_timeout_ms <= 0 || !std::isfinite(config_.handover_hysteresis_db) ||
      config_.handover_hysteresis_db < 0.0 || config_.maximum_connections == 0 ||
      config_.listen_backlog <= 0) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid controller server config"));
  }

  auto socket = net::Socket::create_tcp_ipv4();
  if (!socket) {
    return core::Result<void>::failure(socket.error());
  }
  listener_ = std::move(socket).value();
  const auto reuse = set_reuse_address(listener_);
  if (!reuse) {
    static_cast<void>(listener_.close());
    return reuse;
  }
  const auto bound = net::bind(listener_, config_.endpoint);
  if (!bound) {
    static_cast<void>(listener_.close());
    return bound;
  }
  const auto listening = net::listen(listener_, config_.listen_backlog);
  if (!listening) {
    static_cast<void>(listener_.close());
    return listening;
  }
  auto endpoint = net::local_endpoint(listener_);
  if (!endpoint) {
    static_cast<void>(listener_.close());
    return core::Result<void>::failure(endpoint.error());
  }

  bound_endpoint_ = endpoint.value();
  started_at_ = std::chrono::steady_clock::now();
  running_.store(true);
  accept_thread_ = std::jthread([this](const std::stop_token token) { accept_loop(token); });
  return core::Result<void>::success();
}

void ControllerServer::stop() noexcept {
  std::scoped_lock lock(lifecycle_mutex_);
  if (!running_.exchange(false)) {
    return;
  }
  accept_thread_.request_stop();
  static_cast<void>(listener_.shutdown_both());
  if (accept_thread_.joinable()) {
    accept_thread_.join();
  }
  for (ConnectionThread& worker : connection_threads_) {
    worker.thread.request_stop();
  }
  for (ConnectionThread& worker : connection_threads_) {
    if (worker.thread.joinable()) {
      worker.thread.join();
    }
  }
  connection_threads_.clear();
  static_cast<void>(listener_.close());
  bound_endpoint_.reset();
}

bool ControllerServer::running() const noexcept { return running_.load(); }

std::optional<net::Ipv4Endpoint> ControllerServer::bound_endpoint() const {
  std::scoped_lock lock(lifecycle_mutex_);
  return bound_endpoint_;
}

ControllerState& ControllerServer::state() noexcept { return state_; }

const ControllerState& ControllerServer::state() const noexcept { return state_; }

void ControllerServer::accept_loop(const std::stop_token stop_token) {
  while (!stop_token.stop_requested()) {
    std::erase_if(connection_threads_,
                  [](const ConnectionThread& worker) { return worker.completed->load(); });
    pollfd descriptor{
        .fd = listener_.native_handle(),
        .events = POLLIN,
        .revents = 0,
    };
    const int status = ::poll(&descriptor, 1, 100);
    if (status < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    if (status == 0 || (descriptor.revents & POLLIN) == 0) {
      continue;
    }
    auto accepted = net::accept(listener_);
    if (!accepted) {
      if (stop_token.stop_requested()) {
        break;
      }
      continue;
    }
    if (active_connections_.load() >= config_.maximum_connections) {
      static_cast<void>(accepted.value().close());
      continue;
    }
    ++active_connections_;
    auto completed = std::make_shared<std::atomic<bool>>(false);
    connection_threads_.push_back(ConnectionThread{
        .thread = std::jthread([this, socket = std::move(accepted).value(),
                                completed](const std::stop_token token) mutable {
          serve_connection(std::move(socket), token);
          completed->store(true);
        }),
        .completed = std::move(completed),
    });
  }
}

void ControllerServer::serve_connection(net::Socket socket, const std::stop_token stop_token) {
  ConnectionCountGuard guard(active_connections_);
  set_connection_timeouts(socket);
  if (stop_token.stop_requested()) {
    return;
  }
  const auto request = protocol::read_envelope(socket);
  if (!request) {
    return;
  }
  const std::int64_t now_ms = elapsed_ms();
  protocol::Envelope reply = dispatch(request.value(), now_ms);
  static_cast<void>(protocol::write_envelope(socket, reply));
  static_cast<void>(socket.shutdown_both());
}

protocol::Envelope ControllerServer::dispatch(const protocol::Envelope& request,
                                              const std::int64_t now_ms) {
  try {
    const auto& payload = request.payload;
    switch (request.type) {
      case protocol::MessageType::tower_register: {
        const auto registered = state_.register_tower(
            TowerRegistration{
                .tower_id = payload.at("id").get<std::string>(),
                .host = payload.at("host").get<std::string>(),
                .port = payload.at("port").get<std::uint16_t>(),
                .position = {.x_m = payload.at("x_m").get<double>(),
                             .y_m = payload.at("y_m").get<double>()},
                .tx_power_dbm = payload.at("tx_power_dbm").get<double>(),
                .capacity = payload.at("capacity").get<std::size_t>(),
            },
            now_ms);
        if (!registered) {
          return error_response(request, registered.error(), now_ms);
        }
        return response(request, protocol::MessageType::tower_registered,
                        {{"tower_id", registered.value().registration.tower_id},
                         {"heartbeat_interval_ms", config_.heartbeat_interval_ms}},
                        now_ms);
      }
      case protocol::MessageType::tower_heartbeat: {
        const auto heartbeat =
            state_.heartbeat(payload.at("tower_id").get<std::string>(),
                             payload.at("active_clients").get<std::size_t>(), now_ms);
        if (!heartbeat) {
          return error_response(request, heartbeat.error(), now_ms);
        }
        return response(request, protocol::MessageType::heartbeat_ack,
                        {{"tower_id", heartbeat.value().registration.tower_id}, {"status", "LIVE"}},
                        now_ms);
      }
      case protocol::MessageType::discover: {
        const auto towers = state_.discover(now_ms, config_.heartbeat_timeout_ms);
        nlohmann::json entries = nlohmann::json::array();
        for (const TowerRecord& tower : towers) {
          entries.push_back({
              {"tower_id", tower.registration.tower_id},
              {"host", tower.registration.host},
              {"port", tower.registration.port},
              {"x_m", tower.registration.position.x_m},
              {"y_m", tower.registration.position.y_m},
              {"tx_power_dbm", tower.registration.tx_power_dbm},
              {"capacity", tower.registration.capacity},
              {"active_clients", tower.active_clients},
              {"reserved_slots", tower.reserved_slots},
          });
        }
        return response(request, protocol::MessageType::discover_result,
                        {{"towers", std::move(entries)}}, now_ms);
      }
      case protocol::MessageType::session_create: {
        const auto created =
            state_.create_session(payload.at("client_id").get<std::string>(), now_ms);
        if (!created) {
          return error_response(request, created.error(), now_ms);
        }
        return response(request, protocol::MessageType::session_created,
                        {{"session_id", created.value().session_id},
                         {"session_token", created.value().session_token}},
                        now_ms);
      }
      case protocol::MessageType::client_attach: {
        const std::uint64_t last_acked_seq = payload.at("last_acked_seq").get<std::uint64_t>();
        if (!payload.contains("tower_id") || !payload.at("tower_id").is_string() ||
            last_acked_seq == std::numeric_limits<std::uint64_t>::max()) {
          return error_response(request, invalid_request("Invalid controller attach payload"),
                                now_ms);
        }
        if (payload.value("recovery", false)) {
          const auto recovering =
              state_.begin_recovery(payload.at("session_id").get<std::string>(),
                                    payload.at("session_token").get<std::string>(), last_acked_seq);
          if (!recovering) {
            return error_response(request, recovering.error(), now_ms);
          }
        }
        const auto activated =
            state_.activate_session(payload.at("session_id").get<std::string>(),
                                    payload.at("session_token").get<std::string>(),
                                    payload.at("tower_id").get<std::string>(), last_acked_seq);
        if (!activated) {
          return error_response(request, activated.error(), now_ms);
        }
        return response(request, protocol::MessageType::client_attached,
                        {{"session_id", activated.value().session_id},
                         {"serving_tower_id", *activated.value().serving_tower_id},
                         {"next_seq", activated.value().last_acked_seq + 1}},
                        now_ms);
      }
      case protocol::MessageType::handover_request: {
        const auto granted = state_.request_handover(
            payload.at("session_id").get<std::string>(),
            payload.at("session_token").get<std::string>(),
            payload.at("from_tower_id").get<std::string>(),
            payload.at("to_tower_id").get<std::string>(),
            payload.at("serving_score_db").get<double>(),
            payload.at("target_score_db").get<double>(), config_.handover_hysteresis_db,
            payload.at("last_acked_seq").get<std::uint64_t>(), now_ms, config_.transfer_timeout_ms);
        if (!granted) {
          return response(
              request, protocol::MessageType::handover_rejected,
              {{"code", to_string(granted.error().code)},
               {"retry_after_ms", granted.error().retryable ? config_.heartbeat_interval_ms : 0}},
              now_ms);
        }
        return response(request, protocol::MessageType::handover_granted,
                        {{"transfer_token", granted.value().transfer_token},
                         {"target_host", granted.value().target_host},
                         {"target_port", granted.value().target_port},
                         {"expires_at_ms", granted.value().expires_at_ms}},
                        now_ms);
      }
      case protocol::MessageType::handover_validate: {
        const auto validated =
            state_.validate_handover(payload.at("session_id").get<std::string>(),
                                     payload.at("transfer_token").get<std::string>(),
                                     payload.at("target_tower_id").get<std::string>(), now_ms);
        if (!validated) {
          return error_response(request, validated.error(), now_ms);
        }
        return response(
            request, protocol::MessageType::handover_valid,
            {{"client_id", validated.value().client_id}, {"next_seq", validated.value().next_seq}},
            now_ms);
      }
      case protocol::MessageType::client_detach: {
        if (!payload.contains("session_token") || !payload.at("session_token").is_string()) {
          return error_response(request, invalid_request("Invalid controller detach payload"),
                                now_ms);
        }
        const auto closed = state_.close_session(payload.at("session_id").get<std::string>(),
                                                 payload.at("session_token").get<std::string>());
        if (!closed) {
          return error_response(request, closed.error(), now_ms);
        }
        return response(request, protocol::MessageType::detached,
                        {{"session_id", payload.at("session_id").get<std::string>()}}, now_ms);
      }
      default:
        return error_response(
            request, invalid_request("Message type is not handled by the controller"), now_ms);
    }
  } catch (const nlohmann::json::exception&) {
    return error_response(request, invalid_request("Payload value is out of range"), now_ms);
  }
}

protocol::Envelope ControllerServer::response(const protocol::Envelope& request,
                                              const protocol::MessageType type,
                                              nlohmann::json payload, const std::int64_t now_ms) {
  const std::string id = "controller-" + std::to_string(next_message_id_.fetch_add(1));
  return protocol::Envelope{
      .protocol_version = protocol::kProtocolVersion,
      .type = type,
      .message_id = core::MessageId::parse(id).value(),
      .correlation_id = request.message_id,
      .sent_at_ms = now_ms,
      .payload = std::move(payload),
  };
}

protocol::Envelope ControllerServer::error_response(const protocol::Envelope& request,
                                                    const ControllerError& error,
                                                    const std::int64_t now_ms) {
  return response(
      request, protocol::MessageType::error,
      {{"code", to_string(error.code)}, {"message", error.message}, {"retryable", error.retryable}},
      now_ms);
}

std::int64_t ControllerServer::elapsed_ms() const noexcept {
  if (config_.time_provider) {
    return std::max<std::int64_t>(0, config_.time_provider());
  }
  const auto elapsed = std::chrono::steady_clock::now() - started_at_;
  return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
}

}  // namespace cellsim::controller
