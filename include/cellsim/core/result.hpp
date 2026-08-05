#pragma once

#include <optional>
#include <utility>
#include <variant>

#include "cellsim/core/error.hpp"

namespace cellsim::core {

/// Value-or-error return type used at expected failure boundaries.
template <typename T, typename E = Error>
class [[nodiscard]] Result {
 public:
  [[nodiscard]] static Result success(T value) { return Result(std::move(value)); }

  [[nodiscard]] static Result failure(E error) { return Result(std::move(error)); }

  [[nodiscard]] bool has_value() const noexcept { return std::holds_alternative<T>(state_); }

  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

  [[nodiscard]] T& value() & { return std::get<T>(state_); }

  [[nodiscard]] const T& value() const& { return std::get<T>(state_); }

  [[nodiscard]] T&& value() && { return std::get<T>(std::move(state_)); }

  [[nodiscard]] E& error() & { return std::get<E>(state_); }

  [[nodiscard]] const E& error() const& { return std::get<E>(state_); }

 private:
  explicit Result(T value) : state_(std::move(value)) {}
  explicit Result(E error) : state_(std::move(error)) {}

  std::variant<T, E> state_;
};

template <typename E>
/// Void specialization for operations that return success or an error.
class [[nodiscard]] Result<void, E> {
 public:
  [[nodiscard]] static Result success() { return Result(); }

  [[nodiscard]] static Result failure(E error) { return Result(std::move(error)); }

  [[nodiscard]] bool has_value() const noexcept { return !error_.has_value(); }

  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

  [[nodiscard]] E& error() & { return error_.value(); }

  [[nodiscard]] const E& error() const& { return error_.value(); }

 private:
  Result() = default;
  explicit Result(E error) : error_(std::move(error)) {}

  std::optional<E> error_;
};

}  // namespace cellsim::core
