#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "cellsim/core/result.hpp"
#include "cellsim/model/config.hpp"
#include "cellsim/visualization/snapshot_channel.hpp"

namespace cellsim::runner {

/// Peak active-client evidence for one tower.
struct TowerRunSummary {
  std::string tower_id;
  std::size_t capacity{};
  std::size_t maximum_active_clients{};
};

/// Deterministic machine-readable outcome of one integrated run.
struct RunSummary {
  std::string scenario_name;
  std::uint64_t seed{};
  std::int64_t duration_ms{};
  std::size_t tower_count{};
  std::size_t client_count{};
  std::uint64_t snapshots_published{};
  std::uint64_t frames_sent{};
  std::uint64_t frames_acknowledged{};
  std::uint64_t sequence_gaps{};
  std::uint64_t duplicate_sequences{};
  std::uint64_t handovers_attempted{};
  std::uint64_t handovers_succeeded{};
  std::uint64_t handovers_failed{};
  std::uint64_t reconnects{};
  std::uint64_t fatal_errors{};
  bool interrupted{};
  bool success{};
  std::vector<TowerRunSummary> towers;
};

/// Output and display settings for an integrated run.
struct RunOptions {
  std::filesystem::path output_directory{"results/latest"};
  bool force{};
  bool headless{};
};

/// Owns the complete controller, tower, client, fault, output, and snapshot lifecycle.
class SimulationRunner {
 public:
  SimulationRunner(model::Scenario scenario, RunOptions options);
  ~SimulationRunner();

  SimulationRunner(const SimulationRunner&) = delete;
  SimulationRunner& operator=(const SimulationRunner&) = delete;

  /// Starts the simulation worker while leaving rendering to the calling thread.
  [[nodiscard]] core::Result<void> start();
  /// Joins a started worker and returns its final summary.
  [[nodiscard]] core::Result<RunSummary> join();
  /// Runs synchronously; intended for headless execution.
  [[nodiscard]] core::Result<RunSummary> run();
  /// Requests the shared idempotent stop path.
  void request_stop() noexcept;

  [[nodiscard]] bool running() const noexcept;
  /// Returns the bounded immutable renderer handoff.
  [[nodiscard]] visualization::SnapshotChannel& snapshots() noexcept;

 private:
  class Implementation;
  std::unique_ptr<Implementation> implementation_;
};

}  // namespace cellsim::runner
