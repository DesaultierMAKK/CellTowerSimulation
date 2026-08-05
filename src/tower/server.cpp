#include "cellsim/tower/server.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <string>
#include <utility>

#include "cellsim/core/error.hpp"
#include "cellsim/core/id.hpp"

namespace cellsim::tower {
namespace {

class ActiveClientGuard {
 public:
  ActiveClientGuard(std::atomic<std::size_t>& count, std::mutex& mutex,
                    std::unordered_set<std::string>& sessions, std::string session_id)
      : count_(count), mutex_(mutex), sessions_(sessions), session_id_(std::move(session_id)) {
    std::scoped_lock lock(mutex_);
    claimed_ = sessions_.insert(session_id_).second;
    if (claimed_) {
      ++count_;
    }
  }
  ~ActiveClientGuard() {
    if (claimed_) {
      std::scoped_lock lock(mutex_);
      sessions_.erase(session_id_);
      --count_;
    }
  }

  ActiveClientGuard(const ActiveClientGuard&) = delete;
  ActiveClientGuard& operator=(const ActiveClientGuard&) = delete;

  [[nodiscard]] bool claimed() const noexcept { return claimed_; }

 private:
  std::atomic<std::size_t>& count_;
  std::mutex& mutex_;
  std::unordered_set<std::string>& sessions_;
  std::string session_id_;
  bool claimed_{};
};

class SocketRegistrationGuard {
 public:
  SocketRegistrationGuard(std::mutex& mutex, std::unordered_set<int>& sockets, const int socket)
      : mutex_(mutex), sockets_(sockets), socket_(socket) {
    std::scoped_lock lock(mutex_);
    sockets_.insert(socket_);
  }
  ~SocketRegistrationGuard() {
    std::scoped_lock lock(mutex_);
    sockets_.erase(socket_);
  }

  SocketRegistrationGuard(const SocketRegistrationGuard&) = delete;
  SocketRegistrationGuard& operator=(const SocketRegistrationGuard&) = delete;

 private:
  std::mutex& mutex_;
  std::unordered_set<int>& sockets_;
  int socket_;
};

void set_timeouts(const net::Socket& socket) {
  constexpr timeval timeout{.tv_sec = 30, .tv_usec = 0};
  static_cast<void>(
      ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
  static_cast<void>(
      ::setsockopt(socket.native_handle(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)));
}

core::Result<void> set_reuse_address(const net::Socket& socket) {
  constexpr int enabled = 1;
  if (::setsockopt(socket.native_handle(), SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) !=
      0) {
    return core::Result<void>::failure(core::make_system_error("setsockopt(SO_REUSEADDR)"));
  }
  return core::Result<void>::success();
}

}  // namespace

TowerServer::TowerServer(TowerServerConfig config)
    : config_(std::move(config)), controller_(config_.controller_endpoint) {}

TowerServer::~TowerServer() { stop(); }

core::Result<void> TowerServer::start() {
  std::scoped_lock lock(lifecycle_mutex_);
  if (running_.load() || config_.heartbeat_interval_ms <= 0 || config_.maximum_connections == 0 ||
      config_.listen_backlog <= 0) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid or running tower server"));
  }
  auto created = net::Socket::create_tcp_ipv4();
  if (!created) {
    return core::Result<void>::failure(created.error());
  }
  listener_ = std::move(created).value();
  const auto reuse = set_reuse_address(listener_);
  if (!reuse) {
    return reuse;
  }
  const auto endpoint =
      net::Ipv4Endpoint::create(config_.registration.host, config_.registration.port);
  if (!endpoint) {
    return core::Result<void>::failure(endpoint.error());
  }
  const auto bound = net::bind(listener_, endpoint.value());
  if (!bound) {
    return bound;
  }
  const auto listening = net::listen(listener_, config_.listen_backlog);
  if (!listening) {
    return listening;
  }
  auto local = net::local_endpoint(listener_);
  if (!local) {
    return core::Result<void>::failure(local.error());
  }
  config_.registration.port = local.value().port();
  const auto registered = controller_.register_tower(config_.registration);
  if (!registered) {
    static_cast<void>(listener_.close());
    return registered;
  }
  bound_endpoint_ = local.value();
  started_at_ = std::chrono::steady_clock::now();
  running_.store(true);
  accept_thread_ = std::jthread([this](const std::stop_token token) { accept_loop(token); });
  heartbeat_thread_ = std::jthread([this](const std::stop_token token) { heartbeat_loop(token); });
  return core::Result<void>::success();
}

void TowerServer::stop() noexcept {
  std::scoped_lock lock(lifecycle_mutex_);
  if (!running_.exchange(false)) {
    return;
  }
  accept_thread_.request_stop();
  heartbeat_thread_.request_stop();
  static_cast<void>(listener_.shutdown_both());
  if (accept_thread_.joinable()) {
    accept_thread_.join();
  }
  for (ConnectionThread& worker : connection_threads_) {
    worker.thread.request_stop();
  }
  {
    std::scoped_lock connections_lock(connections_mutex_);
    for (const int socket : client_sockets_) {
      static_cast<void>(::shutdown(socket, SHUT_RDWR));
    }
  }
  if (heartbeat_thread_.joinable()) {
    heartbeat_thread_.join();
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

bool TowerServer::running() const noexcept { return running_.load(); }

std::optional<net::Ipv4Endpoint> TowerServer::bound_endpoint() const {
  std::scoped_lock lock(lifecycle_mutex_);
  return bound_endpoint_;
}

std::size_t TowerServer::active_clients() const noexcept { return active_clients_.load(); }

core::Result<void> TowerServer::heartbeat() {
  return controller_.heartbeat(config_.registration.tower_id, active_clients_.load());
}

void TowerServer::accept_loop(const std::stop_token stop_token) {
  while (!stop_token.stop_requested()) {
    std::erase_if(connection_threads_,
                  [](const ConnectionThread& worker) { return worker.completed->load(); });
    pollfd descriptor{.fd = listener_.native_handle(), .events = POLLIN, .revents = 0};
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
    if (connection_threads_.size() >= config_.maximum_connections) {
      static_cast<void>(accepted.value().close());
      continue;
    }
    auto completed = std::make_shared<std::atomic<bool>>(false);
    connection_threads_.push_back(ConnectionThread{
        .thread = std::jthread([this, socket = std::move(accepted).value(),
                                completed](const std::stop_token token) mutable {
          serve_client(std::move(socket), token);
          completed->store(true);
        }),
        .completed = std::move(completed),
    });
  }
}

void TowerServer::heartbeat_loop(const std::stop_token stop_token) {
  std::mutex wait_mutex;
  std::condition_variable_any wake;
  std::unique_lock lock(wait_mutex);
  while (!stop_token.stop_requested()) {
    static_cast<void>(heartbeat());
    wake.wait_for(lock, stop_token, std::chrono::milliseconds(config_.heartbeat_interval_ms),
                  [] { return false; });
  }
}

void TowerServer::serve_client(net::Socket socket, const std::stop_token stop_token) {
  SocketRegistrationGuard socket_registration(connections_mutex_, client_sockets_,
                                              socket.native_handle());
  if (stop_token.stop_requested()) {
    return;
  }
  set_timeouts(socket);
  auto attach = protocol::read_envelope(socket);
  if (!attach || stop_token.stop_requested()) {
    return;
  }

  std::string session_id;
  std::string session_token;
  std::uint64_t next_sequence = 0;
  protocol::MessageType reply_type = protocol::MessageType::error;
  try {
    session_id = attach.value().payload.at("session_id").get<std::string>();
    if (attach.value().payload.contains("session_token")) {
      session_token = attach.value().payload.at("session_token").get<std::string>();
    }
    if (attach.value().type == protocol::MessageType::client_attach) {
      const std::string client_id = attach.value().payload.at("client_id").get<std::string>();
      const std::uint64_t last = attach.value().payload.at("last_acked_seq").get<std::uint64_t>();
      const bool recovery = attach.value().payload.value("recovery", false);
      auto activated = controller_.activate_session(client_id, session_id, session_token,
                                                    config_.registration.tower_id, last, recovery);
      if (!activated || last == std::numeric_limits<std::uint64_t>::max()) {
        return;
      }
      next_sequence = last + 1;
      reply_type = protocol::MessageType::client_attached;
    } else if (attach.value().type == protocol::MessageType::handover_attach) {
      const std::string transfer_token =
          attach.value().payload.at("transfer_token").get<std::string>();
      const std::uint64_t last = attach.value().payload.at("last_acked_seq").get<std::uint64_t>();
      auto validated =
          controller_.validate_handover(session_id, transfer_token, config_.registration.tower_id);
      if (!validated || last == std::numeric_limits<std::uint64_t>::max() ||
          validated.value().next_seq != last + 1) {
        return;
      }
      next_sequence = validated.value().next_seq;
      reply_type = protocol::MessageType::handover_complete;
    } else {
      return;
    }
  } catch (const nlohmann::json::exception&) {
    return;
  }

  ActiveClientGuard active_guard(active_clients_, sessions_mutex_, active_sessions_, session_id);
  if (!active_guard.claimed()) {
    return;
  }
  if (!protocol::write_envelope(socket,
                                response(attach.value(), reply_type,
                                         {{"session_id", session_id},
                                          {"serving_tower_id", config_.registration.tower_id},
                                          {"next_seq", next_sequence}}))) {
    return;
  }

  while (!stop_token.stop_requested()) {
    auto request = protocol::read_envelope(socket);
    if (!request) {
      return;
    }
    if (request.value().type == protocol::MessageType::client_detach) {
      if (!session_token.empty()) {
        static_cast<void>(controller_.close_session(session_id, session_token));
      }
      static_cast<void>(protocol::write_envelope(
          socket, response(request.value(), protocol::MessageType::detached,
                           {{"session_id", session_id}})));
      return;
    }
    if (request.value().type != protocol::MessageType::data) {
      return;
    }
    const auto& payload = request.value().payload;
    if (payload.at("session_id").get<std::string>() != session_id ||
        payload.at("seq").get<std::uint64_t>() != next_sequence) {
      return;
    }
    const std::uint64_t acknowledged = next_sequence;
    if (next_sequence == std::numeric_limits<std::uint64_t>::max()) {
      return;
    }
    ++next_sequence;
    if (!protocol::write_envelope(socket,
                                  response(request.value(), protocol::MessageType::data_ack,
                                           {{"session_id", session_id}, {"seq", acknowledged}}))) {
      return;
    }
  }
}

protocol::Envelope TowerServer::response(const protocol::Envelope& request,
                                         const protocol::MessageType type, nlohmann::json payload) {
  const std::string id = "tower-" + std::to_string(next_message_id_.fetch_add(1));
  const auto elapsed = std::chrono::steady_clock::now() - started_at_;
  return protocol::Envelope{
      .protocol_version = protocol::kProtocolVersion,
      .type = type,
      .message_id = core::MessageId::parse(id).value(),
      .correlation_id = request.message_id,
      .sent_at_ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(),
      .payload = std::move(payload),
  };
}

}  // namespace cellsim::tower
