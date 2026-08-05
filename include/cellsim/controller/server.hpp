#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

#include "cellsim/controller/state.hpp"
#include "cellsim/core/result.hpp"
#include "cellsim/net/endpoint.hpp"
#include "cellsim/net/socket.hpp"
#include "cellsim/protocol/message.hpp"

namespace cellsim::controller {

/// Endpoint, timeout, handover, and concurrency limits for the controller.
struct ControllerServerConfig {
  net::Ipv4Endpoint endpoint{net::Ipv4Endpoint::loopback(0)};
  std::int64_t heartbeat_interval_ms{500};
  std::int64_t heartbeat_timeout_ms{2'000};
  std::int64_t transfer_timeout_ms{5'000};
  double handover_hysteresis_db{3.0};
  std::size_t maximum_connections{128};
  int listen_backlog{64};
  std::function<std::int64_t()> time_provider{};
};

/// Concurrent framed-JSON controller service over real TCP sockets.
class ControllerServer {
 public:
  explicit ControllerServer(ControllerServerConfig config,
                            IdentifierGenerator identifier_generator = {});
  ~ControllerServer();

  ControllerServer(const ControllerServer&) = delete;
  ControllerServer& operator=(const ControllerServer&) = delete;
  ControllerServer(ControllerServer&&) = delete;
  ControllerServer& operator=(ControllerServer&&) = delete;

  /// Binds the listener and starts the managed accept thread.
  [[nodiscard]] core::Result<void> start();
  /// Idempotently closes sockets and joins all managed threads.
  void stop() noexcept;

  [[nodiscard]] bool running() const noexcept;
  [[nodiscard]] std::optional<net::Ipv4Endpoint> bound_endpoint() const;
  /// Exposes state for deterministic integration inspection.
  [[nodiscard]] ControllerState& state() noexcept;
  [[nodiscard]] const ControllerState& state() const noexcept;

 private:
  struct ConnectionThread {
    std::jthread thread;
    std::shared_ptr<std::atomic<bool>> completed;
  };

  void accept_loop(std::stop_token stop_token);
  void serve_connection(net::Socket socket, std::stop_token stop_token);
  [[nodiscard]] protocol::Envelope dispatch(const protocol::Envelope& request, std::int64_t now_ms);
  [[nodiscard]] protocol::Envelope response(const protocol::Envelope& request,
                                            protocol::MessageType type, nlohmann::json payload,
                                            std::int64_t now_ms);
  [[nodiscard]] protocol::Envelope error_response(const protocol::Envelope& request,
                                                  const ControllerError& error,
                                                  std::int64_t now_ms);
  [[nodiscard]] std::int64_t elapsed_ms() const noexcept;

  ControllerServerConfig config_;
  ControllerState state_;
  net::Socket listener_;
  mutable std::mutex lifecycle_mutex_;
  std::optional<net::Ipv4Endpoint> bound_endpoint_;
  std::jthread accept_thread_;
  std::vector<ConnectionThread> connection_threads_;
  std::atomic<std::size_t> active_connections_{0};
  std::atomic<std::uint64_t> next_message_id_{1};
  std::atomic<bool> running_{false};
  std::chrono::steady_clock::time_point started_at_{};
};

}  // namespace cellsim::controller
