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

A 16-byte expanded header (`[cmd:i8][session:i32][surface:i16]
[flags:u8][seq:i32][corr_id:i16]`) is stubbed for future use, keyed
off a negative cmd byte. The sections below that describe signed
routing, flags, seq and corr_id document that expanded design —
they are not on the wire today.

No "read the header length, then read the header, then read the
payload." Just: read 4 bytes, then read the rest.

## Signed IDs give routing semantics for free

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

## Two-level dispatch is O(1)

type selects the command family. sub selects the variant.
Both are uint8 = 256 values each. Total: 65,536 possible commands
in a 512-byte dispatch table.

```c
cmd_handler_t cmd_handlers[256] = {
    [CMD_SYSTEM]  = handle_system,
    [CMD_FACE]    = handle_face,
    [CMD_SURFACE] = handle_surface,
    [CMD_VAR]     = handle_var,
    // ...
};

sub_handler_t sub_handlers[CMD_SURFACE_COUNT] = {
    [SUB_NEW_SURFACE] = handle_new_surface,
    [SUB_CLOSE]       = handle_close,
    [SUB_CLOSE_ACK]   = handle_close_ack,
    // ...
};

cmd_handlers[type](sub, session, surface, payload, len);
```

O(1) dispatch. No string comparison. No hash lookup. No if/else
chain. Two array indices, two function calls.

## Opcodes are category-encoded

Type byte ranges encode the command's role:

```
0x00-0x0F  System        (handshake, lifecycle)
0x10-0x1F  Ack/Response  (OK, ERROR)
0x20-0x2F  Face          (face ↔ broker)
0x30-0x3F  Surface       (surface lifecycle)
0x40-0x4F  Cross-app     (inter-app communication)
0x50-0x5F  Admin         (DB management)
0x60-0x6F  State         (query responses)
0x80-0xFF  App-specific  (private, opaque to broker)
```

You can tell what a message does from its type alone. A debugger
or relay doesn't need to know the exact opcode — just the category.

## Each message is self-contained

Every message carries its own routing information (session, surface),
its own command (type, sub), its own metadata (flags, seq, corr_id),
and its own payload. No connection state is needed to interpret a
message.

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
App sends: CMD_VAR+SUB_VAR_SET, session=1, surface=1, "count", 42
App sends: CMD_VAR+SUB_VAR_SET, session=1, surface=2, "temp", 22.5
App sends: CMD_CROSSAPP+SUB_SIGNAL, session=2, surface=0, "play"
```

Three messages, two sessions, two surfaces, one connection. The
broker routes by header fields. The app doesn't manage channels.

## The flags byte enables observability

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
uint8_t  type     = buf[0];
int32_t  session  = unpack_i32(buf + 1);
int16_t  surface  = unpack_i16(buf + 5);
uint8_t  sub      = buf[7];
uint8_t  flags    = buf[8];
int32_t  seq      = unpack_i32(buf + 9);
int16_t  corr_id  = unpack_i16(buf + 13);
const uint8_t *payload = buf + WIRE_HEADER_SIZE;
uint16_t payload_len = msg_len - WIRE_HEADER_SIZE;
```

16 bytes. No library needed. No parsing framework. No schema
definition. Any language that can read bytes can implement this.

## Debugging is trivial

```
Received: 32 01 00 00 00 01 00 00 00 03 00 00 00 00 00 00
          06 63 6f 75 6e 74 02 2a 00 00 00 00 00 00 00

byte 0:     0x32 = CMD_VAR
byte 1-4:   01 00 00 00 = session 1
byte 5-6:   01 00 = surface 1
byte 7:     00 = SUB_VAR_SET
byte 8:     00 = no flags
byte 9-12:  03 00 00 00 = seq 3 (app→face)
byte 13-14: 00 00 = corr_id 0 (fire-and-forget)
byte 15:    00
byte 16:    06 = name length 6
byte 17-22: 63 6f 75 6e 74 = "count"
byte 23:    02 = TAG_INT
byte 24-31: 2a 00 00 00 00 00 00 00 = 42
```

Print the hex. Read the fields. No special tools needed.

## The protocol is language-agnostic

```python
type    = buf[0]
session = struct.unpack('<i', buf[1:5])[0]
surface = struct.unpack('<h', buf[5:7])[0]
sub     = buf[7]
flags   = buf[8]
seq     = struct.unpack('<i', buf[9:13])[0]
corr_id = struct.unpack('<h', buf[13:15])[0]
payload = buf[16:]
```

```go
type_    := buf[0]
session  := int32(buf[1]) | int32(buf[2])<<8 | int32(buf[3])<<16 | int32(buf[4])<<24
surface  := int16(buf[5]) | int16(buf[6])<<8
sub      := buf[7]
flags    := buf[8]
seq      := int32(buf[9]) | int32(buf[10])<<8 | int32(buf[11])<<16 | int32(buf[12])<<24
corr_id  := int16(buf[13]) | int16(buf[14])<<8
payload  := buf[16:]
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

Type bytes 0xF8-0xFF are app-defined. 8 families × 256 sub-commands.
The broker forwards them opaquely. No wire.h changes needed.

```c
#define CMD_PRIVATE_0 0xF8
// App defines its own sub-commands:
// SUB_MY_DATA = 0
// SUB_MY_CONTROL = 1
// ...
```

Third-party apps can define their own commands without touching
the protocol. The broker routes by session_id. It doesn't parse
private messages. This is extensibility without complexity.

## The three-body protocol is built on top

The RESPANW BUG happened because three bodies (app, broker, face)
were not all in the conversation. The fix adds:

- SURFACE_CLOSING state (between RUNNING and DEAD)
- LAST_SURFACE notification (broker → app, asks quit or new surface)
- CLOSE_ACK timing (broker waits for app decision, 5s timeout)

All implemented with existing message types. No new wire fields
needed. The protocol provides the mechanism; the three-body dance
provides the policy.

## The protocol is the contract

Everything above the protocol (session management, surface lifecycle,
var caching, hot reload, crash recovery, inter-app communication)
is built on these 16 bytes. Everything below (transport, IPC,
framing) carries the bytes.

The protocol is the single point of agreement. Apps, faces,
brokers, relays, proxies, tools — they all agree on the header
and the message families. That's the entire contract.

If a message type exists, it's documented in `wire.h`. If it's not
in `wire.h`, it doesn't exist. No hidden messages, no out-of-band
signals, no side channels. Everything goes through the protocol.
