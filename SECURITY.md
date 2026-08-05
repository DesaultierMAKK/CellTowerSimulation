# Security Policy

## Supported version

Only the latest 1.x release on the main branch receives security fixes.

## Reporting

Do not open a public issue containing a token, credential, exploit, or sensitive
host information. Use GitHub's
[private vulnerability reporting form](https://docs.github.com/code-security/security-advisories/guidance-on-reporting-and-writing/privately-reporting-a-security-vulnerability)
under the repository Security section. The maintainer must enable that feature
before public release. Include the affected version, reproduction steps,
impact, and a minimal proof of concept. The maintainer will acknowledge the
report, investigate it privately, and coordinate disclosure after a fix.

## Security model

Version 1 binds services to 127.0.0.1 by default and is an educational
simulation. Protocol traffic is not encrypted. Session and transfer tokens are
simulation authorization mechanisms, not production authentication.

Tokens must never appear in console logs, structured output, or CI logs.

The parser validates frame size before allocation, bounds JSON complexity,
checks numeric ranges and finiteness, and returns stable errors without remote
stack traces. The project does not execute network fields as shell commands or
use them as output paths. A future non-loopback or TLS deployment requires a
separate threat model and is outside the supported v1 security boundary.
