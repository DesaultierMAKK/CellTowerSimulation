# Changelog

All notable project changes will be recorded here.

## Unreleased

### Added

- Optional clean-room classic COMP2401 process simulation with `simulator`,
  `generator`, `vehicle`, and `stop` executables.
- Seven tower-server threads, independent vehicle processes, assignment-style
  movement and capacity, live green/red process telemetry, coverage zones, and
  a 20-second coordinated drain observable with `ps`.
- Unit coverage for classic topology, movement, and range calculations plus a
  bounded end-to-end process lifecycle smoke test.

### Fixed

- Avoided SFML UDev's explicit `/usr/include` usage requirement on affected
  CMake/GCC combinations.
- Added the HarfBuzz development package to the documented Ubuntu dependencies.
- Closed the tower shutdown registration race exposed by blocked idle clients.

## [1.0.0] - 2026-08-03

### Added

- Phase 0 repository scaffold.
- C++20 core library and cell-sim CLI foundation.
- CMake presets for development, release, offline, ASan+UBSan, and TSan builds.
- Pinned GoogleTest and nlohmann/json dependency declarations.
- Dependency-free smoke test and GoogleTest CLI test harness.
- Documentation, scenarios, Docker, and GitHub Actions foundations.
- Native visualization requirement, renderer-independent snapshot contract,
  and pinned SFML 3.1.0 dependency declaration.
- Phase 1 typed errors, result values, and validated strong identifiers.
- Move-only POSIX socket ownership and numeric IPv4 endpoint helpers.
- Exact `send_all` and `recv_exact` loops with `EINTR`, timeout, disconnect,
  and truncated-stream classification.
- Four-byte big-endian frame codec with a strict 64 KiB pre-allocation limit.
- Dependency-free and GoogleTest coverage for Phase 1 networking primitives.
- Phase 2 protocol version 1 envelope parsing, serialization, message catalogue,
  payload validation, bounded JSON depth, and required error-code names.
- Strict scenario parsing with unknown-field warnings or `--strict-config`
  rejection, semantic timing/range checks, and a 1 MiB configuration limit.
- Deterministic trajectory interpolation, log-distance signal/load scoring,
  hysteresis, time-to-trigger, ping-pong guard, recovery, and tie-breaking.
- `cell-sim validate --scenario PATH [--strict-config]` with a scenario summary.
- Phase 2 smoke and GoogleTest coverage; project version advanced to 0.3.0.
- Phase 3 concurrent TCP controller service with tower registration, heartbeat
  liveness, discovery, and bounded connection handling.
- Thread-safe session and reservation state with secure credentials, monotonic
  sequences, atomic target capacity, expiry, cancellation, and idempotent
  transfer validation.
- Phase 3 race, lifecycle, and real-loopback integration coverage; project
  version advanced to 0.4.0.
- Phase 4 persistent tower connections, controller-authorized client attach,
  numbered DATA acknowledgements, heartbeats, concurrent clients, malformed
  peer isolation, and bounded blocked-receive shutdown.
- Phase 5 make-before-break handover over a new TCP connection, controller token
  validation, exact sequence continuation, replay rejection, and failed-target
  fallback to the source connection.
- Combined Phase 4–5 real-loopback acceptance smoke; project version advanced
  to 0.6.0.
- Phase 6 deterministic integrated runner with injected simulation time,
  scheduled tower outages, same-session recovery, and idempotent stop handling.
- Bounded immutable snapshots, aspect-preserving viewport mapping, presentation
  styles, and a main-thread SFML 3.1 native window.
- Moving circular clients with green connected, red disconnected, and yellow
  handover states, fixed towers, serving links, and a labelled unit grid.
- `cell-sim run` with popup-by-default and display-free `--headless` operation.
- Per-run `events.jsonl`, `handovers.csv`, `summary.json`, and `run.log` output.
- Healthy, capacity, outage, and 100-client load acceptance coverage; project
  version advanced to 0.7.0.
- Phase 7 GCC/Clang CI matrix with independent format, clang-tidy,
  ASan+UBSan, TSan, coverage, Docker, and Xvfb GUI-smoke jobs.
- Test labels and dedicated tidy, coverage, and GUI-smoke presets, plus a
  strict aggregate quality-gate runner.
- Renderer lifecycle reporting and a virtual-display test for window creation,
  snapshot rendering, resize handling, and orderly closure.
- A 75% project-library line coverage floor with text, detailed HTML, and
  Cobertura reports, plus secret-redaction verification for every run artifact.
- Hardened non-root headless runtime image; project version advanced to 0.8.0.
- Phase 8 portfolio README in the specified release order, measured scenario
  evidence, an accurate visualizer preview, and a final acceptance walkthrough.
- Concise public API documentation across the core, networking, protocol,
  model, controller, client, tower, runner, and visualization interfaces.
- Explicit SIGINT integration coverage proving exit 130, joined services, and
  finalized output artifacts.
- Completed architecture, protocol, testing, contribution, security,
  limitations, and v2 roadmap documentation; version advanced to 1.0.0.
