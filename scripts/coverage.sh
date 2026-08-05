#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/.." && pwd)"
coverage_output="${repo_root}/coverage"

for tool in cmake gcovr; do
  if ! command -v "${tool}" >/dev/null 2>&1; then
    echo "${tool} is required for coverage" >&2
    exit 2
  fi
done

cmake --preset coverage -S "${repo_root}"
cmake --build --preset coverage
ctest --preset coverage

cmake -E remove_directory "${coverage_output}"
cmake -E make_directory "${coverage_output}"
gcovr \
  --root "${repo_root}" \
  --object-directory "${repo_root}/build/coverage" \
  --filter "${repo_root}/include" \
  --filter "${repo_root}/src" \
  --exclude "${repo_root}/src/visualization/native_renderer.cpp" \
  --exclude-unreachable-branches \
  --fail-under-line 75 \
  --print-summary \
  --txt "${coverage_output}/summary.txt" \
  --html-details "${coverage_output}/index.html" \
  --cobertura "${coverage_output}/coverage.xml"
