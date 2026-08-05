#!/usr/bin/env bash
set -euo pipefail

simulator=$1
generator=$2
stop_program=$3

scratch_dir=$(mktemp -d)
simulator_pid=
vehicle_pids=

cleanup() {
  if [[ -n ${vehicle_pids} ]]; then
    # These are only the exact child PIDs created by this smoke test.
    kill ${vehicle_pids} 2>/dev/null || true
  fi
  if [[ -n ${simulator_pid} ]]; then
    kill "${simulator_pid}" 2>/dev/null || true
  fi
  rm -rf "${scratch_dir}"
}
trap cleanup EXIT

"${simulator}" --headless >"${scratch_dir}/simulator.log" 2>&1 &
simulator_pid=$!
sleep 1

"${generator}" --count 8 --interval-ms 20 --seed 7 >"${scratch_dir}/generator.log"
vehicle_pids=$(sed -n 's/.* pid=//p' "${scratch_dir}/generator.log" | tr '\n' ' ')
if [[ -z ${vehicle_pids} ]]; then
  echo "classic generator did not report any child processes" >&2
  exit 1
fi

live_before=0
for pid in ${vehicle_pids}; do
  if kill -0 "${pid}" 2>/dev/null; then
    live_before=$((live_before + 1))
  fi
done
if (( live_before == 0 )); then
  echo "classic vehicle processes exited before shutdown" >&2
  exit 1
fi

"${stop_program}" --seconds 2
for _ in $(seq 1 60); do
  if ! kill -0 "${simulator_pid}" 2>/dev/null; then
    wait "${simulator_pid}"
    simulator_pid=
    break
  fi
  sleep 0.1
done
if [[ -n ${simulator_pid} ]]; then
  echo "classic simulator exceeded its shutdown deadline" >&2
  exit 1
fi

for _ in $(seq 1 30); do
  live_after=0
  for pid in ${vehicle_pids}; do
    if kill -0 "${pid}" 2>/dev/null; then
      live_after=$((live_after + 1))
    fi
  done
  if (( live_after == 0 )); then
    vehicle_pids=
    exit 0
  fi
  sleep 0.1
done

echo "${live_after} classic vehicle processes remained after shutdown" >&2
exit 1
