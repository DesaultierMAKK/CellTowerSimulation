# Contributing

## Development workflow

1. Create a focused branch.
2. Make the smallest coherent change.
3. Add or update tests with the implementation.
4. Run formatting, the relevant tests, and a sanitizer build.
5. Update architecture or protocol documentation when behaviour changes.

## Local verification

For a normal implementation change, configure and run the development suite:

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Before requesting review, run the complete gate when the required tools and
virtual display are available:

```bash
./scripts/verify_phase7.sh
```

At minimum, run `./scripts/format.sh --check`, the narrowest affected test, and
the relevant sanitizer preset. Do not disable a failing test or weaken an
invariant to obtain a passing result.

## Pull request checklist

- The change is focused and contains no generated build or result output.
- New behavior has unit, integration, or end-to-end coverage at the right layer.
- Public API and behavior changes include concise documentation.
- Protocol, architecture, security, and scenario claims remain accurate.
- No session token, transfer token, credential, or non-loopback listener is added.
- Formatting and the locally available quality gates pass.

## Commit guidance

Use concise, imperative commit subjects such as:

- feat(net): add move-only socket owner
- test(protocol): cover fragmented frame reads
- docs: clarify application-level handover

Do not commit generated build output, simulation results, binaries, tokens, or
editor state.
