#pragma once

#include <cstddef>

#include "cellsim/core/result.hpp"
#include "cellsim/model/trajectory.hpp"

namespace cellsim::model {

/// Tunable parameters for the simplified deterministic radio model.
struct RadioParameters {
  double reference_distance_m{1.0};
  double reference_path_loss_db{32.4};
  double path_loss_exponent{2.7};
  double load_penalty_db{6.0};
  double hysteresis_db{3.0};
  std::int64_t time_to_trigger_ms{1'000};
  double minimum_usable_rsrp_dbm{-110.0};
  std::int64_t ping_pong_guard_ms{3'000};
};

/// Tower state required to calculate one signal sample.
struct TowerSignalInput {
  Position position;
  double tx_power_dbm{};
  std::size_t capacity{};
  std::size_t active_clients{};
  std::size_t reserved_slots{};
};

/// Derived distance, loss, received power, utilization, and selection score.
struct SignalSample {
  double distance_m{};
  double path_loss_db{};
  double rsrp_dbm{};
  double utilization{};
  double score_db{};
};

/// Rejects non-finite or out-of-range radio parameters.
[[nodiscard]] core::Result<void> validate_radio_parameters(const RadioParameters& parameters);
/// Calculates a simplified log-distance and load-adjusted signal score.
[[nodiscard]] core::Result<SignalSample> calculate_signal(Position client_position,
                                                          const TowerSignalInput& tower,
                                                          const RadioParameters& parameters);

}  // namespace cellsim::model
