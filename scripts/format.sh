#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"
mode="${1:---check}"

if ! command -v clang-format >/dev/null 2>&1; then
  echo "clang-format is required" >&2
  exit 2
fi

mapfile -t sources < <(
  find "${repo_root}/app" "${repo_root}/include" "${repo_root}/src" \
    "${repo_root}/tests" -type f \
    \( -name '*.cpp' -o -name '*.hpp' \) -print | sort
)

if [[ "${mode}" == "--fix" ]]; then
  clang-format -i "${sources[@]}"
elif [[ "${mode}" == "--check" ]]; then
  clang-format --dry-run --Werror "${sources[@]}"
else
  echo "Usage: scripts/format.sh [--check|--fix]" >&2
  exit 2
fi
