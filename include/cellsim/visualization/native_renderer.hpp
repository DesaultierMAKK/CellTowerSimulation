#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "cellsim/core/result.hpp"
#include "cellsim/visualization/snapshot_channel.hpp"

namespace cellsim::visualization {

/// Window dimensions and optional deterministic GUI-smoke actions.
struct RendererOptions {
  unsigned int width{1280};
  unsigned int height{720};
  unsigned int frame_limit{60};
  std::optional<std::uint64_t> resize_after_snapshots;
  std::optional<std::uint64_t> close_after_snapshots;
  unsigned int resized_width{900};
  unsigned int resized_height{600};
};

/// Observable renderer lifecycle counters used by GUI smoke testing.
struct RendererReport {
  std::uint64_t snapshots_observed{};
  std::uint64_t frames_rendered{};
  std::uint64_t resize_events{};
  bool resize_requested{};
  bool closed_by_request{};
};

/// Runs the SFML window loop on the calling thread until close or completion.
[[nodiscard]] core::Result<RendererReport> run_native_renderer(
    SnapshotChannel& snapshots, std::string_view scenario_name,
    std::function<bool()> should_close = {}, RendererOptions options = {});

}  // namespace cellsim::visualization
