#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"

required_tools=(clang-format clang-tidy cmake ctest docker gcovr ninja xvfb-run)
for tool in "${required_tools[@]}"; do
  if ! command -v "${tool}" >/dev/null 2>&1; then
    echo "${tool} is required for the complete Phase 7 quality gate" >&2
    exit 2
  fi
done

"${script_dir}/format.sh" --check
"${script_dir}/tidy.sh"

cmake --preset asan -S "${repo_root}"
cmake --build --preset asan
ctest --preset asan
"${repo_root}/build/asan/cell-sim" run \
  --scenario "${repo_root}/configs/demo.json" \
  --headless \
  --output "${repo_root}/build/asan/phase7-demo" \
  --force

cmake --preset tsan -S "${repo_root}"
cmake --build --preset tsan
ctest --preset tsan -LE e2e

"${script_dir}/coverage.sh"

docker build -t cellular-handover-simulator:phase7 "${repo_root}"
docker run --rm cellular-handover-simulator:phase7 \
  validate --scenario configs/demo.json --strict-config
docker run --rm cellular-handover-simulator:phase7 \
  run --scenario configs/demo.json --headless --output /tmp/cellsim-demo

cmake --preset gui-smoke -S "${repo_root}" -DCELLSIM_WARNINGS_AS_ERRORS=ON
cmake --build --preset gui-smoke
xvfb-run -a ctest --preset gui-smoke -L gui

echo "Phase 7 quality gates QG-01 through QG-07 passed."
