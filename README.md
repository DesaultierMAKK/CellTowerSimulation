# Cellular Handover Simulator

A clean-room, portfolio-grade rebuild of a 2019 C socket project as a modern
C++20 simulation of mobile clients, TCP-connected towers, and
application-level session handover.

## Current status

Phase 0 is complete: repository structure, build configuration, strict compiler
warnings, sanitizer presets, pinned dependency declarations, CLI foundation,
smoke tests, GoogleTest harness, Docker, CI, scenarios, and documentation
foundations are present. The visualization snapshot contract and pinned SFML
3.1.0 dependency are also established.

Networking, framing, controller, tower, client, handover, and metrics
implementations are introduced in subsequent phases.

## Technical direction

- C++20 on Linux or WSL2
- POSIX IPv4 TCP stream sockets
- Multithreaded services with managed std::jthread lifetimes
- Four-byte length-prefixed UTF-8 JSON messages
- Deterministic 2D mobility and simplified signal scoring
- Native SFML 3.1 window with fixed towers and moving circular clients
- Client circles shown in green when connected and red when disconnected
- World coordinates measured in simulation units and mapped to window pixels
- --headless execution for tests, CI, Docker, and server-only runs
- Application-level session continuity across new TCP connections
- CMake, GoogleTest, sanitizers, clang-tidy, Docker, and GitHub Actions

The operating system performs the TCP handshake. The future simulator will
implement its own application attach handshake. A tower handover will open a
new TCP connection and preserve a logical application session; it will not
migrate a TCP connection between servers.

## Phase 0 build

Required normal toolchain:

- CMake 3.28 or newer
- Ninja
- GCC 13 or newer, or Clang 17 or newer
- Git and network access during the first dependency configuration
- Linux windowing development libraries when building the visualization

Configure, build, and test:

    cmake --preset dev
    cmake --build --preset dev -j
    ctest --preset dev --output-on-failure

For a machine without dependency access, the offline preset builds the CLI and
framework-independent smoke test:

    cmake --preset offline
    cmake --build --preset offline -j
    ctest --preset offline --output-on-failure

If CMake is unavailable but GCC is installed, run:

    ./scripts/verify_phase0.sh

Then inspect the CLI:

    ./build/dev/cell-sim --help
    ./build/dev/cell-sim --version

## Repository map

- app: executable entry point
- include/cellsim: public C++ headers
- src: implementation by component
- tests: smoke, unit, integration, and end-to-end tests
- configs: deterministic checked-in scenarios
- cmake: warning, sanitizer, dependency, and analysis modules
- docs: architecture, protocol, testing, and full build specification
- include/cellsim/visualization: renderer-independent visual snapshot contract
- scripts: developer verification utilities

## Project scope

This is an educational network and concurrency simulator. It does not claim to
implement LTE, 5G NR, a full 3GPP handover procedure, or a calibrated radio
environment.

See docs/BUILD_SPEC.pdf for the full requirements and acceptance criteria.

## License

MIT