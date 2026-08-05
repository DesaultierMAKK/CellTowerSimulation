#include "cellsim/visualization/presentation.hpp"

namespace cellsim::visualization {
namespace {

constexpr RgbColor kConnected{46, 204, 113};
constexpr RgbColor kDisconnected{231, 76, 60};
constexpr RgbColor kHandover{241, 196, 15};
constexpr RgbColor kNoOutline{0, 0, 0};

}  // namespace

ClientPresentation presentation_for(const ClientVisualState& client) noexcept {
  return ClientPresentation{
      .fill =
          client.connection_state == ClientConnectionState::connected ? kConnected : kDisconnected,
      .outline = client.handover_in_progress ? kHandover : kNoOutline,
      .outline_thickness = client.handover_in_progress ? 3.0F : 0.0F,
  };
}

}  // namespace cellsim::visualization
