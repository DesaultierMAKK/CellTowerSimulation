#pragma once

#include <string_view>

namespace cellsim {

inline constexpr std::string_view kProjectName{"Cellular Handover Simulator"};
inline constexpr std::string_view kExecutableName{"cell-sim"};
inline constexpr std::string_view kVersion{"1.0.0"};

/// Returns the stable semantic project version.
[[nodiscard]] std::string_view version() noexcept;

}  // namespace cellsim
