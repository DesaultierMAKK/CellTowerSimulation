#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "cellsim/core/result.hpp"

namespace cellsim::core {

/// Returns cryptographically strong random bytes encoded as lowercase hex.
[[nodiscard]] Result<std::string> secure_random_hex(std::size_t byte_count);
/// Creates a prefixed opaque identifier from operating-system randomness.
[[nodiscard]] Result<std::string> secure_identifier(std::string_view prefix,
                                                    std::size_t random_byte_count = 16);

}  // namespace cellsim::core
