# Version 1.0.0 Release Walkthrough

## Release scope

Version 1.0.0 completes Phases 0 through 8 of the build specification. It is a
clean-room C++20 rebuild of the original educational C socket project, with real
IPv4 loopback TCP, deterministic mobility, application-level handover,
capacity and outage scenarios, a native SFML visualizer, machine-readable run
artifacts, automated quality gates, and portfolio documentation.

The release changes are organized around these boundaries:

- `cellsim_core`, `cellsim_net`, and `cellsim_protocol` own validated values,
  socket lifetime, exact stream I/O, framing, and JSON envelopes.
- `cellsim_model` owns deterministic paths, simplified radio scoring, and the
  handover decision policy without network or rendering dependencies.
- Controller, tower, and mobile-client components exchange real framed TCP
  messages and preserve logical sessions across separate tower connections.
- `cellsim_runner` owns deterministic time, faults, service lifetime, metrics,
  immutable snapshots, and run artifacts.
- The SFML renderer runs on the main thread and consumes snapshots without
  owning or mutating networking state.

## Measured scenario results

The following values were produced by the version 1.0.0 release binary from the
checked-in scenarios on 2026-08-03. They are logical counts, not invented
throughput or latency claims.

| Scenario | Clients | Frames ACKed | Handovers | Reconnects | Gaps / duplicates | Result |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| `demo.json` | 1 | 150/150 | 2 succeeded, 0 failed | 0 | 0 / 0 | Success |
| `capacity.json` | 3 | 225/225 | 4 succeeded, 2 rejected | 0 | 0 / 0 | Success |
| `outage.json` | 1 | 100/100 | 2 succeeded, 1 failed | 1 | 0 / 0 | Success |
| `load.json` | 100 | 500/500 | 200 succeeded, 0 failed | 0 | 0 / 0 | Success |

Capacity evidence: tower B is configured for one client and its measured
maximum active count remained one while two handovers were rejected. Outage
evidence: the client recovered once and preserved its sequence without a gap or
duplicate. Load evidence: 100 clients completed against three towers with zero
fatal errors.

## Test and quality evidence

Locally runnable direct compiler suites for Phases 0, 1, 2, 3, 5, and 6 pass
with the project's warning set promoted to errors. Phase 6 covers the healthy,
capacity, outage, and 100-client scenarios, presentation rules, output files,
and credential redaction. Scenario validation and clang-format checks pass.

The checked-in GitHub Actions workflow provides independent gates for:

| Gate | Automated evidence |
| --- | --- |
| GCC/Clang | Debug GCC and Release Clang builds followed by CTest |
| ASan+UBSan | All tests plus the healthy headless demo |
| TSan | Unit and integration tests, separately from ASan |
| Format/tidy | No formatting diff and no selected unwaived project warnings |
| Coverage | gcovr reports with a 75% project-library line floor |
| Docker | Non-root image validates configuration and runs the demo |
| GUI smoke | Xvfb window creation, snapshots, resize event, and orderly close |

`scripts/verify_phase7.sh` reproduces the complete gate on a provisioned Linux
machine. The current constrained workspace does not contain CMake, Docker,
clang-tidy, gcovr, SFML, or Xvfb, so those external-tool gates must be confirmed
by CI before tagging the release.

## Terminology confirmation

The operating system performs TCP connection establishment. `CLIENT_ATTACH`
and `HANDOVER_ATTACH` are application protocol handshakes. A handover creates a
new TCP connection and resumes the same logical session at the next sequence;
the project never claims to migrate a TCP connection. Received-signal values
come from a simplified deterministic educational model, not LTE/5G or a
calibrated radio implementation.

## Acceptance checklist

| ID | Evidence | Status |
| --- | --- | --- |
| AC-01 | Documented Ubuntu/WSL2 prerequisites and CMake presets | Implemented; clean CI build is the release gate |
| AC-02 | CTest registers smoke, unit, integration, E2E, SIGINT, and GUI tests | Implemented; CI executes the full suite |
| AC-03 | Demo: 2 successful handovers, 150/150 ACKs, no gap | Passed locally |
| AC-04 | Capacity: 2 rejected attempts; target maximum equals capacity 1 | Passed locally |
| AC-05 | Outage: 1 reconnect, 100/100 ACKs, no gap | Passed locally |
| AC-06 | Separate ASan+UBSan preset, tests, and demo job | Automated release gate |
| AC-07 | Separate TSan preset and unit/integration job | Automated release gate |
| AC-08 | Coverage for malformed, oversized, truncated, and incompatible frames | Passed locally in phase suites |
| AC-09 | SIGINT test verifies exit 130 and finalized artifacts | Passed locally as `phase8.sigint_smoke` |
| AC-10 | GCC/Clang, tests, format, tidy, sanitizers, coverage, Docker, and GUI jobs | Implemented |
| AC-11 | Ignore rules plus release audit for TODOs, secrets, builds, and binaries | Passed locally |
| AC-12 | README commands map to presets/scripts; docs use honest semantics | Implemented |
| AC-13 | SFML default popup and display-free headless execution | GUI lifecycle automated under Xvfb |

## Remaining limitations

- Linux/WSL2 and POSIX IPv4 are the supported platform and socket family.
- Normal services bind to loopback; the protocol is not encrypted.
- The signal model is simplified and does not claim standards compliance.
- The runner writes local files and does not provide a database or distributed
  deployment layer.
- The native renderer is intentionally 2D and diagnostic rather than a game or
  network operations interface.

## Version 2 roadmap

A future version may add TLS and a production threat model, IPv6, trace import
and replay, richer propagation/interference models, generated scenario sets,
comparative performance reports, and a native Windows socket backend. These
features should preserve deterministic model tests and the immutable renderer
boundary rather than expanding v1 through undocumented shortcuts.

## Portfolio summary

- Built a multithreaded C++20 handover simulator using POSIX TCP stream sockets,
  bounded length-prefixed JSON, and application session continuity across new
  tower connections.
- Designed deterministic mobility, simplified signal/load scoring, capacity
  reservations, and outage recovery supporting a measured 100-client scenario.
- Implemented layered tests and release gates with GoogleTest/CTest,
  sanitizers, clang tools, coverage, Docker, GitHub Actions, and Xvfb.
