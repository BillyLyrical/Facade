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

## Implementation Approach: picoquic Directly

### Why Not NNG's QUIC?

NNG (Nanomsg Next Gen) can theoretically use QUIC as a transport layer via the
`quic://` scheme. However, in our current NNG build, QUIC support is not available.
The NNG QUIC transport is experimental and depends on external QUIC libraries
(typically msquic) being available at build time.

Rather than waiting for NNG's QUIC support to mature, we use **picoquic directly**.
This gives us full control over the QUIC transport, direct access to picoquic's
features (connection migration, 0-RTT, etc.), and no dependency on NNG's
integration timeline.

### Why picoquic (Not msquic)

picoquic is Christian Huitema's lightweight, pure C QUIC implementation.
It's a better fit for Masque than Microsoft's msquic:

**picoquic advantages over msquic:**
- **Simpler API**: Direct C functions (`picoquic_create`, `picoquic_add_to_stream`)
  vs msquic's object-oriented indirection (`api->RegistrationOpen`, `api->StreamOpen`)
- **Pure C**: No C++ dependency, no COM-like patterns
- **Lightweight**: Smaller codebase, fewer abstractions, easier to debug
- **Unix-native**: Built-in `picosocks` for POSIX sockets, `picoquic_packet_loop`
  for event-driven I/O
- **Self-contained TLS**: Uses picotls internally, no OpenSSL dependency
- **Multipath support**: Native QUIC multipath (draft-ietf-quic-multipath)
- **Connection migration**: Built-in `picoquic_probe_new_path` API
- **0-RTT**: Native support via `picoquic_is_0rtt_available`
- **Datagram frames**: For unreliable messages (future: real-time signals)
- **Stream priority**: Fine-grained control over stream scheduling
- **Direct receive**: Out-of-order delivery for real-time data

**picoquic API overview:**

```c
// Create QUIC context (server or client)
picoquic_quic_t* quic = picoquic_create(
    max_connections, cert_file, key_file, NULL,
    "masque", callback_fn, ctx, NULL, NULL, NULL,
    current_time, NULL, NULL, NULL, 0);

// Server: accept connections via callback
// Client: create connection
picoquic_cnx_t* cnx = picoquic_create_client_cnx(
    quic, addr, current_time, 0, "host", "masque",
    stream_callback, ctx);

// Send data on stream
picoquic_add_to_stream(cnx, stream_id, data, len, is_fin);

// Mark stream active for polling
picoquic_mark_active_stream(cnx, stream_id, 1, stream_ctx);

// Event loop (or use picoquic_packet_loop)
picoquic_prepare_next_packet(quic, current_time, buffer, ...);
picoquic_incoming_packet(quic, bytes, len, addr_from, ...);
```

**Callback events:**
```c
picoquic_callback_stream_data     // Data received
picoquic_callback_stream_fin      // Stream finished
picoquic_callback_ready           // Connection ready
picoquic_callback_close           // Connection closed
picoquic_callback_prepare_to_send // Ready to send (polling)
```

### Option A: picoquic Directly (Recommended)

**Pros:**
- Full control over QUIC behavior
- Direct access to connection migration, 0-RTT, stream multiplexing
- Pure C, no C++ dependency
- Lightweight, easy to debug
- Built-in socket loop and event handling
- Self-contained TLS (picotls)
- Native multipath support
- BSD license (permissive)

**Cons:**
- New dependency (picoquic library)
- Separate from NNG — two transport libraries to maintain
- Need to write transport abstraction layer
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

**Option A (picoquic directly)** is the right choice for Masque because:

1. **Simplicity**: picoquic's API is direct C functions, not object-oriented
   indirection. Matches Masque's style.

2. **Control**: We need fine-grained control over streams, connection migration,
   and authentication. picoquic gives us this. NNG's abstraction may hide
   what we need.

3. **Timeline**: NNG QUIC is experimental. picoquic is production-ready today.
   We can start building now.

4. **Separation of concerns**: NNG handles local UDS transport (fast, simple).
   picoquic handles remote QUIC transport (encrypted, resilient). Different
   tools for different jobs.

5. **The wire protocol is the same**: Both transports carry the same
   `[surface_id:2][msg_type:1][payload...]` messages. The transport layer
   is just bytes.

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
- `masque_transport_quic` — wraps picoquic for `quic://` URIs
- masqued selects transport based on URI scheme

This keeps the IPC layer transport-agnostic. Apps and facades just connect
to a URI. The library picks the right transport.

---

## Implementation Plan

### Phase 1: Build picoquic

1. Build picoquic from source (`~/dev/picoquic/`)
   ```bash
   cd ~/dev/picoquic
   mkdir build && cd build
   cmake .. -DCMAKE_INSTALL_PREFIX=$HOME/.local
   make -j$(nproc)
   make install
   ```
2. Install headers and library to `~/.local/lib/` and `~/.local/include/`
3. Add picoquic to masque's build system (link with `-lpicoquic-core -lpicoquic-log -lpicotls-core -lpicotls-openssl`)
4. Verify picoquic runs on Linux (POSIX)

### Phase 2: QUIC Transport Layer

5. Write `masque/src/com/quic_transport.c` — picoquic wrapper
6. Implement `listen`, `connect`, `send`, `recv`, `close`
7. Handle picoquic callbacks:
   - `picoquic_callback_stream_data` — receive data
   - `picoquic_callback_ready` — connection established
   - `picoquic_callback_close` — connection closed
   - `picoquic_callback_prepare_to_send` — send data
8. Map picoquic events to masque's `ipc_event_t` format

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
22. Auth handshake in picoquic configuration
23. Reject unauthorized connections

### Phase 7: Hot Reload Across Devices

24. MSG_RECONNECT with QUIC URI
25. Var cache replay to remote facade
26. Device migration test

### Phase 8: Connection Migration

27. Test WiFi → 4G handoff
28. Verify Connection ID persistence (`picoquic_probe_new_path`)
29. Measure reconnection latency

---

## Files to Create/Modify

| File | What |
|------|------|
| `masque/src/com/quic_transport.c` | picoquic wrapper (new) |
| `masque/src/com/quic_transport.h` | QUIC transport header (new) |
| `masque/src/com/transport.c` | Transport abstraction (new) |
| `masque/src/com/transport.h` | Transport interface (new) |
| `masque/src/com/ipc_server.c` | Refactor to use transport |
| `masque/src/com/ipc_client.c` | Refactor to use transport |
| `masque/src/com/Makefile` | Add picoquic link, new objects |
| `masque/src/masqued/main.c` | Add QUIC listener |
| `masque/src/masqued/Makefile` | Add picoquic link |
| `masque/src/config/config.c` | Add `quic_listen` config |
| `masque/src/bind/bind.c` | Add `quic://` URI support |
| `masque/src/face/face.c` | Add `quic://` URI support |

---

## picoquic API Reference (Key Concepts)

### QUIC Context (Server)

```c
#include <picoquic.h>
#include <picoquic_packet_loop.h>
#include <picosocks.h>

// Server callback: handles all connection events
int server_callback(picoquic_cnx_t* cnx, uint64_t stream_id,
    uint8_t* bytes, size_t length, picoquic_call_back_event_t event,
    void* callback_ctx, void* stream_ctx) {
    switch (event) {
    case picoquic_callback_ready:
        // Connection established
        break;
    case picoquic_callback_stream_data:
        // Data received on stream
        break;
    case picoquic_callback_close:
        // Connection closed
        break;
    }
    return 0;
}

// Create server context
picoquic_quic_t* quic = picoquic_create(
    max_connections,      // max simultaneous connections
    "cert.pem",           // TLS certificate
    "key.pem",            // TLS private key
    NULL,                 // root certs (not needed for server)
    "masque",             // ALPN (Application-Layer Protocol Negotiation)
    server_callback,      // default callback for new connections
    NULL,                 // callback context
    NULL,                 // connection ID callback
    NULL,                 // connection ID callback data
    NULL,                 // reset seed
    picoquic_current_time(),
    NULL,                 // simulated time (NULL = wall time)
    NULL,                 // ticket file
    NULL,                 // ticket encryption key
    0);                   // ticket encryption key length
```

### QUIC Context (Client)

```c
// Client callback
int client_callback(picoquic_cnx_t* cnx, uint64_t stream_id,
    uint8_t* bytes, size_t length, picoquic_call_back_event_t event,
    void* callback_ctx, void* stream_ctx) {
    switch (event) {
    case picoquic_callback_ready:
        // Connection ready, can send data
        break;
    case picoquic_callback_stream_data:
        // Data received
        break;
    }
    return 0;
}

// Create client context
picoquic_quic_t* quic = picoquic_create(
    1,                    // max connections (client = 1)
    NULL,                 // cert file (not needed for client)
    NULL,                 // key file (not needed for client)
    NULL,                 // root certs
    "masque",             // ALPN
    client_callback,      // default callback
    NULL, NULL, NULL, NULL,
    picoquic_current_time(), NULL, NULL, NULL, 0);

// Create and start connection
struct sockaddr_in addr;
addr.sin_family = AF_INET;
addr.sin_port = htons(4433);
inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

picoquic_cnx_t* cnx = picoquic_create_client_cnx(
    quic, (struct sockaddr*)&addr,
    picoquic_current_time(), 0,
    "localhost",          // SNI (Server Name Indication)
    "masque",             // ALPN
    client_callback, ctx);

// Connection starts automatically after create_client_cnx
```

### Sending Data

```c
// Queue data on stream (copies to internal buffer)
picoquic_add_to_stream(cnx, stream_id, data, length, 0);  // 0 = not fin

// Queue data with fin (stream complete)
picoquic_add_to_stream(cnx, stream_id, data, length, 1);  // 1 = fin

// Mark stream active (polls for data via prepare_to_send callback)
picoquic_mark_active_stream(cnx, stream_id, 1, stream_ctx);

// In prepare_to_send callback:
uint8_t* buffer = picoquic_provide_stream_data_buffer(
    context, length, is_fin, is_still_active);
memcpy(buffer, data, length);
```

### Receiving Data

```c
// Data arrives via callback:
int callback(picoquic_cnx_t* cnx, uint64_t stream_id,
    uint8_t* bytes, size_t length,
    picoquic_call_back_event_t event, void* ctx, void* stream_ctx) {
    if (event == picoquic_callback_stream_data) {
        // Process bytes[0..length-1]
    }
    if (event == picoquic_callback_stream_fin) {
        // Stream complete
    }
    return 0;
}
```

### Event Loop

```c
// Option A: Use picoquic_packet_loop (recommended)
int packet_loop_cb(picoquic_quic_t* quic,
    picoquic_packet_loop_enum cb_mode, void* ctx, void* arg) {
    switch (cb_mode) {
    case picoquic_packet_loop_ready:
        break;
    case picoquic_packet_loop_after_receive:
        break;
    case picoquic_packet_loop_after_send:
        break;
    }
    return 0;
}

picoquic_packet_loop(quic, 4433, 0, 0, packet_loop_cb, ctx);

// Option B: Manual loop
uint8_t send_buffer[1536];
size_t send_length;
struct sockaddr_storage addr_to, addr_from;
int if_index;

// Prepare next packet
picoquic_prepare_next_packet(quic, picoquic_current_time(),
    send_buffer, sizeof(send_buffer), &send_length,
    &addr_to, &addr_from, &if_index, NULL, NULL);

// Send packet via UDP socket
sendto(sock, send_buffer, send_length, 0,
    (struct sockaddr*)&addr_to, ...);

// Receive packet
uint8_t recv_buffer[1536];
struct sockaddr_storage addr_from;
socklen_t from_len = sizeof(addr_from);
ssize_t recv_len = recvfrom(sock, recv_buffer, sizeof(recv_buffer),
    0, (struct sockaddr*)&addr_from, &from_len);

// Process received packet
picoquic_incoming_packet(quic, recv_buffer, recv_len,
    (struct sockaddr*)&addr_from, NULL, 0, 0,
    picoquic_current_time());
```

### ALPN (Application Protocol)

QUIC requires an ALPN (Application-Layer Protocol Negotiation) string.
For Masque, we use `"masque"` as the ALPN. Both client and server
must agree on this.

```c
// Set in picoquic_create() as the default_alpn parameter
picoquic_quic_t* quic = picoquic_create(..., "masque", ...);

// Server can set ALPN selector for multiple protocols
picoquic_set_alpn_select_fn(quic, alpn_select_fn);

// Client sets ALPN in picoquic_create_client_cnx
picoquic_cnx_t* cnx = picoquic_create_client_cnx(
    quic, addr, time, 0, sni, "masque", callback, ctx);
```

### Connection Migration

```c
// Probe new path (WiFi → 4G)
picoquic_probe_new_path(cnx, new_peer_addr, new_local_addr,
    picoquic_current_time());

// Path callbacks (enable to track migration)
picoquic_enable_path_callbacks(cnx, 1);

// In callback:
case picoquic_callback_path_available:
    // New path is ready
    break;
case picoquic_callback_path_suspended:
    // Old path is down
    break;
```

### 0-RTT Resumption

```c
// Check if 0-RTT is available
if (picoquic_is_0rtt_available(cnx)) {
    // Can send data immediately, before handshake completes
}

// Save session ticket for resumption
picoquic_save_session_tickets(quic, "ticket_store.bin");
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
| picoquic build issues on Linux | High | Test build early, check dependencies |
| picoquic API complexity | Medium | Start with minimal wrapper, expand |
| Two transport libraries | Medium | Clean abstraction, clear separation |
| Connection migration bugs | Low | picoquic handles this, test thoroughly |
| TLS certificate management | Medium | Start with pre-shared key, add mTLS later |

---

## Summary

QUIC is the right transport for Masque's remote future. picoquic gives us
production-quality QUIC today with a clean, simple C API. The wire protocol
doesn't change — we just add a new transport layer. The phased approach
(build → transport → abstraction → integration → remote → auth → migration)
reduces risk at each step.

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

**What quic.md delivers:** picoquic server/client, transport abstraction.

**What proxy.md needs:** A remote facade that renders UI.

**How to get there:**

1. Build picoquic, verify it runs on Linux
2. Write `quic_transport.c` — minimal picoquic wrapper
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
2. Configure picoquic for mTLS (`picoquic_set_client_authentication`)
3. Implement certificate validation
4. Add key rotation mechanism

**Verification:** Device with valid cert connects. Device with expired
cert rejected. Key rotation happens without disconnect.

### Critical Path

The fastest route to a working remote facade:

```
Build picoquic → Transport layer → Remote connection → Auth → Done
```

That's 4 phases. The rest (migration, URIs, proxy mode, mTLS) can
wait until the basic remote connection works.

**Week 1:** Build picoquic, write transport layer, test local QUIC.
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
