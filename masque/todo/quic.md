# QUIC Transport for Masque

> Status: Proposal
> Date: 2026-07-13
> See also: `proxy.md` — Remote Facades via QUIC

---

## What is QUIC?

QUIC (Quick UDP Internet Connections) is a modern transport layer network protocol originally designed by Google and later standardized by the IETF. It was built to replace TCP, fixing decades-old performance bottlenecks while retaining TCP's reliability.

The easiest way to understand QUIC is that it **takes the speed and flexibility of UDP, builds reliable delivery mechanisms on top of it, and bakes TLS 1.3 encryption directly into the protocol.**

Unlike traditional setups where your connection goes through a stack of separate layers (IP -> TCP -> TLS -> HTTP), QUIC combines the transport handshake and the security handshake into a single round trip.

---

## Why QUIC for Masque?

Masque's IPC is currently NNG over Unix domain sockets. Everything is local.
The proxy plan (`proxy.md`) wants remote facades — GUIs that follow you across
devices, across networks, across continents.

QUIC gives Masque what it needs for remote transport:

| Feature | Why Masque Needs It |
|---------|-------------------|
| **Encryption** | Remote traffic must be secure (TLS 1.3 mandatory) |
| **Reliability** | Widget trees and var updates must arrive intact |
| **Multiplexing** | Multiple surfaces per connection, no head-of-line blocking |
| **0-RTT resumption** | Reconnect after disconnect, replay state instantly |
| **Connection migration** | WiFi → 4G handoff without dropping the UI |
| **Ordered delivery** | Widget tree integrity per stream |

---

## The QUIC Benefits (Detailed)

### 1. Eliminating Head-of-Line Blocking

In standard NNG over TCP (`tcp://`), all data flows through a single, rigid stream. If you are multiplexing multiple channels or sending independent messages, and *one* packet is lost over the wire, TCP freezes the entire pipeline. Every other message must wait in line until that lost packet is retransmitted.

QUIC features **native multi-streaming**. Masque can map different message streams (surface 1, surface 2, signals, vars) to separate QUIC streams. If packet loss occurs on one stream, **it only blocks that specific stream.** The rest of your messages continue to deliver at maximum speed without interruption.

### 2. Built-In Transport-Layer Security (TLS 1.3)

To secure raw TCP, you typically have to layer it with TLS, which requires configuring a separate TLS library, handling multiple distinct handshakes, and dealing with extra processing overhead.

* QUIC has **mandatory encryption** baked right into its core specification.
* By using QUIC, Masque traffic is encrypted by default with TLS 1.3 semantics, preventing eavesdropping and tampering with lower handshake latency than TCP+TLS.

### 3. Near-Instant Connection Handshakes

Establishing a secure connection over TCP requires a multi-step dance: the TCP 3-way handshake (`SYN`, `SYN-ACK`, `ACK`), followed by the multi-step TLS handshake. This requires multiple round-trips (RTT) between nodes before you can send a single byte of application data.

QUIC cuts this down dramatically:

* **1-RTT Handshake:** For brand new connections, QUIC combines transport and cryptographic negotiation into a single round trip.
* **0-RTT Resumption:** If a client has connected to a peer previously, it can start sending encrypted application data on the *very first packet* of a re-established connection.

For Masque, this means: facade connects, gets blueprint, renders UI. Reconnects later, same state. No visible delay.

### 4. Seamless Connection Migration (Roaming)

A massive headache for distributed software is network roaming. Under TCP, a connection is bound strictly to a 4-tuple: `(Source IP, Source Port, Destination IP, Destination Port)`. If your device switches from Wi-Fi to a 4G/5G cellular network, its IP changes, the TCP socket breaks, and the library has to tear down and reconnect.

QUIC uncouples the connection from the IP address using a unique **Connection ID**. If a client's IP changes:

* The client simply sends a packet from the new IP containing the existing Connection ID.
* The server recognizes the ID and continues the conversation seamlessly.
* The connection never drops, and data keeps flowing without a re-handshake.

For Masque, this means: your phone hands off from WiFi to cellular. The GUI doesn't flicker.

---

## Implementation Approach: msquic Directly

### Why Not NNG's QUIC?

NNG (Nanomsg Next Gen) can theoretically use QUIC as a transport layer via the
`quic://` scheme. However, in our current NNG build, QUIC support is not available.
The NNG QUIC transport is experimental and depends on external QUIC libraries
(typically msquic) being available at build time.

Rather than waiting for NNG's QUIC support to mature, we use **msquic directly**.
This gives us full control over the QUIC transport, direct access to msquic's
features (connection migration, 0-RTT, etc.), and no dependency on NNG's
integration timeline.

### Option A: msquic Directly (Recommended)

Microsoft's QUIC implementation. Cross-platform, production-quality, C API.

**Pros:**
- Full control over QUIC behavior
- Direct access to connection migration, 0-RTT, stream multiplexing
- Production-quality, battle-tested (Windows, Azure, Outlook)
- Active development, Microsoft backing
- C API, natural fit for Masque's C codebase
- No dependency on NNG's integration timeline
- Can be built as static or shared library

**Cons:**
- New dependency (msquic library)
- Separate from NNG — two transport libraries to maintain
- Need to write transport abstraction layer
- msquic has its own configuration complexity (TLS, certificates)
- Build system integration (CMake)

### Option B: NNG's QUIC Transport

Wait for NNG to mature its QUIC support, which would plug into existing NNG
integration.

**Pros:**
- Same API as current NNG transport
- No new transport library — just NNG config
- Plugs into existing `nng dial/listen` patterns
- Less code to write

**Cons:**
- NNG QUIC is experimental, unknown timeline
- Less control over QUIC behavior
- Dependent on NNG's msquic integration (which may lag behind)
- May not expose all QUIC features we need
- Single point of failure (NNG's implementation)

### Recommendation

**Option A (msquic directly)** is the right choice for Masque because:

1. **Control**: We need fine-grained control over streams, connection migration, and authentication. msquic gives us this. NNG's abstraction may hide what we need.

2. **Timeline**: NNG QUIC is experimental. msquic is production-ready today. We can start building now.

3. **Separation of concerns**: NNG handles local UDS transport (fast, simple). msquic handles remote QUIC transport (encrypted, resilient). Different tools for different jobs.

4. **The wire protocol is the same**: Both transports carry the same `[surface_id:2][msg_type:1][payload...]` messages. The transport layer is just bytes.

---

## Architecture

### Current

```
App ←→ NNG/UDS ←→ masqued ←→ NNG/UDS ←→ Facade
```

Everything local. Same machine, same user, same everything.

### With QUIC

```
App (local) ←→ NNG/UDS ←→ masqued ←→ NNG/UDS ←→ Facade (local)
App (remote) ←→ QUIC ←→ masqued ←→ QUIC ←→ Facade (remote)
```

masqued listens on both. Local facades use UDS (fast). Remote facades use
QUIC (encrypted, loss-resilient, fast handshake). Same protocol over both
transports. Same MSG_NEW_SURFACE, same MSG_FACE_VAR, same everything.

### Transport Abstraction

The key insight: **the wire protocol doesn't change**. Both transports carry
the same messages. We just need a thin abstraction layer:

```c
typedef struct masque_transport {
    int (*listen)(const char *uri, void **server);
    int (*accept)(void *server, void **conn);
    int (*connect)(const char *uri, void **conn);
    int (*send)(void *conn, const void *data, size_t len);
    int (*recv)(void *conn, void *data, size_t len);
    int (*get_fd)(void *conn);
    void (*close)(void *conn);
} masque_transport_t;
```

- `masque_transport_nng` — wraps NNG for `unix://` URIs
- `masque_transport_quic` — wraps msquic for `quic://` URIs
- masqued selects transport based on URI scheme

This keeps the IPC layer transport-agnostic. Apps and facades just connect
to a URI. The library picks the right transport.

---

## Implementation Plan

### Phase 1: Build msquic

1. Build msquic from source (`~/dev/msquic/`)
2. Install headers and library to `~/.masque/lib/`
3. Add msquic to masque's build system
4. Verify msquic runs on Linux (POSIX)

### Phase 2: QUIC Transport Layer

5. Write `masque/src/com/quic_transport.c` — msquic wrapper
6. Implement `listen`, `connect`, `send`, `recv`, `close`
7. Handle msquic callbacks (connection, stream, receive)
8. Map msquic events to masque's `ipc_event_t` format

### Phase 3: Transport Abstraction

9. Define `masque_transport_t` interface
10. Refactor `ipc_server.c` and `ipc_client.c` to use transport interface
11. Add `quic://` URI parsing to `ipc_client_connect()`
12. Add `quic://` listener to `ipc_server_init()`

### Phase 4: masqued Integration

13. Add `quic_listen` config option
14. Start QUIC listener alongside UDS listener
15. Route remote connections to same session handler
16. Test: local QUIC (same machine, different transport)

### Phase 5: Remote Facade

17. Add `--connect quic://` flag to facades
18. Test remote connection over QUIC
19. Verify full handshake → NEW_SURFACE → render → signals
20. Test var updates over QUIC

### Phase 6: Authentication

21. Pre-shared key auth in QUIC handshake
22. Auth handshake in msquic configuration
23. Reject unauthorized connections

### Phase 7: Hot Reload Across Devices

24. MSG_RECONNECT with QUIC URI
25. Var cache replay to remote facade
26. Device migration test

### Phase 8: Connection Migration

27. Test WiFi → 4G handoff
28. Verify Connection ID persistence
29. Measure reconnection latency

---

## Files to Create/Modify

| File | What |
|------|------|
| `masque/src/com/quic_transport.c` | msquic wrapper (new) |
| `masque/src/com/quic_transport.h` | QUIC transport header (new) |
| `masque/src/com/transport.c` | Transport abstraction (new) |
| `masque/src/com/transport.h` | Transport interface (new) |
| `masque/src/com/ipc_server.c` | Refactor to use transport |
| `masque/src/com/ipc_client.c` | Refactor to use transport |
| `masque/src/com/Makefile` | Add msquic link, new objects |
| `masque/src/masqued/main.c` | Add QUIC listener |
| `masque/src/masqued/Makefile` | Add msquic link |
| `masque/src/config/config.c` | Add `quic_listen` config |
| `masque/src/bind/bind.c` | Add `quic://` URI support |
| `masque/src/face/face.c` | Add `quic://` URI support |

---

## msquic API Reference (Key Concepts)

### Registration

```c
MsQuicOpen(&api);           // Open msquic API
api->RegistrationOpen(&config, &registration);
```

### Configuration

```c
api->ConfigurationOpen(registration, alpn, alpn_count, &config);
// ALPN: Application-Layer Protocol Negotiation (e.g., "masque")
```

### Connection (Client)

```c
api->ConnectionOpen(registration, callback_handler, context, &connection);
api->ConnectionStart(connection, configuration, host, port);
```

### Connection (Server)

```c
api->ConnectionOpen(registration, callback_handler, context, &connection);
// Connection callback receives QUIC_CONNECTION_EVENT_NEW_STREAM events
```

### Streams

```c
api->StreamOpen(connection, QUIC_STREAM_OPEN_FLAG_UNIDIRECTIONAL,
                stream_callback, context, &stream);
api->StreamSend(stream, buffers, buffer_count, QUIC_SEND_FLAG_FIN, context);
```

### Callbacks

```c
QUIC_STATUS API_CALL ConnectionCallback(HQUIC connection, void *context,
    QUIC_CONNECTION_EVENT *event) {
    switch (event->Type) {
    case QUIC_CONNECTION_EVENT_CONNECTED:
        // Connection established
        break;
    case QUIC_CONNECTION_EVENT_SHUTDOWN_COMPLETE:
        // Connection closed
        break;
    // ...
    }
}
```

### ALPN (Application Protocol)

QUIC requires an ALPN (Application-Layer Protocol Negotiation) string.
For Masque, we'd use `"masque"` as the ALPN. Both client and server
must agree on this.

```c
const QUIC_BUFFER alpn = { sizeof("masque") - 1, (uint8_t *)"masque" };
```

---

## Testing

### Local QUIC Test

```bash
# Terminal 1: Start masqued with QUIC
masqued --quic-listen quic://0.0.0.0:4433

# Terminal 2: Start facade via QUIC
veneer --connect quic://localhost:4433

# Terminal 3: Start app
fonzie
```

### Remote QUIC Test

```bash
# Machine A (app server)
masqued --quic-listen quic://0.0.0.0:4433

# Machine B (facade)
veneer --connect quic://machineA:4433

# Machine C (app)
fonzie --connect unix:///tmp/masqued.sock
```

### Connection Migration Test

```bash
# Start on WiFi
veneer --connect quic://server:4433

# Switch to cellular (ip addr change)
# Verify: connection persists, no reconnect, UI undisturbed
```

---

## Risk Assessment

| Risk | Impact | Mitigation |
|------|--------|------------|
| msquic build issues on Linux | High | Test build early, check dependencies |
| msquic API complexity | Medium | Start with minimal wrapper, expand |
| Two transport libraries | Medium | Clean abstraction, clear separation |
| Connection migration bugs | Low | msquic handles this, test thoroughly |
| TLS certificate management | Medium | Start with pre-shared key, add mTLS later |

---

## Summary

QUIC is the right transport for Masque's remote future. msquic gives us
production-quality QUIC today. The wire protocol doesn't change — we just
add a new transport layer. The phased approach (build → transport →
abstraction → integration → remote → auth → migration) reduces risk
at each step.

The end result: your GUI follows you. App in New York, UI in Bombay.
A music rack controlling synths across three continents. The mesh.

---

## Getting to proxy.md: From QUIC Transport to Full Proxy

This section bridges the gap between "QUIC works" (this document) and
"remote facades work" (`proxy.md`). It's the practical path from
transport layer to user-facing features.

### What proxy.md Wants

proxy.md describes a world where:
- `masque://user@host:port/service` URIs connect to remote services
- Facades follow users across devices
- Sessions survive disconnects and resume on reconnect
- Agents hand off to humans seamlessly
- Access control prevents unauthorized connections

The QUIC transport is the foundation. proxy.md is the building on top.

### The Gap

| proxy.md Feature | quic.md Delivers | Gap |
|------------------|------------------|-----|
| Remote connection | QUIC transport | ✅ Done |
| URI resolution | Transport abstraction | ✅ Done |
| Authentication | Pre-shared key | 🔶 Partial |
| Session persistence | Var cache replay | ❌ Not yet |
| Device migration | Connection migration | 🔶 Partial |
| Access control | Allowlist | ❌ Not yet |
| Agent handoff | Handoff notes | ❌ Not yet |
| masque:// URIs | URI parsing | ❌ Not yet |
| Relay mode | NNG relay | ❌ Not yet |
| WebSocket fallback | NNG transport | ❌ Not yet |

### Phase-by-Phase Bridge

#### Phase 1: Transport That Works

**What quic.md delivers:** msquic server/client, transport abstraction.

**What proxy.md needs:** A remote facade that renders UI.

**How to get there:**

1. Build msquic, verify it runs on Linux
2. Write `quic_transport.c` — minimal msquic wrapper
3. Implement transport abstraction (`masque_transport_t`)
4. Refactor `ipc_server.c` and `ipc_client.c` to use abstraction
5. Test: local QUIC (same machine, `quic://localhost:4433`)

**Verification:** masqued listens on both UDS and QUIC. Facade connects via
QUIC. Widget tree arrives. UI renders. Signals work.

**Time estimate:** 2-3 days for someone familiar with both codebases.

#### Phase 2: Remote Connection

**What quic.md delivers:** QUIC transport over network.

**What proxy.md needs:** Facade on machine B renders app on machine A.

**How to get there:**

1. Run masqued on machine A with `quic_listen = quic://0.0.0.0:4433`
2. Run facade on machine B with `--connect quic://machineA:4433`
3. Run app on machine A (local UDS)
4. Verify: facade receives blueprint, renders UI, sends signals back

**Key question:** Does masqued route remote FAC_ELO connections correctly?
The session handler already accepts FACE_HELLO from any client. QUIC
connections should work the same way — just different transport.

**Verification:** Machine A app → masqued → QUIC → machine B facade.
UI appears on machine B. Clicks on machine B reach app on machine A.

#### Phase 3: Authentication

**What quic.md delivers:** TLS 1.3 encryption (mandatory in QUIC).

**What proxy.md needs:** Pre-shared key auth, access control.

**How to get there:**

1. Add `quic_key` config option to masqued
2. Client sends key in QUIC handshake (ALPN extension or first message)
3. Server validates key, rejects unauthorized connections
4. Add `remote` allowlist config

**Config format (from proxy.md):**

```ini
[transport]
quic_listen = quic://0.0.0.0:4433
quic_key = s3cret-k3y-h3re

[remote]
allow = quic://alice@phone:*
allow = quic://bob@office:4433
deny = *
```

**Verification:** Connection with wrong key fails. Connection with right
key succeeds. Allowlist blocks unknown clients.

#### Phase 4: Session Persistence

**What quic.md delivers:** QUIC connection with 0-RTT resumption.

**What proxy.md needs:** App state survives disconnect, replays on reconnect.

**How to get there:**

1. Masqued maintains var cache per session (already does this)
2. On reconnect, masqued replays var cache to new facade connection
3. Facade receives all current var values, updates widgets
4. UI shows current state, not initial state

**Key insight:** masqued already tracks session state. The var cache
is the state. Replaying it on reconnect gives the facade current state.

**Verification:** Connect facade, see UI. Disconnect facade. Reconnect
facade. UI shows same state (not reset to defaults).

#### Phase 5: Device Migration

**What quic.md delivers:** QUIC connection migration (WiFi → 4G).

**What proxy.md needs:** Seamless handoff between devices.

**How to get there:**

1. Connection migration works at transport layer (msquic handles it)
2. For device-to-device migration, need MSG_RECONNECT:
   - App receives MSG_RECONNECT with new facade URI
   - App's bind library swaps face connection
   - Var cache replays to new facade
   - Old facade disconnects
3. Implement MSG_RECONNECT in bind library and face library

**Verification:** Start on phone (veneer). Click "switch to laptop."
Phone facade disconnects. Laptop facade connects. UI appears on laptop.
App never noticed the switch.

#### Phase 6: masque:// URI Scheme

**What quic.md delivers:** `quic://host:port` connections.

**What proxy.md needs:** `masque://user@host:port/service` URIs.

**How to get there:**

1. Parse `masque://user@host:port/service` format
2. Resolve to `quic://host:port` for transport
3. Extract `user` for authentication
4. Extract `service` for routing (which app)
5. Register as xdg-mime handler on Linux

**URI format:**

```
masque://alice@home:4433/lights
  → scheme: masque
  → user: alice
  → host: home
  → port: 4433
  → service: lights
```

**Verification:** `xdg-open masque://alice@home:4433/lights` connects
to the lights service on home machine.

#### Phase 7: Access Control and Proxy Mode

**What quic.md delivers:** QUIC transport with auth.

**What proxy.md needs:** Allowlists, proxy-only mode, audit logging.

**How to get there:**

1. Implement allowlist/denylist in masqued config
2. Add proxy-only mode (routing + auth, no local apps)
3. Add audit logging (who connected, when, what they did)
4. Add groucho panel for managing remote access

**Verification:** Unknown client rejected. Known client allowed.
Proxy routes traffic between two machines. Audit log shows connections.

#### Phase 8: Production Security

**What quic.md delivers:** Pre-shared key auth.

**What proxy.md needs:** mTLS, certificate management, key rotation.

**How to get there:**

1. Generate per-device certificates
2. Configure msquic for mTLS
3. Implement certificate validation
4. Add key rotation mechanism

**Verification:** Device with valid cert connects. Device with expired
cert rejected. Key rotation happens without disconnect.

### Critical Path

The fastest route to a working remote facade:

```
Build msquic → Transport layer → Remote connection → Auth → Done
```

That's 4 phases. The rest (migration, URIs, proxy mode, mTLS) can
wait until the basic remote connection works.

**Week 1:** Build msquic, write transport layer, test local QUIC.
**Week 2:** Test remote connection, add pre-shared key auth.
**Week 3:** Session persistence, device migration.
**Week 4+:** URIs, proxy mode, production security.

### What Changes in Existing Code

| File | Change |
|------|--------|
| `masque/src/com/ipc_server.c` | Refactor to use transport abstraction |
| `masque/src/com/ipc_client.c` | Refactor to use transport abstraction |
| `masque/src/masqued/main.c` | Start QUIC listener if configured |
| `masque/src/masqued/session/session.c` | Handle remote connections (same logic) |
| `masque/src/bind/bind.c` | Add `quic://` URI parsing |
| `masque/src/face/face.c` | Add `quic://` URI parsing |
| `masque/src/config/config.c` | Add `quic_listen`, `quic_key` options |

**Key insight:** Most of the session/facet/app code doesn't change.
The transport is transparent. The wire protocol is the same. Only
the connection layer changes.

### What Doesn't Change

- Widget tree format
- Property encoding
- Signal/var protocol
- Blueprint format
- App API (`libmasque-bind`)
- Facade API (`libmasque-face`)
- Config format (mostly)

The transport is a pipe. What flows through it is identical.

### Testing Strategy

**Local QUIC test:** Same machine, `quic://localhost:4433`. Proves
transport works without network variables.

**Remote test:** Two machines on same network. Proves QUIC works
over real network, firewall rules, etc.

**WAN test:** Two machines on different networks. Proves QUIC works
across NAT, firewalls, internet routing.

**Migration test:** Switch from WiFi to cellular mid-session. Proves
connection migration works.

**Stress test:** Multiple facades, rapid reconnects, large widget
trees. Proves scalability.

Each test builds on the previous. Don't skip ahead.
