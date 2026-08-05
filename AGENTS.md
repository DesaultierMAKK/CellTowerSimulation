# Cellular Handover Simulator - Agent Rules

Read docs/BUILD_SPEC.pdf before architectural changes. It is the source of
truth for v1 requirements and acceptance gates.

## Fixed decisions

- C++20, Linux/WSL2, CMake 3.28+, POSIX IPv4 TCP stream sockets.
- Four-byte big-endian length prefix followed by UTF-8 JSON, maximum 64 KiB.
- Real TCP in integrated and standalone modes.
- Application-level session handover; never claim TCP connection migration.
- Move-only RAII sockets, std::jthread, no detached threads, no owning raw
  pointers, and no global mutable singleton state.
- Pin nlohmann/json v3.12.0 and GoogleTest v1.17.0.
- Pin SFML 3.1.0 for the native 2D visualization.
- Integrated runs open a native visualization by default; tests and CI support
  --headless.
- No database, cloud, Kubernetes, browser dashboard, or native Windows layer.

## Required workflow

- Make focused changes and run the narrowest relevant tests first.
- Before completion, run development tests, ASan+UBSan, TSan, formatting,
  clang-tidy, coverage, Docker smoke tests, and all required scenarios.
- Do not disable or weaken tests to hide a failure.
- Do not leave required v1 TODOs, stubs, placeholders, or commented-out code.
- Never log session_token or transfer_token.
- Do not commit build output, generated results, binaries, tokens, or IDE state.
- Do not push, publish, or expose non-loopback ports without explicit approval.
