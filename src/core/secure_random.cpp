#include "cellsim/core/secure_random.hpp"

#include <sys/random.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <utility>
#include <vector>

namespace cellsim::core {

Result<std::string> secure_random_hex(const std::size_t byte_count) {
  constexpr std::size_t kMaximumBytes = 64;
  if (byte_count == 0 || byte_count > kMaximumBytes) {
    return Result<std::string>::failure(
        make_error(ErrorCode::invalid_argument, "Random byte count must be between 1 and 64"));
  }

  std::vector<unsigned char> bytes(byte_count);
  std::size_t received = 0;
  while (received < bytes.size()) {
    const ssize_t result = ::getrandom(bytes.data() + received, bytes.size() - received, 0);
    if (result > 0) {
      received += static_cast<std::size_t>(result);
      continue;
    }
    if (result < 0 && errno == EINTR) {
      continue;
    }
    return Result<std::string>::failure(make_system_error("getrandom"));
  }

  constexpr std::array<char, 16> kHexDigits{
      '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f',
  };
  std::string encoded;
  encoded.resize(bytes.size() * 2);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    encoded[index * 2] = kHexDigits[bytes[index] >> 4U];
    encoded[index * 2 + 1] = kHexDigits[bytes[index] & 0x0FU];
  }
  return Result<std::string>::success(std::move(encoded));
}

Result<std::string> secure_identifier(const std::string_view prefix,
                                      const std::size_t random_byte_count) {
  if (prefix.empty()) {
    return Result<std::string>::failure(
        make_error(ErrorCode::invalid_argument, "Identifier prefix must not be empty"));
  }
  auto random = secure_random_hex(random_byte_count);
  if (!random) {
    return Result<std::string>::failure(random.error());
  }
  std::string identifier(prefix);
  identifier += '-';
  identifier += random.value();
  return Result<std::string>::success(std::move(identifier));
}

}  // namespace cellsim::core
