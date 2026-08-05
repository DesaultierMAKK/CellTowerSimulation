# Application Protocol

## Fixed framing decision

TCP is an ordered byte stream and does not preserve application message
boundaries. Each application message uses:

1. A four-byte unsigned body length in network byte order.
2. Exactly body_length bytes of UTF-8 JSON.

The valid body range is 1 through 65536 bytes.

Receivers must use exact-read loops and senders must use complete-write loops.
One recv call must never be treated as one full message.

## Terminology

- TCP connection setup is performed by the operating system.
- CLIENT_ATTACH and HANDOVER_ATTACH are application protocol handshakes.
- Handover creates a new TCP connection to the target tower.
- session_id and monotonic sequence numbers preserve logical continuity.

## Envelope

Every JSON body contains `protocol_version`, `type`, `message_id`,
`sent_at_ms`, and `payload`. Responses also contain `correlation_id` matching
the request message ID. Version 1 validates required fields, numeric ranges,
message-specific payloads, JSON depth/node limits, and stable error names before
dispatch.

## Implemented flows

Phase 1 implements the byte-level frame transport. Phase 2 implements protocol
version 1 envelopes, all required message-type names and error-code names,
type-specific required payload fields, correlation rules for responses, JSON
nesting/node limits, and envelope serialization over the Phase 1 frame codec.
Phase 3 implements controller handlers for tower registration and heartbeat,
discovery, session creation, handover reservation, and transfer validation.
Every controller response correlates to the request message ID. Session and
transfer tokens are opaque and must never be logged.

Phase 4 uses a persistent tower connection after `CLIENT_ATTACH`; DATA is valid
only at the tower's expected sequence and receives a correlated `DATA_ACK`.
Phase 5 opens a separate target connection for `HANDOVER_ATTACH`. The target
validates the transfer token through controller TCP, returns
`HANDOVER_COMPLETE` with `last_acked_seq + 1`, and only then may the client close
the source connection. A failed target attach never changes the client socket.

Phase 6 reuses `CLIENT_ATTACH` with `recovery: true` after a serving connection
is lost. The client presents the existing session credentials and its last
acknowledged sequence to a discovered live tower. The controller atomically
releases the old active count, authorizes the new tower, and returns
`next_seq = last_acked_seq + 1`; the logical session ID does not change.

### Initial session and traffic

```mermaid
sequenceDiagram
    participant C as Client
    participant R as Controller
    participant T as Tower
    C->>R: SESSION_CREATE
    R-->>C: SESSION_CREATED
    C->>T: CLIENT_ATTACH
    T->>R: activate session
    T-->>C: CLIENT_ATTACHED
    loop numbered traffic
        C->>T: DATA(seq)
        T-->>C: DATA_ACK(seq)
    end
```

### Make-before-break handover

```mermaid
sequenceDiagram
    participant C as Client
    participant S as Source tower
    participant R as Controller
    participant T as Target tower
    C->>R: HANDOVER_REQUEST
    R-->>C: HANDOVER_GRANTED
    Note over C,S: source socket remains active
    C->>T: HANDOVER_ATTACH
    T->>R: HANDOVER_VALIDATE
    R-->>T: HANDOVER_VALID(next_seq)
    T-->>C: HANDOVER_COMPLETE(next_seq)
    C-xS: close old connection
```

## Failure behavior

- Empty, oversized, malformed, truncated, and unsupported-version frames are
  rejected with typed errors without allocating an untrusted body size.
- An unauthorized session, unknown/unavailable tower, full target, stale or
  replayed transfer, sequence mismatch, and timeout have stable protocol codes.
- A target failure before `HANDOVER_COMPLETE` leaves the source socket serving.
- Tower connection loss enters recovery using the same session ID and last ACK.
- Network peers receive bounded protocol errors, never internal stack traces.

## Security boundary

Session and transfer tokens are opaque simulation authorization values produced
from operating-system randomness. They are never written to console, run
artifacts, or CI logs. Traffic remains unencrypted and loopback-only in v1;
these tokens are not production authentication and the protocol must not be
presented as secure cellular infrastructure.
