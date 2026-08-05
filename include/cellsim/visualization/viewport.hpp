#pragma once

#include "cellsim/core/result.hpp"
#include "cellsim/visualization/snapshot.hpp"

namespace cellsim::visualization {

/// Axis-aligned world-coordinate extent.
struct WorldBounds {
  double minimum_x{};
  double minimum_y{};
  double maximum_x{};
  double maximum_y{};
};

/// Projected window-space point in pixels.
struct PixelPoint {
  float x{};
  float y{};
};

/// Aspect-preserving world-to-window coordinate transform.
class Viewport {
 public:
  /// Creates a viewport after validating dimensions, bounds, and margin.
  [[nodiscard]] static core::Result<Viewport> create(WorldBounds bounds, unsigned int width,
                                                     unsigned int height, float margin_pixels);

  /// Projects one world point into window pixels with inverted Y axis.
  [[nodiscard]] PixelPoint project(WorldPoint point) const noexcept;
  /// Returns the chosen uniform scale.
  [[nodiscard]] float pixels_per_unit() const noexcept;
  /// Returns the source world bounds.
  [[nodiscard]] WorldBounds bounds() const noexcept;

 private:
  Viewport(WorldBounds bounds, float scale, float offset_x, float offset_y) noexcept;

  WorldBounds bounds_;
  float scale_{};
  float offset_x_{};
  float offset_y_{};
};

/// Calculates padded bounds covering every tower and client in a snapshot.
[[nodiscard]] WorldBounds snapshot_bounds(const SimulationSnapshot& snapshot,
                                          double padding_units = 10.0) noexcept;

}  // namespace cellsim::visualization
