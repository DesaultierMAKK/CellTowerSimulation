# Architecture

## Status

Version 1.0.0 completes Phases 0 through 8 of the build specification. The
repository contains the POSIX socket and frame transport, protocol envelopes,
scenario model, concurrent controller/tower/client services, deterministic
runner, faults and recovery, result artifacts, native snapshot-driven renderer,
quality automation, and release documentation. Integrated execution always
uses real TCP on IPv4 loopback.

## Component responsibilities

- Controller: implemented tower registry, liveness, sessions, reservations,
  transfer token lifecycle, and concurrent framed control RPC.
- Tower: implemented persistent client TCP connections, attach/detach, data
  acknowledgement, heartbeat reporting, and active capacity.
- Mobile client: implemented session creation, application traffic, handover,
  sequence continuity, and failed-target fallback; movement orchestration and
  outage recovery are integrated by the Phase 6 runner.
- Simulation runner: implemented deterministic lifecycle, scheduled faults,
  recovery, immutable snapshots, metrics, and result generation.
- Visualization: implemented native SFML 3.1 window, aspect-preserving mapping,
  labelled grid, fixed towers, moving circles, colours, and serving links.
- Common libraries: socket ownership, framing, protocol, configuration,
  domain types, logging, metrics, IDs, and time.

The integrated runner must use real loopback TCP sockets. It may not replace
protocol traffic with direct in-process method calls.

## Implemented target boundaries

- cellsim_core: project identity, CLI, typed errors/results, and strong IDs.
- cellsim_net: move-only socket, numeric IPv4 endpoint, and exact stream I/O.
- cellsim_protocol: four-byte length prefix and bounded frame body transport.
- cellsim_model: strict configuration, trajectories, signal scoring, and
  stateful handover decisions.
- cellsim_controller: synchronized tower/session/reservation state and the
  concurrent framed-JSON TCP controller service.
- cellsim_tower: persistent attach, handover attach, DATA ACK, heartbeat, and
  bounded concurrent client handling.
- cellsim_client: logical session ownership, numbered traffic, and atomic
  source-to-target socket switching.
- cellsim_visualization: viewport, presentation mapping, and bounded snapshot
  channel, plus an optional SFML main-thread renderer.
- cellsim_runner: controller/tower/client orchestration, faults, traffic,
  metrics, and output artifacts.
- cellsim_application: dependency-aware CLI commands such as scenario
  validation; excluded from the dependency-free offline smoke target.
- cell-sim: executable entry point.
- cellsim_phase0_smoke: dependency-free build and CLI smoke test.
- cellsim_phase1_network_smoke: dependency-free networking/frame verification.
- cellsim_phase2_model_smoke: protocol, configuration, mobility, signal, and
  handover-decision verification.
- cellsim_phase3_controller_smoke: controller state races, token lifecycle,
  liveness, and real loopback RPC verification.
- cellsim_phase5_handover_smoke: Phase 4 DATA/concurrency gates plus Phase 5
  TTT, handover continuity, replay rejection, and abort recovery.
- cellsim_phase6_runner_smoke: healthy, capacity, outage, load, artifacts, and
  renderer-independent presentation acceptance coverage.
- cellsim_phase7_gui_smoke: display-dependent SFML creation, rendering, resize,
  and orderly close coverage under a virtual display.
- cellsim_unit_tests: GoogleTest-based unit tests.

## Native visualization contract

The integrated run opens a native 2D window by default. The simulation model
uses world units; it never stores pixel coordinates. A viewport transform maps
the scenario's world bounds into the current window size while preserving
aspect ratio and margins.

Required presentation:

- Towers remain fixed at their configured world positions.
- Each client or vehicle is drawn as a circle centered on its interpolated
  world position.
- A connected client is filled green.
- A disconnected client is filled red.
- A handover-in-progress client keeps its connection fill and receives a
  yellow outline until the new tower confirms attachment.
- A thin line connects a connected client to its serving tower.
- A labelled grid communicates distance in 10-unit intervals, with numeric
  labels every 50 units.
- The window title shows scenario identity and current simulation time.

The renderer runs on the main thread, as required by common desktop windowing
systems. Networking and simulation workers publish immutable
SimulationSnapshot values through a narrow synchronized boundary. The renderer
must not read service registries directly or mutate network state.

Closing the window requests an orderly simulation stop. The command-line
option --headless disables all window creation so tests, CI, Docker, and remote
servers can run deterministically without a display.

## Classic process compatibility layer

The optional classic mode cleanly recreates the observable architecture of the
2019 COMP2401 vehicle simulation without replacing the v1 controller/session
model. Four thin executables share `cellsim_classic`:

- `simulator` owns seven short-request TCP tower threads, one telemetry/control
  thread, a bounded snapshot publisher, and the main-thread SFML renderer.
- `vehicle` is one independently moving OS process. It tries tower ports in
  order, sends `CONNECT` or `UPDATE`, and reports position and connection state
  to the visualizer over a separate loopback telemetry port.
- `generator` uses `posix_spawn`, never a shell command, to start up to 100
  independent vehicle processes at the assignment-compatible two-per-second
  default rate.
- `stop` requests a 20-second drain. Towers reject new traffic immediately;
  vehicles use deterministic per-ID exit thresholds so `ps` shows the process
  population declining throughout the countdown.

Tower services bind only to `127.0.0.1:6000..6006`; visual telemetry and stop
control use `127.0.0.1:6099`. All messages retain the project's four-byte
big-endian length prefix, bounded JSON body, exact I/O, and RAII descriptor
ownership. The reconstructed seven-tower coordinates are documented defaults
because the original starter files are unavailable.

## Decision log

### ADR-001: C++20 rather than C++23

C++20 provides the required RAII and std::jthread support across the selected
GCC and Clang baselines. No C++23-only feature is necessary.

### ADR-002: Linux/WSL2 first

The project intentionally exposes POSIX socket behaviour. A future native
Windows backend is separate work.

### ADR-003: Offline Phase 0 verification

The development and CI presets use pinned GoogleTest dependencies. An offline
preset and framework-independent smoke test exist so the repository foundation
can still be validated where dependency downloads are unavailable.

### ADR-004: SFML 3.1 native renderer

SFML supplies a lightweight native C++ window, CircleShape primitives, event
handling, and modern namespaced CMake targets. Only its Graphics, Window, and
System components are required. Networking remains implemented with the
project's POSIX socket layer rather than SFML Network.

### ADR-005: Explicit result values at I/O boundaries

Fallible socket and framing operations return `Result<T>` with a stable error
category, optional operating-system code, and diagnostic message. Expected
peer closure and malformed input are not represented by exceptions. Socket
destruction remains non-throwing.

### ADR-006: Deterministic model before runtime services

Mobility, signal scoring, and handover-candidate timing are pure or narrowly
stateful model code. They do not open sockets, sleep, read wall-clock time, or
depend on the renderer. Services will supply simulation time and discovery
snapshots, which keeps algorithm tests fast and repeatable.

### ADR-007: Short-lived concurrent controller RPC

Each controller connection carries one framed request and one correlated
response. A managed `std::jthread` serves each accepted connection, completed
workers are reaped by the accept loop, and active connections are bounded by
configuration. One-second socket timeouts bound shutdown when a peer connects
but never completes a frame. Registry methods copy response data before JSON
serialization, so no network I/O occurs while controller state is locked.

Tower liveness and transfer expiry use controller-relative monotonic
milliseconds and are evaluated lazily on relevant RPC/state operations. This
avoids a polling thread while preserving deterministic expiry semantics.

### ADR-008: Make-before-break application handover

The mobile client retains its serving socket while it opens the target socket
and sends `HANDOVER_ATTACH`. Only a valid `HANDOVER_COMPLETE` with the expected
next sequence causes the source socket to close and the target socket to become
serving. Connection or validation failure leaves the source untouched. This is
application session continuity over two ordinary TCP connections, not TCP
connection migration.

### ADR-009: Injected simulation clock

The controller accepts a time provider. Standalone service use retains a
monotonic wall clock; the runner injects logical scenario milliseconds. Tower
liveness, reservation expiry, faults, movement, and handover decisions thus
share a repeatable time base in both visual and fast headless execution.

### ADR-010: Bounded immutable presentation boundary

The worker publishes complete value snapshots through a synchronized
latest-value channel. A slow 60 Hz renderer may skip obsolete frames but cannot
block or mutate networking. Visual and headless modes therefore execute the
same runner and differ only by the presence of a snapshot consumer.

### ADR-011: Human-readable run artifacts instead of a database

Each run owns a user-selected directory containing JSONL events, CSV handover
records, a JSON summary, and a plain-text log. This keeps deterministic evidence
portable and reviewable without adding persistence services to the educational
scope. Output creation refuses a nonempty directory unless explicitly forced.

### ADR-012: Loopback-only v1 security boundary

Version 1 services use numeric IPv4 loopback endpoints. Tokens authorize
simulation actions but do not provide transport confidentiality. The protocol
is intentionally not exposed as a production cellular or internet-facing
service; TLS and remote deployment require a future threat model.
