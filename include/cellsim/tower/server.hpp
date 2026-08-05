#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <unordered_set>
#include <vector>

#include "cellsim/controller/client.hpp"
#include "cellsim/controller/state.hpp"
#include "cellsim/core/result.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/message.hpp"

namespace cellsim::tower {

/// Tower registration, controller, heartbeat, and concurrency settings.
struct TowerServerConfig {
  controller::TowerRegistration registration;
  net::Ipv4Endpoint controller_endpoint{net::Ipv4Endpoint::loopback(0)};
  std::int64_t heartbeat_interval_ms{500};
  std::size_t maximum_connections{128};
  int listen_backlog{64};
};

/// Concurrent tower service for attach, DATA, and handover attach messages.
class TowerServer {
 public:
  explicit TowerServer(TowerServerConfig config);
  ~TowerServer();

  TowerServer(const TowerServer&) = delete;
  TowerServer& operator=(const TowerServer&) = delete;

  /// Registers, binds, and starts accept and heartbeat workers.
  [[nodiscard]] core::Result<void> start();
  /// Idempotently closes sockets and joins every managed thread.
  void stop() noexcept;

  [[nodiscard]] bool running() const noexcept;
  [[nodiscard]] std::optional<net::Ipv4Endpoint> bound_endpoint() const;
  [[nodiscard]] std::size_t active_clients() const noexcept;
  /// Sends an immediate heartbeat, primarily for deterministic tests.
  [[nodiscard]] core::Result<void> heartbeat();

 private:
  struct ConnectionThread {
    std::jthread thread;
    std::shared_ptr<std::atomic<bool>> completed;
  };

  void accept_loop(std::stop_token stop_token);
  void heartbeat_loop(std::stop_token stop_token);
  void serve_client(net::Socket socket, std::stop_token stop_token);
  [[nodiscard]] protocol::Envelope response(const protocol::Envelope& request,
                                            protocol::MessageType type, nlohmann::json payload);

  TowerServerConfig config_;
  controller::ControllerClient controller_;
  net::Socket listener_;
  mutable std::mutex lifecycle_mutex_;
  std::optional<net::Ipv4Endpoint> bound_endpoint_;
  std::jthread accept_thread_;
  std::jthread heartbeat_thread_;
  std::vector<ConnectionThread> connection_threads_;
  std::mutex connections_mutex_;
  std::unordered_set<int> client_sockets_;
  std::mutex sessions_mutex_;
  std::unordered_set<std::string> active_sessions_;
  std::atomic<std::size_t> active_clients_{0};
  std::atomic<std::uint64_t> next_message_id_{1};
  std::atomic<bool> running_{false};
  std::chrono::steady_clock::time_point started_at_{};
};

}  // namespace cellsim::tower
