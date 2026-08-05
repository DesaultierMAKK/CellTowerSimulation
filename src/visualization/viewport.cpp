#include "cellsim/visualization/viewport.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "cellsim/core/error.hpp"

namespace cellsim::visualization {

Viewport::Viewport(const WorldBounds bounds, const float scale, const float offset_x,
                   const float offset_y) noexcept
    : bounds_(bounds), scale_(scale), offset_x_(offset_x), offset_y_(offset_y) {}

core::Result<Viewport> Viewport::create(const WorldBounds bounds, const unsigned int width,
                                        const unsigned int height, const float margin_pixels) {
  const double world_width = bounds.maximum_x - bounds.minimum_x;
  const double world_height = bounds.maximum_y - bounds.minimum_y;
  const float usable_width = static_cast<float>(width) - (2.0F * margin_pixels);
  const float usable_height = static_cast<float>(height) - (2.0F * margin_pixels);
  if (!std::isfinite(world_width) || !std::isfinite(world_height) || world_width <= 0.0 ||
      world_height <= 0.0 || width == 0U || height == 0U || !std::isfinite(margin_pixels) ||
      margin_pixels < 0.0F || usable_width <= 0.0F || usable_height <= 0.0F) {
    return core::Result<Viewport>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid viewport bounds or size"));
  }
  const float scale = std::min(usable_width / static_cast<float>(world_width),
                               usable_height / static_cast<float>(world_height));
  const float drawn_width = static_cast<float>(world_width) * scale;
  const float drawn_height = static_cast<float>(world_height) * scale;
  return core::Result<Viewport>::success(
      Viewport(bounds, scale, (static_cast<float>(width) - drawn_width) / 2.0F,
               (static_cast<float>(height) - drawn_height) / 2.0F));
}

PixelPoint Viewport::project(const WorldPoint point) const noexcept {
  return PixelPoint{
      .x = offset_x_ + (static_cast<float>(point.x_units - bounds_.minimum_x) * scale_),
      .y = offset_y_ + (static_cast<float>(bounds_.maximum_y - point.y_units) * scale_),
  };
}

float Viewport::pixels_per_unit() const noexcept { return scale_; }

WorldBounds Viewport::bounds() const noexcept { return bounds_; }

WorldBounds snapshot_bounds(const SimulationSnapshot& snapshot,
                            const double padding_units) noexcept {
  double minimum_x = std::numeric_limits<double>::infinity();
  double minimum_y = std::numeric_limits<double>::infinity();
  double maximum_x = -std::numeric_limits<double>::infinity();
  double maximum_y = -std::numeric_limits<double>::infinity();
  const auto include = [&](const WorldPoint point) {
    minimum_x = std::min(minimum_x, point.x_units);
    minimum_y = std::min(minimum_y, point.y_units);
    maximum_x = std::max(maximum_x, point.x_units);
    maximum_y = std::max(maximum_y, point.y_units);
  };
  for (const TowerVisualState& tower : snapshot.towers) {
    const double radius = std::max(0.0, tower.coverage_radius_units);
    include({tower.position.x_units - radius, tower.position.y_units - radius});
    include({tower.position.x_units + radius, tower.position.y_units + radius});
  }
  for (const ClientVisualState& client : snapshot.clients) {
    include(client.position);
  }
  if (!std::isfinite(minimum_x)) {
    return {.minimum_x = -padding_units,
            .minimum_y = -padding_units,
            .maximum_x = padding_units,
            .maximum_y = padding_units};
  }
  const double safe_padding = std::max(0.0, padding_units);
  if (minimum_x == maximum_x) {
    minimum_x -= 0.5;
    maximum_x += 0.5;
  }
  if (minimum_y == maximum_y) {
    minimum_y -= 0.5;
    maximum_y += 0.5;
  }
  return {.minimum_x = minimum_x - safe_padding,
          .minimum_y = minimum_y - safe_padding,
          .maximum_x = maximum_x + safe_padding,
          .maximum_y = maximum_y + safe_padding};
}

}  // namespace cellsim::visualization
