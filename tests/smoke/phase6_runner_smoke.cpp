#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>

#include "cellsim/core/version.hpp"
#include "cellsim/model/config.hpp"
#include "cellsim/runner/simulation_runner.hpp"
#include "cellsim/visualization/presentation.hpp"
#include "cellsim/visualization/snapshot_channel.hpp"
#include "cellsim/visualization/viewport.hpp"

namespace {

void require(const bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Phase 6 smoke failure: " << message << '\n';
    std::exit(1);
  }
}

class TemporaryDirectory {
 public:
  explicit TemporaryDirectory(std::filesystem::path path) : path_(std::move(path)) {}
  ~TemporaryDirectory() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }

  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

  [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

 private:
  std::filesystem::path path_;
};

std::string read_text(const std::filesystem::path& path) {
  std::ifstream input(path);
  require(static_cast<bool>(input), "artifact must be readable: " + path.string());
  std::ostringstream content;
  content << input.rdbuf();
  return content.str();
}

cellsim::runner::RunSummary run_scenario(const std::filesystem::path& source_root,
                                         const std::string& name,
                                         const std::filesystem::path& output) {
  auto loaded = cellsim::model::load_scenario(source_root / "configs" / name);
  require(static_cast<bool>(loaded), "scenario must load: " + name);
  loaded.value().scenario.simulation.realtime_factor = 0.0;
  cellsim::runner::SimulationRunner runner(
      std::move(loaded).value().scenario,
      {.output_directory = output, .force = true, .headless = true});
  auto summary = runner.run();
  require(static_cast<bool>(summary), "scenario must run: " + name);
  require(std::filesystem::is_regular_file(output / "events.jsonl"), "events.jsonl missing");
  require(std::filesystem::is_regular_file(output / "handovers.csv"), "handovers.csv missing");
  require(std::filesystem::is_regular_file(output / "summary.json"), "summary.json missing");
  require(std::filesystem::is_regular_file(output / "run.log"), "run.log missing");
  for (const std::string_view artifact :
       {"events.jsonl", "handovers.csv", "summary.json", "run.log"}) {
    const std::string content = read_text(output / artifact);
    require(content.find("session_token") == std::string::npos,
            "session token field leaked into " + std::string(artifact));
    require(content.find("transfer_token") == std::string::npos,
            "transfer token field leaked into " + std::string(artifact));
    require(content.find('\x1B') == std::string::npos,
            "color escape leaked into " + std::string(artifact));
  }
  return std::move(summary).value();
}

}  // namespace

int main(int argc, char* argv[]) {
  require(argc == 2, "source root argument required");
  require(cellsim::version() == "1.0.0", "Phase 8 release version must be 1.0.0");
  const std::filesystem::path root(argv[1]);
  TemporaryDirectory output(
      std::filesystem::temp_directory_path() /
      ("cellsim-phase6-smoke-" + std::to_string(static_cast<long long>(::getpid()))));

  cellsim::visualization::ClientVisualState disconnected;
  const auto red = cellsim::visualization::presentation_for(disconnected);
  require(red.fill == cellsim::visualization::RgbColor{231, 76, 60},
          "disconnected client must be red");
  disconnected.connection_state = cellsim::visualization::ClientConnectionState::connected;
  disconnected.handover_in_progress = true;
  const auto green_yellow = cellsim::visualization::presentation_for(disconnected);
  require(green_yellow.fill == cellsim::visualization::RgbColor{46, 204, 113},
          "connected client must be green");
  require(green_yellow.outline == cellsim::visualization::RgbColor{241, 196, 15},
          "handover outline must be yellow");

  auto viewport = cellsim::visualization::Viewport::create(
      {.minimum_x = 0.0, .minimum_y = 0.0, .maximum_x = 100.0, .maximum_y = 50.0}, 1000, 700,
      50.0F);
  require(static_cast<bool>(viewport), "viewport must be created");
  const auto origin = viewport.value().project({0.0, 0.0});
  const auto opposite = viewport.value().project({100.0, 50.0});
  require(opposite.x - origin.x == 900.0F && origin.y - opposite.y == 450.0F,
          "viewport must preserve aspect ratio and invert y");

  cellsim::visualization::SnapshotChannel channel;
  channel.publish({.simulation_time_ms = 0, .towers = {}, .clients = {}});
  channel.publish({.simulation_time_ms = 100, .towers = {}, .clients = {}});
  const auto latest = channel.wait_next(0, std::chrono::milliseconds(1));
  require(latest.has_value() && latest->sequence == 2 && latest->snapshot.simulation_time_ms == 100,
          "bounded channel must expose the latest immutable snapshot");
  channel.close();

  const auto demo = run_scenario(root, "demo.json", output.path() / "demo");
  require(demo.success && demo.handovers_succeeded >= 2, "demo must complete handovers");
  require(demo.frames_sent == demo.frames_acknowledged, "demo sequence continuity failed");

  const auto capacity = run_scenario(root, "capacity.json", output.path() / "capacity");
  require(capacity.handovers_failed >= 1, "capacity scenario must reject a handover");
  for (const auto& tower : capacity.towers) {
    require(tower.maximum_active_clients <= tower.capacity, "tower capacity exceeded");
  }

  const auto outage = run_scenario(root, "outage.json", output.path() / "outage");
  require(outage.reconnects >= 1, "outage scenario must recover the session");
  require(outage.sequence_gaps == 0 && outage.duplicate_sequences == 0,
          "outage recovery must preserve sequence integrity");

  const auto load = run_scenario(root, "load.json", output.path() / "load");
  require(load.client_count == 100 && load.tower_count == 3,
          "load scenario must run 100 clients and 3 towers");
  require(load.success, "load scenario must succeed");

  std::cout << "Phase 6 runner, recovery, output, load, and visualization smoke passed.\n";
  return 0;
}
