#pragma once

#include <iosfwd>
#include <span>
#include <string_view>

namespace cellsim::app {

/// Executes scenario-aware validate and run commands using injectable streams.
[[nodiscard]] int run_application_cli(std::span<const std::string_view> arguments,
                                      std::ostream& output, std::ostream& error);

}  // namespace cellsim::app
