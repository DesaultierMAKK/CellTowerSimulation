#include "cellsim/core/cli.hpp"

#include <ostream>

#include "cellsim/core/version.hpp"

namespace cellsim {

void print_help(std::ostream& output) {
  output << kExecutableName << " - " << kProjectName << '\n'
         << '\n'
         << "Usage:\n"
         << "  " << kExecutableName << " --help\n"
         << "  " << kExecutableName << " --version\n"
         << "  " << kExecutableName << " validate --scenario PATH [--strict-config]\n"
         << "  " << kExecutableName
         << " run --scenario PATH [--headless] [--output DIR] [--force] [--no-color]\n"
         << '\n'
         << "Phase 6 runs the complete deterministic simulation. By default it opens a\n"
         << "native window; --headless runs the same network logic without display setup.\n";
}

int run_cli(const std::span<const std::string_view> arguments, std::ostream& output,
            std::ostream& error) {
  if (arguments.empty() || arguments.front() == "--help" || arguments.front() == "-h") {
    print_help(output);
    return 0;
  }

  if (arguments.front() == "--version") {
    output << kExecutableName << ' ' << version() << '\n';
    return 0;
  }

  error << "Unknown argument: " << arguments.front() << '\n'
        << "Run '" << kExecutableName << " --help' for usage.\n";
  return 2;
}

}  // namespace cellsim
