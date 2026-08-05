#include "cellsim/visualization/native_renderer.hpp"

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "cellsim/core/error.hpp"
#include "cellsim/visualization/presentation.hpp"
#include "cellsim/visualization/viewport.hpp"

namespace cellsim::visualization {
namespace {

sf::Color color(const RgbColor value) { return {value.red, value.green, value.blue}; }

void draw_line(sf::RenderWindow& window, const PixelPoint start, const PixelPoint end,
               const sf::Color line_color) {
  const std::array line{sf::Vertex{{start.x, start.y}, line_color},
                        sf::Vertex{{end.x, end.y}, line_color}};
  window.draw(line.data(), line.size(), sf::PrimitiveType::Lines);
}

std::array<std::string_view, 5> glyph(const char character) {
  switch (character) {
    case '0':
      return {"111", "101", "101", "101", "111"};
    case '1':
      return {"010", "110", "010", "010", "111"};
    case '2':
      return {"111", "001", "111", "100", "111"};
    case '3':
      return {"111", "001", "111", "001", "111"};
    case '4':
      return {"101", "101", "111", "001", "001"};
    case '5':
      return {"111", "100", "111", "001", "111"};
    case '6':
      return {"111", "100", "111", "101", "111"};
    case '7':
      return {"111", "001", "010", "010", "010"};
    case '8':
      return {"111", "101", "111", "101", "111"};
    case '9':
      return {"111", "101", "111", "001", "111"};
    case '-':
      return {"000", "000", "111", "000", "000"};
    case 'm':
      return {"000", "110", "111", "101", "101"};
    default:
      return {"000", "000", "000", "000", "000"};
  }
}

void draw_label(sf::RenderWindow& window, const std::string_view text, const float x,
                const float y) {
  constexpr float kPixel = 1.5F;
  float cursor = x;
  for (const char character : text) {
    const auto bitmap = glyph(character);
    for (std::size_t row = 0; row < bitmap.size(); ++row) {
      for (std::size_t column = 0; column < bitmap[row].size(); ++column) {
        if (bitmap[row][column] == '0') {
          continue;
        }
        sf::RectangleShape pixel({kPixel, kPixel});
        pixel.setPosition({cursor + (static_cast<float>(column) * kPixel),
                           y + (static_cast<float>(row) * kPixel)});
        pixel.setFillColor(sf::Color(145, 155, 170));
        window.draw(pixel);
      }
    }
    cursor += 4.0F * kPixel;
  }
}

void draw_grid(sf::RenderWindow& window, const Viewport& viewport) {
  constexpr int kGridUnits = 10;
  constexpr int kLabelUnits = 50;
  const WorldBounds bounds = viewport.bounds();
  const int minimum_x = static_cast<int>(std::floor(bounds.minimum_x / kGridUnits)) * kGridUnits;
  const int maximum_x = static_cast<int>(std::ceil(bounds.maximum_x / kGridUnits)) * kGridUnits;
  const int minimum_y = static_cast<int>(std::floor(bounds.minimum_y / kGridUnits)) * kGridUnits;
  const int maximum_y = static_cast<int>(std::ceil(bounds.maximum_y / kGridUnits)) * kGridUnits;
  for (int x = minimum_x; x <= maximum_x; x += kGridUnits) {
    const PixelPoint start = viewport.project({static_cast<double>(x), bounds.minimum_y});
    const PixelPoint end = viewport.project({static_cast<double>(x), bounds.maximum_y});
    draw_line(window, start, end, x == 0 ? sf::Color(100, 112, 130) : sf::Color(48, 57, 70));
    if (x % kLabelUnits == 0) {
      draw_label(window, std::to_string(x) + "m", start.x + 2.0F, start.y - 12.0F);
    }
  }
  for (int y = minimum_y; y <= maximum_y; y += kGridUnits) {
    const PixelPoint start = viewport.project({bounds.minimum_x, static_cast<double>(y)});
    const PixelPoint end = viewport.project({bounds.maximum_x, static_cast<double>(y)});
    draw_line(window, start, end, y == 0 ? sf::Color(100, 112, 130) : sf::Color(48, 57, 70));
    if (y % kLabelUnits == 0) {
      draw_label(window, std::to_string(y) + "m", start.x + 3.0F, start.y - 9.0F);
    }
  }
}

void render_snapshot(sf::RenderWindow& window, const SimulationSnapshot& snapshot,
                     const WorldBounds bounds) {
  auto viewport = Viewport::create(bounds, window.getSize().x, window.getSize().y, 35.0F);
  if (!viewport) {
    return;
  }
  window.clear(sf::Color(25, 31, 40));
  draw_grid(window, viewport.value());
  std::unordered_map<std::string, PixelPoint> tower_positions;
  for (const TowerVisualState& tower : snapshot.towers) {
    const PixelPoint position = viewport.value().project(tower.position);
    tower_positions.emplace(tower.id, position);
    if (tower.coverage_radius_units > 0.0) {
      const PixelPoint radius_point = viewport.value().project(
          {tower.position.x_units + tower.coverage_radius_units, tower.position.y_units});
      const float radius = std::abs(radius_point.x - position.x);
      sf::CircleShape coverage(radius);
      coverage.setOrigin({radius, radius});
      coverage.setPosition({position.x, position.y});
      coverage.setFillColor(tower.available ? sf::Color(52, 152, 219, 24)
                                            : sf::Color(95, 105, 120, 18));
      coverage.setOutlineThickness(1.0F);
      coverage.setOutlineColor(tower.available ? sf::Color(52, 152, 219, 110)
                                               : sf::Color(95, 105, 120, 80));
      window.draw(coverage);
    }
    sf::CircleShape marker(11.0F, 3);
    marker.setOrigin({11.0F, 11.0F});
    marker.setPosition({position.x, position.y});
    marker.setRotation(sf::degrees(90.0F));
    marker.setFillColor(tower.available ? sf::Color(52, 152, 219) : sf::Color(95, 105, 120));
    marker.setOutlineThickness(2.0F);
    marker.setOutlineColor(sf::Color(225, 230, 238));
    window.draw(marker);
  }
  for (const ClientVisualState& client : snapshot.clients) {
    const PixelPoint position = viewport.value().project(client.position);
    if (client.serving_tower_id.has_value()) {
      const auto serving = tower_positions.find(*client.serving_tower_id);
      if (serving != tower_positions.end()) {
        draw_line(window, position, serving->second, sf::Color(96, 112, 132, 180));
      }
    }
    const ClientPresentation style = presentation_for(client);
    sf::CircleShape marker(6.0F);
    marker.setOrigin({6.0F, 6.0F});
    marker.setPosition({position.x, position.y});
    marker.setFillColor(color(style.fill));
    marker.setOutlineColor(color(style.outline));
    marker.setOutlineThickness(style.outline_thickness);
    window.draw(marker);
  }
  window.display();
}

}  // namespace

core::Result<RendererReport> run_native_renderer(SnapshotChannel& snapshots,
                                                 const std::string_view scenario_name,
                                                 std::function<bool()> should_close,
                                                 const RendererOptions options) {
  if (options.width == 0U || options.height == 0U || options.frame_limit == 0U ||
      options.resized_width == 0U || options.resized_height == 0U) {
    return core::Result<RendererReport>::failure(
        core::make_error(core::ErrorCode::invalid_argument, "Invalid renderer options"));
  }
  sf::RenderWindow window(sf::VideoMode({options.width, options.height}),
                          "Cellular Handover Simulator - " + std::string(scenario_name));
  window.setFramerateLimit(options.frame_limit);
  std::optional<SimulationSnapshot> latest;
  std::optional<WorldBounds> bounds;
  std::uint64_t sequence = 0;
  RendererReport report;
  while (window.isOpen()) {
    if (should_close && should_close()) {
      report.closed_by_request = true;
      window.close();
      continue;
    }
    while (const std::optional event = window.pollEvent()) {
      if (event->is<sf::Event::Closed>()) {
        window.close();
      }
      if (event->is<sf::Event::Resized>()) {
        ++report.resize_events;
      }
    }
    if (const auto next = snapshots.wait_next(sequence, std::chrono::milliseconds(2))) {
      sequence = next->sequence;
      ++report.snapshots_observed;
      latest = next->snapshot;
      if (!bounds.has_value()) {
        bounds = snapshot_bounds(*latest, 25.0);
      }
      window.setTitle("Cellular Handover Simulator - " + std::string(scenario_name) + " - " +
                      std::to_string(latest->simulation_time_ms) + " ms");
    }
    if (latest.has_value() && bounds.has_value()) {
      render_snapshot(window, *latest, *bounds);
      ++report.frames_rendered;
    } else {
      window.clear(sf::Color(25, 31, 40));
      window.display();
    }
    if (options.resize_after_snapshots.has_value() && !report.resize_requested &&
        report.snapshots_observed >= *options.resize_after_snapshots) {
      window.setSize({options.resized_width, options.resized_height});
      report.resize_requested = true;
    }
    if (options.close_after_snapshots.has_value() &&
        report.snapshots_observed >= *options.close_after_snapshots) {
      report.closed_by_request = true;
      window.close();
    }
    if (snapshots.closed()) {
      window.close();
    }
  }
  return core::Result<RendererReport>::success(report);
}

}  // namespace cellsim::visualization
