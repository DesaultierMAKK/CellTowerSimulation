#pragma once

#include <algorithm>
#include <cctype>
#include <compare>
#include <string>
#include <string_view>

#include "cellsim/core/result.hpp"

namespace cellsim::core {

/// Validated, strongly typed identifier with a restricted ASCII representation.
template <typename Tag>
class StrongId {
 public:
  /// Parses an identifier containing 1-64 safe ASCII identifier characters.
  [[nodiscard]] static Result<StrongId> parse(const std::string_view text) {
    constexpr std::size_t kMaximumLength = 64;
    if (text.empty() || text.size() > kMaximumLength) {
      return Result<StrongId>::failure(
          make_error(ErrorCode::invalid_argument, "ID length must be between 1 and 64"));
    }

    const bool valid = std::ranges::all_of(text, [](const char character) {
      const auto byte = static_cast<unsigned char>(character);
      return std::isalnum(byte) != 0 || character == '-' || character == '_' || character == '.';
    });
    if (!valid) {
      return Result<StrongId>::failure(make_error(
          ErrorCode::invalid_argument,
          "ID may contain only ASCII letters, digits, periods, hyphens, and underscores"));
    }

    return Result<StrongId>::success(StrongId(std::string(text)));
  }

  /// Returns the validated identifier text.
  [[nodiscard]] const std::string& value() const noexcept { return value_; }

  auto operator<=>(const StrongId&) const = default;

 private:
  explicit StrongId(std::string value) : value_(std::move(value)) {}

  std::string value_;
};

struct ClientIdTag;
struct TowerIdTag;
struct SessionIdTag;
struct MessageIdTag;

using ClientId = StrongId<ClientIdTag>;
using TowerId = StrongId<TowerIdTag>;
using SessionId = StrongId<SessionIdTag>;
using MessageId = StrongId<MessageIdTag>;

}  // namespace cellsim::core
