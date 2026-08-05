#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"
compiler="${CXX:-g++}"
json_include="${CELLSIM_NLOHMANN_INCLUDE:-}"

if ! command -v "${compiler}" >/dev/null 2>&1; then
  echo "C++ compiler not found: ${compiler}" >&2
  exit 2
fi
if [[ -z "${json_include}" && -f /usr/include/nlohmann/json.hpp ]]; then
  json_include="/usr/include"
fi
if [[ -z "${json_include}" && -f /tmp/cellsim-nlohmann-3.12.0/include/nlohmann/json.hpp ]]; then
  json_include="/tmp/cellsim-nlohmann-3.12.0/include"
fi
if [[ -z "${json_include}" || ! -f "${json_include}/nlohmann/json.hpp" ]]; then
  echo "nlohmann/json 3.12.0 headers were not found." >&2
  echo "Use CMake FetchContent or set CELLSIM_NLOHMANN_INCLUDE to its include directory." >&2
  exit 2
fi

temporary_build="$(mktemp -d)"
cleanup() {
  rm -rf -- "${temporary_build}"
}
trap cleanup EXIT

common_flags=(
  -std=c++20
  -Wall
  -Wextra
  -Wpedantic
  -Wconversion
  -Wsign-conversion
  -Wshadow
  -Wformat=2
  -Wnull-dereference
  -Wdouble-promotion
  -Werror
  -DCELLSIM_HAS_JSON=1
  -I"${repo_root}/include"
  -I"${json_include}"
  -pthread
)

sources=(
  "${repo_root}/src/core/error.cpp"
  "${repo_root}/src/core/secure_random.cpp"
  "${repo_root}/src/core/version.cpp"
  "${repo_root}/src/core/cli.cpp"
  "${repo_root}/src/net/socket.cpp"
  "${repo_root}/src/net/endpoint.cpp"
  "${repo_root}/src/net/io.cpp"
  "${repo_root}/src/protocol/frame.cpp"
  "${repo_root}/src/protocol/message.cpp"
  "${repo_root}/src/model/trajectory.cpp"
  "${repo_root}/src/model/signal.cpp"
  "${repo_root}/src/model/handover.cpp"
  "${repo_root}/src/model/config.cpp"
  "${repo_root}/src/controller/state.cpp"
  "${repo_root}/src/controller/server.cpp"
  "${repo_root}/src/controller/client.cpp"
  "${repo_root}/src/tower/server.cpp"
  "${repo_root}/src/client/mobile_client.cpp"
  "${repo_root}/src/app/application_cli.cpp"
)

"${compiler}" "${common_flags[@]}" "${sources[@]}" \
  "${repo_root}/app/main.cpp" -o "${temporary_build}/cell-sim"
"${compiler}" "${common_flags[@]}" "${sources[@]}" \
  "${repo_root}/tests/smoke/phase5_handover_smoke.cpp" \
  -o "${temporary_build}/cellsim_phase5_handover_smoke"

version_output="$("${temporary_build}/cell-sim" --version)"
if [[ "${version_output}" != "cell-sim 1.0.0" ]]; then
  echo "Unexpected version output: ${version_output}" >&2
  exit 1
fi
"${temporary_build}/cellsim_phase5_handover_smoke"

(
  cd "${repo_root}"
  python3 scripts/validate_scenarios.py
)

if command -v cmake >/dev/null 2>&1 && command -v ninja >/dev/null 2>&1; then
  (
    cd "${repo_root}"
    cmake --preset dev
    cmake --build --preset dev -j
    ctest --preset dev --output-on-failure
  )
else
  echo "CMake/Ninja not available; direct compiler verification completed."
fi

echo "Phase 5 verification passed."
