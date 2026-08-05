# Testing Strategy

## Layers

- Smoke: dependency-free checks that the core library and CLI build and run.
- Unit: GoogleTest coverage of isolated algorithms and protocol validation.
- Integration: real loopback sockets between controller, tower, and clients.
- End-to-end: deterministic healthy, capacity, outage, and load scenarios.

## Implemented tests

- The project version is 1.0.0.
- No arguments print help and succeed.
- --version prints a stable machine-readable version line.
- Unknown arguments produce exit code 2 and a useful error.
- The visualization snapshot contract represents client position, serving
  tower, connection state, and handover state without depending on SFML.

The framework-independent smoke test covers the version command. The
GoogleTest target covers all Phase 0 CLI behaviours.

Phase 1 smoke and unit coverage verifies:

- Big-endian prefix boundaries, including 1 byte, 64 KiB, and `uint32_t` max.
- Move construction, ownership transfer, and idempotent socket close.
- `recv_exact` across deliberately fragmented writes.
- Successful framed-body round trips over a real `socketpair` stream.
- Clean EOF versus a stream truncated after partial body data.
- Oversized frame rejection before allocating a body buffer.
- Strong ID and numeric IPv4 endpoint validation.

Phase 2 smoke and unit coverage verifies:

- Protocol envelope round trips and rejection of unsupported versions, unknown
  types, invalid payloads, missing correlations, and excessive JSON structure.
- Strict parsing of every checked-in scenario and permissive unknown-field
  warnings versus strict rejection.
- Duplicate IDs/ports, invalid timing, malformed paths, unknown schema, and
  unsupported fault rejection.
- Trajectory clamping and interpolation at starts, midpoints, waypoints, and
  ends.
- Distance, path loss, RSRP, utilization penalty, capacity checks, and invalid
  numeric inputs.
- Hysteresis, time-to-trigger, candidate reset, ping-pong guard, failure
  recovery, capacity filtering, and lexicographic tie-breaking.
- The public `cell-sim validate` command and its deterministic summary.

Phase 3 smoke, unit, and integration coverage verifies:

- Tower registration, heartbeat liveness expiry, recovery, and discovery.
- One active session per client and monotonic acknowledged sequences.
- Atomic capacity reservation under concurrent handover requests.
- Transfer expiry, cancellation, one-time consumption, and idempotent validation.
- Framed JSON controller RPC over real IPv4 loopback TCP sockets.

The combined Phase 4–5 smoke coverage verifies:

- Initial attach followed by DATA 1 through 100 with exact acknowledgements.
- Twenty-five clients exchanging traffic concurrently and closing cleanly.
- Malformed frame isolation and bounded stop while a peer blocks in receive.
- Hysteresis/time-to-trigger followed by A-to-B handover over a new TCP socket.
- Continuous sequence 50 to 51 across handover and traffic through sequence 100.
- Replayed target attach rejection without local or controller capacity drift.
- Failed target connection preserving the source socket and sequence 101.

Phase 6 smoke and end-to-end coverage verifies:

- Aspect-preserving viewport mapping and pure green/red/yellow style selection.
- Ordered bounded publication of complete immutable simulation snapshots.
- The demo performs two handovers and acknowledges every numbered frame.
- Simultaneous capacity contenders receive `TARGET_AT_CAPACITY` while tower
  load never exceeds configured capacity.
- A serving-tower outage recovers the same session without a gap or duplicate.
- The load scenario runs 100 moving clients against three live towers.
- Every run writes JSONL events, handover CSV, summary JSON, and a readable log
  without emitting session credentials.
- Headless execution uses the same runner without initializing a display.

Phase 7 quality automation verifies:

- GCC Debug and Clang Release builds pass the same tests.
- ASan+UBSan cover all tests and a complete healthy headless demo.
- TSan covers unit and integration tests separately from end-to-end execution.
- Every C++ source and header passes the checked-in clang-format policy.
- A curated clang-tidy profile treats every selected diagnostic as an error.
- Project-library line coverage is at least 75%; reports are emitted as text,
  detailed HTML, and Cobertura XML.
- The non-root Docker image validates a scenario and runs the headless demo.
- Under Xvfb, the SFML renderer creates a window, consumes snapshots, renders
  frames, observes a resize, and closes through the orderly stop path.

## Phase 7 commands

Run all gates on a fully provisioned Linux machine:

    ./scripts/verify_phase7.sh

The same gates are independent GitHub Actions jobs, so a failure identifies the
affected toolchain or quality property directly. The generated coverage report
is retained as a CI artifact.

Phase 8 release verification adds:

- A real CLI subprocess receives SIGINT only after output initialization,
  returns exit code 130, records `interrupted: true`, reports no fatal error,
  and finalizes all four output artifacts.
- Every README command is grouped by its required toolchain and mirrored by a
  development, quality, Docker, or scenario gate.
- Measured summaries for demo, capacity, outage, and load are recorded in
  `docs/release.md`; no throughput, coverage, or reliability value is invented.
- The final checklist maps implementation and verification evidence to
  AC-01 through AC-13.

## Rules

- Every network test will use a hard deadline.
- Fixed sleep must not be the only synchronization mechanism.
- Tests use ephemeral ports whenever possible.
- ASan+UBSan and TSan run in separate builds.
- End-to-end networking tests run with --headless.
- Viewport mapping, connection-colour selection, resize handling, and snapshot
  transfer are tested without opening a window where possible.
- A separate GUI smoke test opens a window only on a display-enabled runner.
- Failing tests are repaired at the root cause rather than skipped.
