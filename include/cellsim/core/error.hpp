#pragma once

#include <cerrno>
#include <string>
#include <string_view>

namespace cellsim::core {

/// Stable failure categories shared by low-level project APIs.
enum class ErrorCode {
  invalid_argument,
  system_error,
  connection_closed,
  truncated_stream,
  timed_out,
  frame_empty,
  frame_too_large,
};

/// A non-throwing error value with an optional operating-system code.
struct Error {
  ErrorCode code{ErrorCode::system_error};
  int system_code{};
  std::string message;
};

/// Returns the stable wire/log name for an error category.
[[nodiscard]] std::string_view to_string(ErrorCode code) noexcept;
/// Creates a project error without an operating-system code.
[[nodiscard]] Error make_error(ErrorCode code, std::string message);
/// Captures an operating-system failure for the named operation.
[[nodiscard]] Error make_system_error(std::string_view operation, int system_code = errno);

}  // namespace cellsim::core
