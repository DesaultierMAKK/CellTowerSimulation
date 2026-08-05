# Always-on project rule

Follow the repository-root AGENTS.md and docs/BUILD_SPEC.pdf.

For every implementation phase:

1. Map changes to the specification requirement identifiers.
2. Add or update tests with the implementation.
3. Build with project warnings enabled.
4. Run the relevant tests before proceeding.
5. Record deliberate architectural decisions in docs/architecture.md.

Keep TCP transport, application protocol framing, session-handover semantics,
deterministic simulation behaviour, world-unit coordinates, and the native
visualization snapshot boundary explicit and technically accurate.
