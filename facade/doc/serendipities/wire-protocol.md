# Wire Protocol Serendipities

The wire protocol is a 4-byte header and an opaque payload.

```
[cmd:u8][session:u16][surface:u8]
```

4 bytes. Every field is there for a reason. This design gives us
things we didn't design for.

## The header is fixed-size

No variable-length fields in the header. Always exactly 4 bytes.
The parser always knows where the payload starts.

```
byte  0:     cmd      (flat command byte — one unique value per command)
byte  1-2:   session  (u16 LE, facaded session id; 0 = redundant on app socket)
byte  3:     surface  (u8, window index local to the session, 1..255)
```

Commands are flat: each gets a unique byte value (CMD_COUNT jump
table), no family/sub split. Surface is session-local — there is
no global surface id; a window is named by the pair (session,
surface). Strings in payloads are `[uint16 len][char[] data]`,
integers little-endian.

`CMD_EXPANDED = 255` is reserved forever. No layout exists behind
it. The cmd byte is unsigned, always. The 4-byte header is the
only header that exists.

The sections below that describe signed routing, type/sub dispatch,
flags, seq and corr_id are the withdrawn expanded design — kept as
a record of ideas that never earned a wire. They are not protocol.

No "read the header length, then read the header, then read the
payload." Just: read 4 bytes, then read the rest.

## Signed IDs give routing semantics for free

> Withdrawn. session is u16, surface is u8 — both unsigned.
> Sign-encoded routing never shipped. Record only.

session and surface are signed. The sign tells the broker what to do:

```
session > 0: live, routable session (forwarded to sasquatch, Dexterity)
session = 0: session-level message (no specific session)
session < 0: local-only, never leaves this facaded

surface > 0: forward — toward receiver (windows, rendered surfaces)
surface = 0: session-level message (no specific surface)
surface < 0: backward — toward sender (contexts, processes, workers)
```

Negative IDs are free. They cost nothing to implement, nothing to
parse, and nothing to route. But they give us broadcast (-1),
agent sessions (-100 to -199), worker contexts (-1 to -N),
and app-defined semantics — all without adding fields.

## Jump-table dispatch is O(1)

Flat cmd byte indexes a handler array. One array slot, one call.
No string comparison. No hash lookup. No if/else chain.

```c
cmd_handler_t handlers[CMD_COUNT] = {
    [CMD_HELLO]      = handle_hello,
    [CMD_NEW_SURFACE]= handle_new_surface,
    [CMD_VAR_SET]    = handle_var_set,
    // ...
};

uint8_t cmd = p[0];
if (cmd == CMD_EXPANDED) { /* reserved, no header */ drop; }
if (cmd >= CMD_COUNT || !handlers[cmd]) { log_warn(...); drop; }
handlers[cmd](session, surface, payload, len);
```

O(1) dispatch, 4-byte header, no family/sub split.

> The old two-level scheme (type selects family, sub selects
> variant) is withdrawn. 65,536 slots bought nothing the flat
> byte catalog did not already give, and cost a second field.

## Command bytes are zone-encoded

Byte ranges encode ownership and role:

```
0x00–0xDF   Facade commands (flat catalog in wire.h)
              0x00–0x0F  System / gap
              0x10–0x1F  Ack / error
              0x20–0x2F  Face
              0x30–0x3F  Surface
              0x40–0x4F  Var / Admin
              0x50–0x5F  Admin / Signal
              0x60–0x6F  Config / State
              0x70–0x7F  Blueprint
0xE0–0xFE   Private — unowned, not Facade's
0xFF        CMD_EXPANDED — reserved forever, no layout
```

You can tell who owns a message from its byte alone.
A debugger or relay needs the zone, not the exact opcode.

## Each message is self-contained

Every message carries its own routing information (session, surface),
its own command (flat cmd byte), and its own payload.
No connection state is needed to interpret a message.

This means:
- **Stateless parsing** — no context needed between messages
- **Random access** — can join a stream mid-message and parse
- **Multiplexing is free** — session+surface routes the message
- **Replay** — log messages, replay them later, same result
- **Relay is trivial** — read header, route by session, forward

## Multiplexing is built in

session_id and surface_id are in every message header. Multiple
sessions, multiple surfaces, one connection. No separate channels,
no multiplexing layer, no stream IDs.

```
App sends: CMD_VAR_SET, session=1, surface=1, "count", 42
App sends: CMD_VAR_SET, session=1, surface=2, "temp", 22.5
App sends: CMD_SIGNAL,  session=2, surface=0, "play"
```

Three messages, two sessions, two surfaces, one connection. The
broker routes by header fields. The app doesn't manage channels.

## The flags byte enables observability

> Withdrawn. No flags byte exists on the wire.
> flags-as-a-concept keeps the door open; the bit assignments do not.
> Record of the idea that pre-committed semantics no consumer asked for.

8 bits, each a boolean flag:

```
bit 0: priority     — semantic urgency
bit 1: ack-required — receiver must acknowledge
bit 2: recorded     — message is from a replay
bit 3: injected     — message is from an agent
bit 4: compressed   — payload is compressed
bit 5: end-of-batch — last message in batch
bit 6: trace        — log through every hop
bit 7: reserved
```

Tools can filter by flags. A debugger shows only ack-required
messages. A recorder marks injected messages. A relay traces
messages with the trace flag. No special protocol needed — just
read the flags byte.

## Sequence numbers are cheap tracing

> Withdrawn. NNG and QUIC already deliver ordered, length-framed
> messages. seq-in-header only pays on an unordered transport —
> Facade doesn't have one. Record only.

Per-source, independent, no coordination. Positive seq = app→face.
Negative seq = face→app. Each source increments from the highest
seq it's seen. Collisions mean "both ends firing at once" — useful
diagnostic info.

```
App:   seq=1    →  face
Face:  seq=-1   →  app
App:   seq=2    →  face
App:   seq=3    →  face
Face:  seq=-2   →  app
```

Mostly interleaved. No timestamps needed (no kernel syscall).
No coordination between sender and receiver. Cheap, informative.

## Correlation IDs tie request to response

> Withdrawn. The closed catalog already names each reply opcode
> (VAR_GET→VAR_SET, admin→STATE_ACK). Generic corr_id is the
> mechanism for anonymous requests; there are none. Record only.

int16 per message. 0 = fire-and-forget. Non-zero = ties a query
to its response. The response carries the same sign as the query.

```
App sends:   CMD_VAR+SUB_VAR_GET, corr_id=+1
Face responds: CMD_VAR+SUB_VAR_SET, corr_id=+1 (same sign)
```

The app can match responses to requests without maintaining
internal state. The broker can verify request/response pairs.
Tools can trace complete transactions.

## The protocol is trivially parseable

```c
uint8_t  cmd      = buf[0];
uint16_t session  = unpack_u16(buf + 1);
uint8_t  surface  = buf[3];
const uint8_t *payload = buf + WIRE_HEADER_SIZE;
uint16_t payload_len = msg_len - WIRE_HEADER_SIZE;
```

4 bytes. No library needed. No parsing framework. No schema
definition. Any language that can read bytes can implement this.

## Debugging is trivial

```
Received: 40 01 00 01 06 63 6f 75 6e 74 02 2a 00 00 00 00 00 00 00
```

```
byte 0:     40 = CMD_VAR_SET
byte 1-2:   01 00 = session 1 (LE)
byte 3:     01 = surface 1
byte 4:     06 = name length 6
byte 5-10:  63 6f 75 6e 74 = "count"
byte 11:    02 = TAG_INT
byte 12-19: 2a 00 00 00 00 00 00 00 = 42
```

Print the hex. Read the fields. No special tools needed.

## The protocol is language-agnostic

```python
cmd     = buf[0]
session = struct.unpack('<H', buf[1:3])[0]
surface = buf[3]
payload = buf[4:]
```

```go
cmd     := buf[0]
session := uint16(buf[1]) | uint16(buf[2])<<8
surface := buf[3]
payload := buf[4:]
```

Same parsing in every language. No code generation. No schema
compiler. No IDL. Just read bytes.

## The protocol is wire-compatible across transports

The same bytes go over UDS, QUIC, SSH, WebSocket, Bluetooth.
The protocol doesn't know about the transport. The transport
doesn't know about the protocol.

This means:
- **Capture on UDS, replay on QUIC** — same bytes, different wire
- **Test with UDS, deploy on QUIC** — no protocol changes
- **Bridge between transports** — relay reads from one, writes to another
- **Protocol analysis on any transport** — same capture format

## Private commands are free

Zone 0xE0–0xFE is private-unowned. 31 flat values.
Not Facade's. Groups assign their own.

The rules (one rule, three layers — wire cmds, widget opcodes,
property opcodes):

- Facade guarantees nothing about uniqueness or portability here.
- Standard components (broker, face lib) ERROR on unexpected
  private commands. Never guess, never forward-and-hope.
- A private message works end-to-end only when both endpoints
  are private-aware — by definition, the same dev group.

0xFF is CMD_EXPANDED: reserved forever, no layout behind it.
Not part of the private zone. Not a real command.

Third-party groups extend without touching the protocol.
The broker routes by session_id. It doesn't parse private
payloads. Extensibility without complexity.

## The three-body protocol is built on top

The RESPANW BUG happened because three bodies (app, broker, face)
were not all in the conversation. The fix adds:

- SURFACE_CLOSING state (between RUNNING and DEAD)
- SURFACE_CLOSED notification (broker → app: reason, remaining,
  Because text — app decides quit or reopen; LAST_SURFACE is the
  deprecated predecessor)
- CLOSE_ACK timing (broker waits for app decision, 5s timeout)

All implemented with existing message types. No new wire fields
needed. The protocol provides the mechanism; the three-body dance
provides the policy.

## The protocol is the contract

Everything above the protocol (session management, surface lifecycle,
var caching, hot reload, crash recovery)
is built on these 4 bytes. Everything below (transport, IPC,
framing) carries the bytes.

The protocol is the single point of agreement. Apps, faces,
brokers, relays, proxies, tools — they all agree on the header
and the command catalog. That's the entire contract.

If a message type exists, it's documented in `wire.h`. If it's not
in `wire.h`, it doesn't exist. No hidden messages, no out-of-band
signals, no side channels. Everything goes through the protocol.
