#pragma once

#include <iosfwd>
#include <span>
#include <string_view>

namespace cellsim {

/// Executes the dependency-free CLI commands using injectable streams.
[[nodiscard]] int run_cli(std::span<const std::string_view> arguments, std::ostream& output,
                          std::ostream& error);

/// Writes command-line usage text.
void print_help(std::ostream& output);

}  // namespace cellsim
