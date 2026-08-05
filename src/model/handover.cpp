#include "cellsim/model/handover.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cellsim::model {
namespace {

bool has_capacity(const TowerCandidate& candidate) {
  return candidate.capacity > 0 && candidate.active_clients <= candidate.capacity &&
         candidate.reserved_slots <= candidate.capacity - candidate.active_clients &&
         candidate.active_clients + candidate.reserved_slots < candidate.capacity;
}

bool eligible(const TowerCandidate& candidate, const RadioParameters& parameters) {
  return candidate.available && has_capacity(candidate) && std::isfinite(candidate.rsrp_dbm) &&
         std::isfinite(candidate.score_db) &&
         candidate.rsrp_dbm >= parameters.minimum_usable_rsrp_dbm;
}

const TowerCandidate* best_candidate(const std::span<const TowerCandidate> candidates,
                                     const RadioParameters& parameters) {
  const TowerCandidate* best = nullptr;
  for (const TowerCandidate& candidate : candidates) {
    if (!eligible(candidate, parameters)) {
      continue;
    }
    if (best == nullptr || candidate.score_db > best->score_db ||
        (candidate.score_db == best->score_db && candidate.tower_id < best->tower_id)) {
      best = &candidate;
    }
  }
  return best;
}

const TowerCandidate* find_tower(const std::span<const TowerCandidate> candidates,
                                 const std::string_view tower_id) {
  const auto iterator = std::ranges::find(candidates, tower_id, &TowerCandidate::tower_id);
  return iterator == candidates.end() ? nullptr : &*iterator;
}

}  // namespace

core::Result<HandoverDecision> HandoverDecisionEngine::evaluate(
    const std::int64_t simulation_time_ms, const std::optional<std::string_view> serving_tower_id,
    const std::span<const TowerCandidate> candidates, const RadioParameters& parameters,
    const bool failure_recovery) {
  if (simulation_time_ms < 0) {
    return core::Result<HandoverDecision>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Simulation time must be nonnegative"));
  }
  const auto radio_validation = validate_radio_parameters(parameters);
  if (!radio_validation) {
    return core::Result<HandoverDecision>::failure(radio_validation.error());
  }

  const TowerCandidate* best = best_candidate(candidates, parameters);
  if (best == nullptr) {
    reset_candidate();
    return core::Result<HandoverDecision>::success({});
  }
  if (!serving_tower_id.has_value()) {
    reset_candidate();
    return core::Result<HandoverDecision>::success(HandoverDecision{
        .kind = HandoverDecisionKind::attach,
        .target_tower_id = best->tower_id,
    });
  }

  const TowerCandidate* serving = find_tower(candidates, *serving_tower_id);
  const bool serving_healthy = serving != nullptr && serving->available &&
                               std::isfinite(serving->score_db) && std::isfinite(serving->rsrp_dbm);
  if (failure_recovery) {
    reset_candidate();
    return core::Result<HandoverDecision>::success(HandoverDecision{
        .kind = HandoverDecisionKind::attach,
        .target_tower_id = best->tower_id,
    });
  }
  if (!serving_healthy) {
    reset_candidate();
    return core::Result<HandoverDecision>::success(HandoverDecision{
        .kind = HandoverDecisionKind::attach,
        .target_tower_id = best->tower_id,
    });
  }

  if (best->tower_id == *serving_tower_id ||
      best->score_db < serving->score_db + parameters.hysteresis_db) {
    reset_candidate();
    return core::Result<HandoverDecision>::success({});
  }

  if (!candidate_tower_id_.has_value() || *candidate_tower_id_ != best->tower_id) {
    candidate_tower_id_ = best->tower_id;
    candidate_since_ms_ = simulation_time_ms;
    return core::Result<HandoverDecision>::success({});
  }

  const bool time_to_trigger_complete =
      simulation_time_ms - *candidate_since_ms_ >= parameters.time_to_trigger_ms;
  const bool guard_complete =
      !last_success_ms_.has_value() ||
      simulation_time_ms - *last_success_ms_ >= parameters.ping_pong_guard_ms;
  if (!time_to_trigger_complete || !guard_complete) {
    return core::Result<HandoverDecision>::success({});
  }

  candidate_since_ms_ = simulation_time_ms;
  return core::Result<HandoverDecision>::success(HandoverDecision{
      .kind = HandoverDecisionKind::request_handover,
      .target_tower_id = best->tower_id,
  });
}

void HandoverDecisionEngine::record_success(const std::int64_t simulation_time_ms) noexcept {
  last_success_ms_ = simulation_time_ms;
  reset_candidate();
}

void HandoverDecisionEngine::reset_candidate() noexcept {
  candidate_tower_id_.reset();
  candidate_since_ms_.reset();
}

}  // namespace cellsim::model
