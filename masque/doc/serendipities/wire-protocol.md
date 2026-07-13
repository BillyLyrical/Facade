# Wire Protocol Serendipities

The wire protocol is 3 bytes of header and an opaque payload.

```
[uint8 msg_type] [uint16 surface_id] [payload...]
```

That's it. No version field, no compression, no encryption, no routing,
no authentication. Just a type, an address, and some bytes. This
minimal design gives us things we didn't design for.

## The header is tiny

3 bytes. For a typical var update (50 bytes), that's 6% overhead.
For a batch of 100 var updates, the header is noise. For a 10KB
blueprint tree, the header is 0.03%.

The header stays the same size regardless of payload. No per-message
fixed cost. No negotiation overhead. No handshake bytes. Just 3
bytes, every time.

## The header is fixed-size

No variable-length fields in the header. No length prefixes for the
header itself. Always exactly 3 bytes (or 5 with uint32 surface_id).
The parser always knows where the payload starts.

```
byte 0: msg_type
byte 1: surface_id low
byte 2: surface_id high
byte 3: payload starts here, always
```

No "read the header length, then read the header, then read the
payload." Just: read 3 bytes, then read the rest.

## Each message is self-contained

Every message carries its own routing information (surface_id) and
its own type. No connection state is needed to interpret a message.

This means:
- **Stateless parsing** — no context needed between messages
- **Random access** — can join a stream mid-message and parse from there
- **Multiplexing is free** — surface_id routes the message, no separate channels
- **Replay** — log messages, replay them later, they parse the same way

## The message type is a jump table index

uint8 = 256 values. The dispatch is a direct array lookup:

```c
handler_t handlers[256] = {
    [MSG_HELLO]         = handle_hello,
    [MSG_REGISTER]      = handle_register,
    [MSG_FACE_VAR]      = handle_var,
    [MSG_FACE_SIGNAL]   = handle_signal,
    // ...
};

handlers[msg_type](surface_id, payload, payload_len);
```

O(1) dispatch. No string comparison. No hash lookup. No if/else
chain. One array index, one function call.

## Opcodes are immutable

Once a message type is assigned, it never changes. MSG_HELLO is
always 1. MSG_REGISTER is always 2. New types are appended, never
replaced.

This means:
- **Old and new implementations coexist** — old code ignores unknown types
- **No version negotiation** — the protocol doesn't need a version field
- **Backward compatible** — add new messages without breaking old clients
- **Forward compatible** — old clients ignore messages they don't understand

## Multiplexing is built in

surface_id is in every message header. Multiple surfaces share one
connection. No separate channels, no multiplexing layer, no stream
IDs.

```
App sends: MSG_FACE_VAR, surface_id=1, "count", 42
App sends: MSG_FACE_VAR, surface_id=2, "temp", 22.5
App sends: MSG_FACE_SIGNAL, surface_id=1, "click"
```

Three messages, two surfaces, one connection. The broker routes by
surface_id. The app doesn't manage channels or streams.

## Batching falls out naturally

Multiple messages can be packed into one send:

```
[uint8 type1] [uint16 sid1] [payload1]
[uint8 type2] [uint16 sid2] [payload2]
[uint8 type3] [uint16 sid3] [payload3]
```

The receiver parses messages sequentially. Each message is self-
contained. No framing needed between messages — the payload length
is known from the message type (or carried in the payload itself).

For var updates, the payload contains a length-prefixed name and
typed value. The parser reads one message, advances, reads the next.

## The protocol is trivially parseable

```c
uint8_t msg_type = buf[0];
uint16_t surface_id = buf[1] | (buf[2] << 8);
const uint8_t *payload = buf + 3;
uint16_t payload_len = msg_len - 3;
```

4 lines of C. No library needed. No parsing framework. No schema
definition. Any language that can read bytes can implement this.

This is why we have bindings in C, Python, Go, and can add more
trivially. The protocol is so simple that the binding is mostly
the API, not the parsing.

## Debugging is trivial

```
Received: 17 01 00 06 63 6f 75 6e 74 02 2a 00 00 00 00 00 00 00

byte 0: 17 = 23 = MSG_FACE_VAR
byte 1-2: 01 00 = surface_id 1
byte 3: 06 = name length 6
byte 4-9: 63 6f 75 6e 74 = "count"
byte 10: 02 = TAG_INT
byte 11-18: 2a 00 00 00 00 00 00 00 = 42
```

Print the hex. Read the type. Read the surface_id. Parse the payload.
No special tools needed. A hex dump IS the protocol trace.

## The protocol is language-agnostic

```python
msg_type = buf[0]
surface_id = buf[1] | (buf[2] << 8)
payload = buf[3:]
```

```go
msgType := buf[0]
surfaceID := uint16(buf[1]) | uint16(buf[2])<<8
payload := buf[3:]
```

```rust
let msg_type = buf[0];
let surface_id = u16::from_le_bytes([buf[1], buf[2]]);
let payload = &buf[3..];
```

Same parsing in every language. No code generation. No schema
compiler. No IDL. Just read bytes.

## The protocol is wire-compatible across transports

The same bytes go over UDS, QUIC, SSH, WebSocket, Bluetooth. The
protocol doesn't know about the transport. The transport doesn't
know about the protocol.

This means:
- **Capture on UDS, replay on QUIC** — same bytes, different wire
- **Test with UDS, deploy on QUIC** — no protocol changes
- **Bridge between transports** — relay reads from one, writes to another
- **Protocol analysis on any transport** — same capture format

## Surface_id enables one-to-many

The app sends to a specific surface. The broker routes it. One
message, one destination. But the broker can also broadcast: send
the same message to all surfaces.

```
App → MSG_FACE_VAR, surface_id=1, "status", "ok"
Broker → deliver to surface 1's facade

App → MSG_FACE_VAR, surface_id=BROADCAST, "status", "ok"
Broker → deliver to all surfaces' facades
```

Broadcast is just a special surface_id. No protocol change needed.
The broker handles the fan-out.

## The protocol is the contract

Everything above the protocol (session management, surface lifecycle,
var caching, hot reload, crash recovery) is built on top of these
message types. Everything below (transport, IPC, framing) carries
the bytes.

The protocol is the single point of agreement. Apps, facades, brokers,
relays, proxies, tools — they all agree on the message types and the
3-byte header. That's the entire contract.

If a message type exists, it's documented in `wire.h`. If it's not
in `wire.h`, it doesn't exist. No hidden messages, no out-of-band
signals, no side channels. Everything goes through the protocol.
