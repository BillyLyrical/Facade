# QUIC Transport for Masque

> Status: Implemented (transport layer)
> See also: `proxy.md` — Remote Facades via QUIC
> See also: `masque/src/com/plan.md` — IPC architecture

---

## What is QUIC?

QUIC (Quick UDP Internet Connections) is a modern transport layer protocol
designed by Google and standardized by the IETF (RFC 9000). It replaces TCP
with a faster, more flexible protocol that **bakes TLS 1.3 encryption directly
into the handshake.**

The key idea: take UDP's speed, add reliable delivery, and combine the transport
and security handshakes into a single round trip.

```
Traditional:  IP → TCP → TLS → HTTP    (3 handshakes, 3 layers)
QUIC:         IP → UDP → QUIC+TLS      (1 handshake, 1 layer)
```

---

## Why QUIC for Masque?

Masque's IPC is NNG over Unix domain sockets — everything is local. QUIC
enables remote facades: GUIs that follow you across devices and networks.

| Feature | Why Masque Needs It |
|---------|-------------------|
| **Encryption** | Remote traffic must be secure (TLS 1.3 mandatory) |
| **Reliability** | Widget trees and var updates must arrive intact |
| **Multiplexing** | Multiple surfaces per connection, no head-of-line blocking |
| **0-RTT resumption** | Reconnect after disconnect, replay state instantly |
| **Connection migration** | WiFi → 4G handoff without dropping the UI |
| **Ordered delivery** | Widget tree integrity per stream |

### Head-of-Line Blocking

NNG over TCP uses a single stream. If one packet is lost, everything freezes
until it's retransmitted. QUIC's native multi-streaming means a lost packet
on stream 1 doesn't block stream 2.

### Connection Migration

TCP binds to `(src_ip, src_port, dst_ip, dst_port)`. Change IP → connection
dies. QUIC uses a Connection ID that survives IP changes. Your phone hands
off from WiFi to cellular — the GUI doesn't flicker.

### 0-RTT Resumption

New connections: 1-RTT (transport + TLS in one round trip).
Returning connections: 0-RTT (send data on the first packet).
Facade connects, gets blueprint, renders UI. Reconnects later — no delay.

---

## Architecture

### Current (local only)

```
App ←→ NNG/UDS ←→ masqued ←→ NNG/UDS ←→ Facade
```

### With QUIC (local + remote)

```
App (local)  ←→ NNG/UDS ←→ masqued ←→ NNG/UDS ←→ Facade (local)
App (remote) ←→ QUIC     ←→ masqued ←→ QUIC     ←→ Facade (remote)
```

masqued listens on both. Local facades use UDS (fast). Remote facades use
QUIC (encrypted, resilient). Same wire protocol over both transports.

### Transport Abstraction

The wire protocol doesn't change — both transports carry the same
`[uint8 msg_type][uint16 surface_id][payload...]` messages. The transport
layer is just bytes.

```
URI scheme → transport ops → implementation
  "unix://" → nng_server_ops / nng_client_ops → ipc_server.c / ipc_client.c
  "quic://" → quic_server_ops / quic_client_ops → quic_transport.c
```

The abstraction is in `masque/src/com/transport.h`:

```c
typedef struct masque_server_ops {
    const char *scheme;
    int  (*server_init)(masque_transport_t *t, const char *uri, int flags);
    int  (*server_send)(masque_transport_t *t, int handle, const void *data, size_t len);
    int  (*server_broadcast)(masque_transport_t *t, const void *data, size_t len);
    int  (*server_get_event_fd)(const masque_transport_t *t);
    ipc_event_t *(*server_read_event)(const masque_transport_t *t);
    void (*server_destroy)(masque_transport_t *t);
} masque_server_ops_t;
```

Callers pass a URI. `transport_server_ops()` dispatches to the right backend.

---

## Why picoquic?

picoquic is Christian Huitema's lightweight, pure C QUIC implementation.
We use it instead of Microsoft's msquic for these reasons:

- **Simpler API**: Direct C functions, no COM-like indirection
- **Pure C**: No C++ dependency
- **Lightweight**: Smaller codebase, easier to debug
- **Self-contained TLS**: Uses picotls internally
- **Native multipath**: `picoquic_probe_new_path` for connection migration
- **0-RTT**: `picoquic_is_0rtt_available`
- **Datagram frames**: For unreliable messages (future: real-time signals)
- **BSD license**: Permissive

---

## How It Works

### Server

```c
#include <picoquic.h>
#include <picoquic_packet_loop.h>

// Callback for all connection/stream events
int server_callback(picoquic_cnx_t *cnx, uint64_t stream_id,
    uint8_t *bytes, size_t length, picoquic_call_back_event_t event,
    void *ctx, void *stream_ctx) {
    switch (event) {
    case picoquic_callback_ready:
        // Connection established
        break;
    case picoquic_callback_stream_data:
        // Data received
        break;
    case picoquic_callback_close:
        // Connection closed
        break;
    }
    return 0;
}

// Create and start
picoquic_quic_t *quic = picoquic_create(
    max_conn, "cert.pem", "key.pem", NULL,
    "masque", server_callback, ctx,
    NULL, NULL, NULL, picoquic_current_time(),
    NULL, NULL, NULL, 0);

picoquic_packet_loop(quic, port, AF_INET, 0, 0, 0, loop_cb, ctx);
```

### Client

```c
picoquic_cnx_t *cnx = picoquic_create_client_cnx(
    quic, addr, picoquic_current_time(), 0,
    "hostname", "masque", callback, ctx);

// Send data
picoquic_add_to_stream(cnx, stream_id, data, len, 0);

// Receive via callback (picoquic_callback_stream_data)
```

### Key APIs

| Function | Purpose |
|----------|---------|
| `picoquic_create()` | Create QUIC context (server or client) |
| `picoquic_create_client_cnx()` | Create outbound connection |
| `picoquic_add_to_stream()` | Queue data on a stream |
| `picoquic_get_next_local_stream_id()` | Allocate a new stream |
| `picoquic_packet_loop()` | Run the event loop (blocking) |
| `picoquic_probe_new_path()` | Test a new network path (migration) |
| `picoquic_is_0rtt_available()` | Check if 0-RTT resumption is possible |
| `picoquic_close()` | Graceful connection close |

### Callback Events

| Event | Meaning |
|-------|---------|
| `picoquic_callback_ready` | Connection established, can send |
| `picoquic_callback_stream_data` | Data received on stream |
| `picoquic_callback_stream_fin` | Stream finished (all data delivered) |
| `picoquic_callback_close` | Connection closed by peer |
| `picoquic_callback_prepare_to_send` | Transport ready for more data |
| `picoquic_callback_path_available` | New network path is ready |

### ALPN

QUIC requires an ALPN (Application-Layer Protocol Negotiation) string.
Masque uses `"masque"`. Both client and server must agree.

---

## Files

| File | Purpose |
|------|---------|
| `masque/src/com/transport.h` | Transport abstraction interface |
| `masque/src/com/transport.c` | URI scheme dispatch |
| `masque/src/com/nng_transport.h/c` | NNG adapter (wraps ipc_server/ipc_client) |
| `masque/src/com/quic_transport.h/c` | picoquic wrapper |
| `masque/src/com/Makefile` | Auto-detects picoquic (`HAVE_QUIC`) |
| `masque/tests/quic/test_quic.c` | Integration test |

### How the Makefile Works

The Makefile checks for `~/dev/picoquic/build/libpicoquic-core.a`. If found,
it compiles `quic_transport.c` and links picoquic + picotls. If not found,
only NNG compiles. No errors either way.

```makefile
HAVE_QUIC := $(shell test -f $(PICOQUIC_BUILD)/libpicoquic-core.a && echo 1 || echo 0)

ifeq ($(HAVE_QUIC),1)
CFLAGS  += -DHAVE_QUIC=1 -I$(PICOQUIC_DIR)/picoquic -I$(PICOTLS_SRC)/include
LDFLAGS += -Wl,--start-group -lpicoquic-log -lpicoquic-core -Wl,--end-group \
           -Wl,--start-group -lpicotls-fusion -lpicotls-minicrypto -lpicotls-openssl -lpicotls-core -Wl,--end-group \
           -lssl -lcrypto -lm
endif
```

Note: picoquic-log and picoquic-core have circular dependencies, so they
must be linked with `--start-group`/`--end-group`.

---

## Building picoquic

```bash
cd ~/dev/picoquic
mkdir build && cd build
cmake .. -DPICOQUIC_FETCH_PTLS=Y    # auto-fetches picotls
make -j$(nproc)
```

The test certs are in `~/dev/picoquic/certs/` (cert.pem, key.pem).

### Environment Variables

The QUIC transport reads cert/key paths from environment variables:

```bash
export MASQUE_QUIC_CERT=/path/to/cert.pem
export MASQUE_QUIC_KEY=/path/to/key.pem
```

If not set, picoquic uses NULL (self-signed mode for testing).

---

## Testing

```bash
# Build and run the QUIC transport test
make -C masque/tests/quic run
```

The test forks: parent runs server, child runs client. Client sends
"hello from client", server replies "hello from server". Both PASS.

### Integration Test (future)

```bash
# Terminal 1: masqued with QUIC listener
masqued --quic-listen quic://0.0.0.0:4433

# Terminal 2: facade via QUIC
veneer --connect quic://localhost:4433

# Terminal 3: app (local UDS)
fonzie
```

---

## What's Left

| Phase | Status |
|-------|--------|
| Transport abstraction | ✅ Done |
| picoquic wrapper | ✅ Done |
| Local QUIC test | ✅ Done |
| masqued integration (`quic_listen` config) | ✅ Done |
| Remote facade via QUIC | ✅ Done |
| Authentication (pre-shared key) | ✅ Done |
| Hot reload (var cache, MSG_RECONNECT, facade swap) | ✅ Done |
| Connection migration | ❌ |
| `masque://` URI scheme | ❌ |
| Relay mode (firewall traversal) | ❌ |

masqued now listens on both UDS and QUIC. Remote facades connect via
`quic://`. PSK auth is optional. Facade swapping works via
CMD_SWITCH_FACADE with var cache replay.
