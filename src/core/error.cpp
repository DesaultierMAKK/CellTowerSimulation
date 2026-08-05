#include "cellsim/core/error.hpp"

#include <system_error>
#include <utility>

namespace cellsim::core {

std::string_view to_string(const ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::invalid_argument:
      return "invalid_argument";
    case ErrorCode::system_error:
      return "system_error";
    case ErrorCode::connection_closed:
      return "connection_closed";
    case ErrorCode::truncated_stream:
      return "truncated_stream";
    case ErrorCode::timed_out:
      return "timed_out";
    case ErrorCode::frame_empty:
      return "frame_empty";
    case ErrorCode::frame_too_large:
      return "frame_too_large";
  }
  return "unknown";
}

Error make_error(const ErrorCode code, std::string message) {
  return Error{.code = code, .system_code = 0, .message = std::move(message)};
}

Error make_system_error(const std::string_view operation, const int system_code) {
  std::string message(operation);
  message += ": ";
  message += std::error_code(system_code, std::generic_category()).message();
  return Error{
      .code = ErrorCode::system_error,
      .system_code = system_code,
      .message = std::move(message),
  };
}

}  // namespace cellsim::core
