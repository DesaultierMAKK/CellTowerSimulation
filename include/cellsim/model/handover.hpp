#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "cellsim/core/result.hpp"
#include "cellsim/model/signal.hpp"

namespace cellsim::model {

/// A discovered tower and its current selection/capacity state.
struct TowerCandidate {
  std::string tower_id;
  double rsrp_dbm{};
  double score_db{};
  bool available{};
  std::size_t active_clients{};
  std::size_t reserved_slots{};
  std::size_t capacity{};
};

/// Action selected by the stateful handover policy.
enum class HandoverDecisionKind {
  none,
  attach,
  request_handover,
};

/// Handover action plus an optional target tower.
struct HandoverDecision {
  HandoverDecisionKind kind{HandoverDecisionKind::none};
  std::optional<std::string> target_tower_id;
};

/// Stateful hysteresis, time-to-trigger, and ping-pong decision policy.
class HandoverDecisionEngine {
 public:
  /// Evaluates candidates at a logical time without performing network I/O.
  [[nodiscard]] core::Result<HandoverDecision> evaluate(
      std::int64_t simulation_time_ms, std::optional<std::string_view> serving_tower_id,
      std::span<const TowerCandidate> candidates, const RadioParameters& parameters,
      bool failure_recovery = false);

  /// Records a completed attach/handover for the ping-pong guard.
  void record_success(std::int64_t simulation_time_ms) noexcept;
  /// Clears a pending time-to-trigger candidate.
  void reset_candidate() noexcept;

 private:
  std::optional<std::string> candidate_tower_id_;
  std::optional<std::int64_t> candidate_since_ms_;
  std::optional<std::int64_t> last_success_ms_;
};

}  // namespace cellsim::model
