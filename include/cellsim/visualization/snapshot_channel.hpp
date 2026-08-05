#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>

#include "cellsim/visualization/snapshot.hpp"

namespace cellsim::visualization {

/// Monotonic sequence number paired with a complete snapshot value.
struct SequencedSnapshot {
  std::uint64_t sequence{};
  SimulationSnapshot snapshot;
};

/// Thread-safe bounded latest-value handoff between runner and renderer.
class SnapshotChannel {
 public:
  /// Replaces the current snapshot and wakes waiting consumers.
  void publish(SimulationSnapshot snapshot);
  /// Closes the channel and wakes all waiters.
  void close() noexcept;

  /// Waits up to a deadline for a snapshot newer than the supplied sequence.
  [[nodiscard]] std::optional<SequencedSnapshot> wait_next(std::uint64_t after_sequence,
                                                           std::chrono::milliseconds timeout) const;
  /// Returns the current latest snapshot without waiting.
  [[nodiscard]] std::optional<SequencedSnapshot> latest() const;
  /// Returns the total number of published snapshots.
  [[nodiscard]] std::uint64_t published_count() const noexcept;
  /// Reports whether no further snapshots will be published.
  [[nodiscard]] bool closed() const noexcept;

 private:
  mutable std::mutex mutex_;
  mutable std::condition_variable condition_;
  std::optional<SequencedSnapshot> latest_;
  std::uint64_t published_count_{};
  bool closed_{};
};

}  // namespace cellsim::visualization
