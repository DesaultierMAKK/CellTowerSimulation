#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "cellsim/core/cli.hpp"
#include "cellsim/core/version.hpp"
#include "cellsim/visualization/snapshot.hpp"

namespace {

int fail(const std::string_view message) {
  std::cerr << "Phase 0 smoke failure: " << message << '\n';
  return 1;
}

}  // namespace

int main() {
  if (cellsim::version() != "1.0.0") {
    return fail("unexpected project version");
  }

  std::ostringstream output;
  std::ostringstream error;
  const std::vector<std::string_view> arguments{"--version"};
  const int status = cellsim::run_cli(arguments, output, error);

  if (status != 0 || output.str() != "cell-sim 1.0.0\n" || !error.str().empty()) {
    return fail("version command failed");
  }

  cellsim::visualization::SimulationSnapshot snapshot;
  snapshot.clients.push_back({
      .id = "client-01",
      .position = {.x_units = 10.0, .y_units = 20.0},
      .connection_state = cellsim::visualization::ClientConnectionState::connected,
      .serving_tower_id = "tower-a",
      .handover_in_progress = false,
  });
  if (snapshot.clients.front().connection_state !=
          cellsim::visualization::ClientConnectionState::connected ||
      snapshot.clients.front().serving_tower_id != "tower-a") {
    return fail("visualization snapshot contract failed");
  }

  return 0;
}
