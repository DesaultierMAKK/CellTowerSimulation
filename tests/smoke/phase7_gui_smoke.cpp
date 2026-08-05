#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>

#include "cellsim/model/config.hpp"
#include "cellsim/runner/simulation_runner.hpp"
#include "cellsim/visualization/native_renderer.hpp"

namespace {

void require(const bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Phase 7 GUI smoke failure: " << message << '\n';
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

}  // namespace

int main(int argc, char* argv[]) {
  require(argc == 2, "source root argument required");
  const std::filesystem::path source_root(argv[1]);
  auto loaded = cellsim::model::load_scenario(source_root / "configs" / "demo.json");
  require(static_cast<bool>(loaded), "demo scenario must load");
  loaded.value().scenario.simulation.realtime_factor = 0.2;

  TemporaryDirectory output(
      std::filesystem::temp_directory_path() /
      ("cellsim-phase7-gui-" + std::to_string(static_cast<long long>(::getpid()))));
  cellsim::runner::SimulationRunner simulation(
      std::move(loaded).value().scenario,
      {.output_directory = output.path(), .force = true, .headless = false});
  const auto started = simulation.start();
  require(static_cast<bool>(started), "simulation worker must start");

  const auto rendered =
      cellsim::visualization::run_native_renderer(simulation.snapshots(), "phase7-gui-smoke", {},
                                                  {.width = 640,
                                                   .height = 480,
                                                   .frame_limit = 60,
                                                   .resize_after_snapshots = 3,
                                                   .close_after_snapshots = 10,
                                                   .resized_width = 900,
                                                   .resized_height = 600});
  simulation.request_stop();
  const auto summary = simulation.join();

  require(static_cast<bool>(rendered), "renderer must exit without error");
  require(rendered.value().snapshots_observed >= 10, "renderer must consume several snapshots");
  require(rendered.value().frames_rendered >= 3, "renderer must draw several frames");
  require(rendered.value().resize_requested, "renderer must request a resize");
  require(rendered.value().resize_events >= 1, "renderer must observe a resize event");
  require(rendered.value().closed_by_request, "renderer must close through the test request");
  require(static_cast<bool>(summary), "simulation must stop orderly after window close");

  std::cout << "Phase 7 SFML window creation, snapshots, resize, and close smoke passed.\n";
  return 0;
}
