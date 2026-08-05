#pragma once

#include <cstdint>

#include "cellsim/visualization/snapshot.hpp"

namespace cellsim::visualization {

/// Compact renderer-independent RGB color.
struct RgbColor {
  std::uint8_t red{};
  std::uint8_t green{};
  std::uint8_t blue{};

  [[nodiscard]] friend constexpr bool operator==(const RgbColor&, const RgbColor&) = default;
};

/// Pure fill/outline style selected from client state.
struct ClientPresentation {
  RgbColor fill;
  RgbColor outline;
  float outline_thickness{};
};

/// Maps client connectivity and handover state to visual styling.
[[nodiscard]] ClientPresentation presentation_for(const ClientVisualState& client) noexcept;

}  // namespace cellsim::visualization
