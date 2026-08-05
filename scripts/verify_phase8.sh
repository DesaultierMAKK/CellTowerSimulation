#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"
release_results="${repo_root}/build/phase8-results"

"${script_dir}/verify_phase7.sh"

cmake --preset dev -S "${repo_root}"
cmake --build --preset dev
ctest --preset dev
python3 "${script_dir}/validate_scenarios.py"
python3 "${script_dir}/validate_docs.py"

cmake -E remove_directory "${release_results}"
cmake -E make_directory "${release_results}"
for scenario in demo capacity outage load; do
  "${repo_root}/build/dev/cell-sim" run \
    --scenario "${repo_root}/configs/${scenario}.json" \
    --headless \
    --output "${release_results}/${scenario}"
done

"${repo_root}/tests/integration/sigint_smoke.sh" \
  "${repo_root}/build/dev/cell-sim" "${repo_root}"

if find "${repo_root}" \
    -path "${repo_root}/.git" -prune -o \
    -path "${repo_root}/.agents" -prune -o \
    -path "${repo_root}/build" -prune -o \
    -path "${repo_root}/results" -prune -o \
    -type f -print0 | xargs -0 file | grep -Eq 'ELF|shared object'; then
  echo "Release audit found a checked-in binary candidate" >&2
  exit 1
fi

if rg -n \
    'AKIA[0-9A-Z]{16}|gh[pousr]_[A-Za-z0-9_]{20,}|BEGIN (RSA|OPENSSH|EC) PRIVATE KEY' \
    "${repo_root}" --glob '!docs/BUILD_SPEC.pdf'; then
  echo "Release audit found credential-shaped content" >&2
  exit 1
fi

echo "Phase 8 release gates passed."
