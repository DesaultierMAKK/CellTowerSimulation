#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"
compiler="${CXX:-g++}"

if ! command -v "${compiler}" >/dev/null 2>&1; then
  echo "C++ compiler not found: ${compiler}" >&2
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
  -I"${repo_root}/include"
  -pthread
)

sources=(
  "${repo_root}/src/core/error.cpp"
  "${repo_root}/src/core/version.cpp"
  "${repo_root}/src/core/cli.cpp"
  "${repo_root}/src/net/socket.cpp"
  "${repo_root}/src/net/endpoint.cpp"
  "${repo_root}/src/net/io.cpp"
  "${repo_root}/src/protocol/frame.cpp"
)

"${compiler}" "${common_flags[@]}" "${sources[@]}" \
  "${repo_root}/app/main.cpp" -o "${temporary_build}/cell-sim"

"${compiler}" "${common_flags[@]}" "${sources[@]}" \
  "${repo_root}/tests/smoke/phase0_smoke.cpp" \
  -o "${temporary_build}/cellsim_phase0_smoke"

"${compiler}" "${common_flags[@]}" "${sources[@]}" \
  "${repo_root}/tests/smoke/phase1_network_smoke.cpp" \
  -o "${temporary_build}/cellsim_phase1_network_smoke"

version_output="$("${temporary_build}/cell-sim" --version)"
if [[ "${version_output}" != "cell-sim 1.0.0" ]]; then
  echo "Unexpected version output: ${version_output}" >&2
  exit 1
fi

"${temporary_build}/cell-sim" --help >/dev/null
"${temporary_build}/cellsim_phase0_smoke"
"${temporary_build}/cellsim_phase1_network_smoke"

(
  cd "${repo_root}"
  python3 scripts/validate_scenarios.py
)

if command -v cmake >/dev/null 2>&1 && command -v ninja >/dev/null 2>&1; then
  (
    cd "${repo_root}"
    cmake --preset offline
    cmake --build --preset offline -j
    ctest --preset offline --output-on-failure
  )
else
  echo "CMake/Ninja not available; direct compiler verification completed."
fi

echo "Phase 1 verification passed."
