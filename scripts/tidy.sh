#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"

for tool in cmake clang-tidy; do
  if ! command -v "${tool}" >/dev/null 2>&1; then
    echo "${tool} is required for static analysis" >&2
    exit 2
  fi
done

cmake --preset tidy -S "${repo_root}"
cmake --build --preset tidy
