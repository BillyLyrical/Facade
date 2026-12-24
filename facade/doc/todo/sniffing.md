# Sniffing — Session Recording & Replay

> Status: PARKED — Committee discussion. No named consumer, depends on relay mode (parked).
> Do not implement from this doc. Ideas preserved for when recording/replay becomes real.
> Date: 2026-07-14 (parked)
> Builds on: `../doc/network.md`

## The ugly truth

Whoever owns the proxy owns the traffic. This is not a Facade problem.
This is a networking problem. This is a physics problem. If your packets
pass through someone else's machine, they can read them. Period.

```
App ←→ relay (someone else's VPS) ←→ Face
                ↑
          they see everything
          every var, every signal
          every blueprint, every click
```

This is true for QUIC with a relay. It's true for HTTP with a proxy.
It's true for TCP with a middlebox. It's true for any network that
isn't a direct wire between two machines you physically control.

The only defense is end-to-end encryption where the relay can't decrypt.
Facade doesn't have that yet. QUIC encrypts the transport, but if the
relay terminates the QUIC session, it decrypts. If it forwards encrypted
packets (relay mode), it can't read them — but it can still see metadata
(connection patterns, message sizes, timing).

**Be careful who you proxy/peer with.** Every relay, every cloud VPS,
every "free WiFi" access point is a man-in-the-middle by default.
They're not all malicious. But they all *can* be.

## What recording actually means

Recording a facade session means capturing every message that flows
between app and face. This includes:

| What | Sensitive? | Why |
|------|-----------|-----|
| Var updates | Yes | User state, form data, personal info |
| Signals | Yes | User actions, clicks, inputs |
| Blueprints | Maybe | App structure, UI layout |
| Stylesheets | No | Visual theme |
| i18n translations | No | Text strings |
| Session metadata | Yes | Who connected, when, how long |

A recording is a complete replay of a user's interaction with an app.
Handle it like you'd handle a database dump of the same data.

## Options

### Option 1: Facaded records in relay mode

When facaded relays traffic between app and face, it can optionally
log every message to a file.

```
App ←→ facaded (relay + recorder) ←→ Face
                    ↓
              session.log
```

**Pros:**
- Full visibility — sees all traffic
- No changes to app or face
- Centralized — one place to configure recording
- Natural extension of relay mode (`../doc/network.md` proxy/relay)

**Cons:**
- Relay sees everything (decrypts QUIC)
- Adds latency if writing synchronously
- Storage grows fast (thousands of messages/second for active UIs)
- Only works when facaded is in the path

**Implementation:**

```c
/* In facaded's relay forward loop */
if (m->record_fd >= 0) {
    struct record_entry entry = {
        .timestamp = get_time_us(),
        .direction = DIR_APP_TO_FAC,
        .surface_id = surface_id,
        .msg_type = msg_type,
        .payload_len = payload_len,
    };
    write(m->record_fd, &entry, sizeof(entry));
    write(m->record_fd, payload, payload_len);
}
```

### Option 2: Standalone sniffer

A transparent proxy that sits between app and face, captures traffic
without modifying it. Like tcpdump for facade IPC.

```
App ←→ sniffer ←→ Face
           ↓
      session.log
```

**Pros:**
- Doesn't require facaded in the path
- App and face don't know they're being recorded
- Can be deployed anywhere in the chain
- Passive — doesn't affect the session

**Cons:**
- Requires network-level interception (UDS is hard to tap)
- Adds a hop (latency)
- Must handle reconnection gracefully
- UDS sockets don't support tap mode — need to proxy, not sniff

**Implementation:**

The sniffer opens two IPC connections — one to facaded (posing as app),
one to face (posing as facaded). It forwards all bytes in both
directions while logging to a file.

```
App → sniffer(conn to facaded) → facaded
                                  ↓
                            face ← sniffer(conn to face)
                                  ↓
                            session.log
```

This is a MITM by design. The sniffer decrypts because it terminates
both connections. It can read everything.

### Option 3: App-side recording

The app records its own traffic. Uses `facade_bind_send_var()` wrapper
that logs every send.

**Pros:**
- App controls what's recorded (can filter sensitive data)
- No network tap needed
- Works with any transport

**Cons:**
- Only sees app → face traffic (not face → app signals)
- App must be modified
- Can't record other apps' sessions

### Option 4: Face-side recording

The face records everything it receives and sends.

**Pros:**
- Sees the final rendered state
- Can record widget tree + var updates together
- Works with any transport

**Cons:**
- Face must be modified
- Can't record other faces' sessions
- Large data (widget trees are verbose)

### Option 5: End-to-end encrypted with recording at the ends

Both app and face record locally. Neither relay nor broker can read
the traffic. Records are compared after the session for debugging.

**Pros:**
- Relay can't read traffic (true end-to-end encryption)
- Each side has a complete record
- No single point of trust

**Cons:**
- Requires encryption that relay can't terminate
- Records must be synchronized (timestamp alignment)
- Can't record from a central point
- Complex key management

**This is the only option that actually protects against malicious relays.**
Everything else is "trust the proxy."

## Replay

### What replay needs

1. **Recorded messages** with timestamps
2. **Blueprint** (from recording or current filesystem)
3. **Var cache state** at each point in time
4. **Signal log** (what the user clicked, typed, etc.)

### Replay modes

**Live replay:** Feed messages to a face at original speed.

```
replay session.log --face veneer --speed 1.0
```

**Fast replay:** Skip idle periods, replay only state changes.

```
replay session.log --face veneer --fast
```

**Step-through:** Pause at each state change, advance manually.

```
replay session.log --face veneer --step
```

**Cross-face:** Record on veneer, replay on flintlock.

```
replay session.log --face flintlock
```

This tests whether different faces render the same state correctly.

### Replay implementation

The replay tool reads the log file and feeds messages to a face:

```c
/* Read log entry */
struct record_entry entry;
read(log_fd, &entry, sizeof(entry));
uint8_t *payload = malloc(entry.payload_len);
read(log_fd, payload, entry.payload_len);

/* Simulate the message */
if (entry.direction == DIR_APP_TO_FAC) {
    /* Feed as if app sent it */
    ipc_client_send(fake_app_conn, msg, msg_len);
} else {
    /* Feed as if face sent it */
    ipc_server_send(fake_face_srv, entry.face_handle, msg, msg_len);
}

/* Wait for original timing */
usleep(entry.timestamp - prev_timestamp);
```

## Storage format

### Raw binary (compact, fast)

```c
struct record_entry {
    uint64_t timestamp_us;    /* microseconds since epoch */
    uint8_t  direction;       /* 0=app→fac, 1=fac→app */
    uint16_t surface_id;
    uint8_t  msg_type;
    uint16_t payload_len;
    /* payload follows */
};
```

**Pros:** Fast write, compact, no parsing overhead.
**Cons:** Not human-readable, needs tooling to inspect.

### JSON lines (readable, debuggable)

```json
{"ts":1720000000000000,"dir":"app→fac","sid":1,"type":23,"name":"count","val":42}
{"ts":1720000000150000,"dir":"fac→app","sid":1,"type":22,"name":"click"}
```

**Pros:** Human-readable, grep-able, easy to filter.
**Cons:** 10x larger, slower to write, parsing overhead.

### Hybrid: binary log + JSON index

Binary log for replay. JSON index for search. Index maps timestamps
to byte offsets in the binary log.

```
session.log       (binary, compact)
session.log.idx   (JSON, searchable)
```

**Best of both.** Search the index, seek in the log.

## Recording control

### Per-session

```ini
[record]
# Record all sessions (default: off)
enabled = false

# Record specific apps
include_apps = myapp,admin
exclude_apps = 

# Record specific surfaces
include_surfaces = *
exclude_surfaces = 
```

### Per-message

Add a recording hint to the wire protocol (future):

```
MSG_CONFIG (35) with recording dialect:
  dialect = STYLE_DIALECT_RECORD
  content = "record=true filter=count,status"
```

The face tells facaded: "record this session, but only these vars."

### On-demand

Admin command to start/stop recording:

```
CMD_START_RECORDING(session_id) → starts logging
CMD_STOP_RECORDING(session_id) → stops, finalizes file
```

## Privacy considerations

### What a relay operator can see

| Without recording | With recording |
|-------------------|---------------|
| Connection timing | Everything |
| Message sizes | Everything |
| Message frequency | Everything |
| IP addresses | Everything |
| QUIC session tokens | Everything |

A relay that terminates QUIC decrypts all traffic. Even without
recording, it can passively observe. With recording, it has a
complete transcript.

### What a relay operator CANNOT see (with E2E encryption)

| With E2E encryption | Without |
|---------------------|---------|
| Payload content | ✗ Visible |
| Var names and values | ✗ Visible |
| Signal names | ✗ Visible |
| Blueprint text | ✗ Visible |
| Timing patterns | Visible |
| Message sizes | Visible |
| Connection frequency | Visible |

True E2E encryption (relay can't terminate) protects content but
not metadata. This is the fundamental tradeoff of all encrypted
protocols.

### Recommendation

For local use (home network, same machine): recording is fine.
The user owns all ends.

For remote use (cloud relay, third-party proxy): assume traffic is
observed. Don't send sensitive data through relays you don't control.
If you must, implement E2E encryption (`../doc/network.md` auth committee: mTLS).

For recording: record locally, not on the relay. The relay sees
enough metadata already.

## Use cases

### Debugging

```
# Record session
facaded --record /tmp/debug.log

# User reproduces bug

# Replay
replay /tmp/debug.log --face veneer --step

# See exactly what happened, frame by frame
```

### Testing

```
# Record production session
replay /tmp/prod_session.log --face veneer --speed 10

# Record is now a regression test
# Run in CI: replay + compare final state
```

### Demos

```
# Record expert user session
replay /tmp/expert_session.log --face flintlock --speed 1.0

# Play at trade show, no live app needed
```

### Migration

```
# Record session on old system
replay /tmp/old_system.log --face new_face

# Verify new face renders same state
```

## What needs to be built

| Piece | Effort | Depends on |
|-------|--------|-----------|
| Recording format (binary + JSON index) | Small | — |
| Facaded recording in relay mode | Medium | `../doc/network.md` relay (future) |
| Standalone sniffer (MITM proxy) | Medium | — |
| Replay tool | Medium | Recording format |
| Admin commands (start/stop recording) | Small | Admin protocol |
| Privacy controls (include/exclude filters) | Small | Recording format |
| E2E encryption (true content protection) | Large | `../doc/network.md` auth (committee) |

## The motto

**Be careful who you proxy/peer with.**

Every relay is a potential eavesdropper. Every cloud VPS is a stranger's
computer. Every "free WiFi" is a public listener. Every corporate proxy
is a man-in-the-middle by design.

Facade gives you tools: relay mode for connectivity, recording for
debugging, replay for testing. Use them on machines you own, through
networks you trust, with people you know.

For everything else: encrypt end-to-end, record locally, and assume
metadata is visible.

The freedom is real. Native UIs over QUIC, no browser, no JavaScript,
no HTML — just your app on any screen. But freedom requires caution.
The same architecture that lets you render a dashboard on your phone
from a container in the cloud also lets a relay operator watch you do it.
