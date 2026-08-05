#include "cellsim/app/application_cli.hpp"

#include <filesystem>
#include <optional>
#include <ostream>
#include <string>

#include "cellsim/core/cli.hpp"
#include "cellsim/model/config.hpp"
#ifdef CELLSIM_HAS_RUNNER
#include <chrono>
#include <csignal>
#include <thread>

#include "cellsim/runner/simulation_runner.hpp"
#if defined(CELLSIM_HAS_GUI)
#include "cellsim/visualization/native_renderer.hpp"
#endif
#endif

namespace cellsim::app {
namespace {

#ifdef CELLSIM_HAS_RUNNER
volatile std::sig_atomic_t interrupted = 0;

extern "C" void handle_interrupt(int) { interrupted = 1; }
#endif

int run_validate(const std::span<const std::string_view> arguments, std::ostream& output,
                 std::ostream& error) {
  std::optional<std::filesystem::path> scenario_path;
  bool strict_config = false;

  for (std::size_t index = 1; index < arguments.size(); ++index) {
    if (arguments[index] == "--strict-config") {
      if (strict_config) {
        error << "Duplicate option: --strict-config\n";
        return 2;
      }
      strict_config = true;
      continue;
    }
    if (arguments[index] == "--scenario") {
      if (scenario_path.has_value() || index + 1 >= arguments.size()) {
        error << "--scenario requires exactly one path\n";
        return 2;
      }
      scenario_path = std::filesystem::path(arguments[++index]);
      continue;
    }
    error << "Unknown validate option: " << arguments[index] << '\n';
    return 2;
  }

  if (!scenario_path.has_value()) {
    error << "Usage: cell-sim validate --scenario PATH [--strict-config]\n";
    return 2;
  }

  auto parsed = model::load_scenario(*scenario_path, strict_config);
  if (!parsed) {
    error << "Scenario validation failed: " << parsed.error().message << '\n';
    return 2;
  }

  for (const std::string& warning : parsed.value().warnings) {
    output << "Warning: " << warning << '\n';
  }
  const model::Scenario& scenario = parsed.value().scenario;
  output << "Scenario valid: " << scenario.simulation.name << '\n'
         << "Duration: " << scenario.simulation.duration_ms
         << " ms | Tick: " << scenario.simulation.tick_ms
         << " ms | Seed: " << scenario.simulation.seed << '\n'
         << "Towers: " << scenario.towers.size() << " | Clients: " << scenario.clients.size()
         << " | Faults: " << scenario.faults.size() << '\n';
  return 0;
}

#ifdef CELLSIM_HAS_RUNNER
int run_simulation(const std::span<const std::string_view> arguments, std::ostream& output,
                   std::ostream& error) {
  std::optional<std::filesystem::path> scenario_path;
  std::filesystem::path output_path{"results/latest"};
  bool headless = false;
  bool force = false;
  bool no_color = false;
  bool output_seen = false;
  for (std::size_t index = 1; index < arguments.size(); ++index) {
    if (arguments[index] == "--headless") {
      if (headless) {
        error << "Duplicate option: --headless\n";
        return 2;
      }
      headless = true;
    } else if (arguments[index] == "--force") {
      if (force) {
        error << "Duplicate option: --force\n";
        return 2;
      }
      force = true;
    } else if (arguments[index] == "--no-color") {
      if (no_color) {
        error << "Duplicate option: --no-color\n";
        return 2;
      }
      no_color = true;
    } else if (arguments[index] == "--scenario") {
      if (scenario_path.has_value() || index + 1 >= arguments.size()) {
        error << "--scenario requires exactly one path\n";
        return 2;
      }
      scenario_path = std::filesystem::path(arguments[++index]);
    } else if (arguments[index] == "--output") {
      if (output_seen || index + 1 >= arguments.size()) {
        error << "--output requires exactly one path\n";
        return 2;
      }
      output_seen = true;
      output_path = std::filesystem::path(arguments[++index]);
    } else {
      error << "Unknown run option: " << arguments[index] << '\n';
      return 2;
    }
  }
  static_cast<void>(no_color);
  if (!scenario_path.has_value()) {
    error << "Usage: cell-sim run --scenario PATH [--headless] [--output DIR] [--force] "
             "[--no-color]\n";
    return 2;
  }
#ifndef CELLSIM_HAS_GUI
  if (!headless) {
    error << "This build has no SFML renderer; pass --headless or rebuild with "
             "CELLSIM_ENABLE_GUI=ON.\n";
    return 2;
  }
#endif

  auto parsed = model::load_scenario(*scenario_path);
  if (!parsed) {
    error << "Scenario validation failed: " << parsed.error().message << '\n';
    return 2;
  }
  const std::string scenario_name = parsed.value().scenario.simulation.name;
  runner::SimulationRunner simulation(
      std::move(parsed).value().scenario,
      {.output_directory = output_path, .force = force, .headless = headless});
  const auto previous_handler = std::signal(SIGINT, handle_interrupt);
  interrupted = 0;
  const auto started = simulation.start();
  if (!started) {
    std::signal(SIGINT, previous_handler);
    error << "Simulation start failed: " << started.error().message << '\n';
    return started.error().code == core::ErrorCode::invalid_argument ? 2 : 3;
  }

  if (headless) {
    while (simulation.running()) {
      if (interrupted != 0) {
        simulation.request_stop();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  } else {
#ifdef CELLSIM_HAS_GUI
    const auto rendered = visualization::run_native_renderer(simulation.snapshots(), scenario_name,
                                                             [] { return interrupted != 0; });
    if (!rendered) {
      error << "Renderer failed: " << rendered.error().message << '\n';
    }
    simulation.request_stop();
#endif
  }
  auto result = simulation.join();
  std::signal(SIGINT, previous_handler);
  if (!result) {
    error << "Simulation failed: " << result.error().message << '\n';
    return 3;
  }
  const runner::RunSummary& summary = result.value();
  output << "Simulation complete: " << summary.scenario_name << '\n'
         << "Clients: " << summary.client_count << " | Towers: " << summary.tower_count
         << " | Frames acknowledged: " << summary.frames_acknowledged << '/' << summary.frames_sent
         << '\n'
         << "Handovers: " << summary.handovers_succeeded << " succeeded, "
         << summary.handovers_failed << " failed | Reconnects: " << summary.reconnects << '\n'
         << "Output: " << output_path.string() << '\n';
  if (summary.interrupted || interrupted != 0) {
    return 130;
  }
  return summary.success ? 0 : 4;
}
#endif

}  // namespace

int run_application_cli(const std::span<const std::string_view> arguments, std::ostream& output,
                        std::ostream& error) {
  if (!arguments.empty() && arguments.front() == "validate") {
    return run_validate(arguments, output, error);
  }
#ifdef CELLSIM_HAS_RUNNER
  if (!arguments.empty() && arguments.front() == "run") {
    return run_simulation(arguments, output, error);
  }
#endif
  return run_cli(arguments, output, error);
}

}  // namespace cellsim::app
