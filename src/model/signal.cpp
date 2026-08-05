#include "cellsim/model/signal.hpp"

#include <cmath>

namespace cellsim::model {
namespace {

bool finite(const double value) { return std::isfinite(value); }

}  // namespace

core::Result<void> validate_radio_parameters(const RadioParameters& parameters) {
  if (!finite(parameters.reference_distance_m) || parameters.reference_distance_m <= 0.0 ||
      !finite(parameters.reference_path_loss_db) || !finite(parameters.path_loss_exponent) ||
      parameters.path_loss_exponent <= 0.0 || !finite(parameters.load_penalty_db) ||
      parameters.load_penalty_db < 0.0 || !finite(parameters.hysteresis_db) ||
      parameters.hysteresis_db < 0.0 || parameters.time_to_trigger_ms < 0 ||
      !finite(parameters.minimum_usable_rsrp_dbm) || parameters.ping_pong_guard_ms < 0) {
    return core::Result<void>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid radio parameters"));
  }
  return core::Result<void>::success();
}

core::Result<SignalSample> calculate_signal(const Position client_position,
                                            const TowerSignalInput& tower,
                                            const RadioParameters& parameters) {
  const auto radio_validation = validate_radio_parameters(parameters);
  if (!radio_validation) {
    return core::Result<SignalSample>::failure(radio_validation.error());
  }
  if (!finite(client_position.x_m) || !finite(client_position.y_m) || !finite(tower.position.x_m) ||
      !finite(tower.position.y_m) || !finite(tower.tx_power_dbm) || tower.capacity == 0 ||
      tower.active_clients > tower.capacity ||
      tower.reserved_slots > tower.capacity - tower.active_clients) {
    return core::Result<SignalSample>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid tower signal input"));
  }

  const double x_difference = client_position.x_m - tower.position.x_m;
  const double y_difference = client_position.y_m - tower.position.y_m;
  const double distance = std::hypot(x_difference, y_difference);
  const double effective_distance = std::max(distance, parameters.reference_distance_m);
  const double path_loss = parameters.reference_path_loss_db +
                           10.0 * parameters.path_loss_exponent *
                               std::log10(effective_distance / parameters.reference_distance_m);
  const double rsrp = tower.tx_power_dbm - path_loss;
  const std::size_t occupied = tower.active_clients + tower.reserved_slots;
  const double utilization = static_cast<double>(occupied) / static_cast<double>(tower.capacity);
  return core::Result<SignalSample>::success(SignalSample{
      .distance_m = distance,
      .path_loss_db = path_loss,
      .rsrp_dbm = rsrp,
      .utilization = utilization,
      .score_db = rsrp - parameters.load_penalty_db * utilization,
  });
}

}  // namespace cellsim::model
