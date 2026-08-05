#!/usr/bin/env bash

set -euo pipefail

if [[ "$#" -ne 2 ]]; then
  echo "usage: sigint_smoke.sh CELL_SIM SOURCE_ROOT" >&2
  exit 2
fi

cell_sim="$1"
source_root="$2"
output_directory="$(mktemp -d)"
console_log="$(mktemp)"
cleanup() {
  if [[ -n "${simulation_pid:-}" ]] && kill -0 "${simulation_pid}" 2>/dev/null; then
    kill -TERM "${simulation_pid}" 2>/dev/null || true
    wait "${simulation_pid}" 2>/dev/null || true
  fi
  rm -rf -- "${output_directory}"
  rm -f -- "${console_log}"
}
trap cleanup EXIT

"${cell_sim}" run \
  --scenario "${source_root}/configs/demo.json" \
  --headless \
  --output "${output_directory}" >"${console_log}" 2>&1 &
simulation_pid=$!

ready=false
for _ in $(seq 1 100); do
  if [[ -f "${output_directory}/run.log" ]]; then
    ready=true
    break
  fi
  if ! kill -0 "${simulation_pid}" 2>/dev/null; then
    echo "simulation exited before SIGINT readiness" >&2
    exit 1
  fi
  sleep 0.02
done
if [[ "${ready}" != true ]]; then
  echo "simulation did not become ready before deadline" >&2
  exit 1
fi

kill -INT "${simulation_pid}"
set +e
wait "${simulation_pid}"
status=$?
set -e
simulation_pid=""

if [[ "${status}" -ne 130 ]]; then
  echo "expected SIGINT exit 130, received ${status}" >&2
  sed -n '1,120p' "${console_log}" >&2
  exit 1
fi

python3 - "${output_directory}/summary.json" <<'PY'
import json
import pathlib
import sys

summary = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8"))
if not summary.get("interrupted"):
    raise SystemExit("summary must record interrupted=true")
if summary.get("fatal_errors") != 0:
    raise SystemExit("orderly SIGINT must not record a fatal error")
PY

for artifact in events.jsonl handovers.csv summary.json run.log; do
  if [[ ! -s "${output_directory}/${artifact}" ]]; then
    echo "SIGINT did not finalize ${artifact}" >&2
    exit 1
  fi
done

echo "Phase 8 SIGINT orderly shutdown smoke passed."
