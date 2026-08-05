#include <iostream>
#include <string_view>
#include <vector>

#include "cellsim/core/cli.hpp"

#ifdef CELLSIM_HAS_JSON
#include "cellsim/app/application_cli.hpp"
#endif

int main(int argc, char* argv[]) {
  std::vector<std::string_view> arguments;
  arguments.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));

  for (int index = 1; index < argc; ++index) {
    arguments.emplace_back(argv[index]);
  }

#ifdef CELLSIM_HAS_JSON
  return cellsim::app::run_application_cli(arguments, std::cout, std::cerr);
#else
  return cellsim::run_cli(arguments, std::cout, std::cerr);
#endif
}
