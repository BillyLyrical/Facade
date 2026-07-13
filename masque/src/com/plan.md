# IPC Transport Layer

## Overview

The `com/` directory implements Masque's transport layer — the pipe between
apps, masqued, and facades. Two transports are supported:

- **NNG** (`unix://`): Local UDS, fast, for same-machine IPC
- **picoquic** (`quic://`): Remote QUIC, encrypted, for cross-network IPC

Both carry the same wire protocol: `[uint8 msg_type][uint16 surface_id][payload...]`.
The transport is a pipe. What flows through it is identical.

## Files

| File | Purpose |
|------|---------|
| `ipc.h` | Shared types: `ipc_event_t`, `ipc_event_type_t` |
| `ipc.c` | `ipc_event_free`, `ipc_err_str` |
| `ipc_server.h/c` | NNG server: pair1 poly, listener, recv thread, handle map |
| `ipc_client.h/c` | NNG client: pair1, dial, recv thread |
| `transport.h` | Transport abstraction interface |
| `transport.c` | URI scheme dispatch |
| `nng_transport.h/c` | NNG adapter wrapping ipc_server/ipc_client |
| `quic_transport.h/c` | picoquic wrapper |
| `log.c` | IPC logging |
| `Makefile` | Auto-detects picoquic (`HAVE_QUIC`) |

## Design Principles

- **No blocking in consumer thread.** Both sides use self-pipe event dispatch.
- **Symmetric architecture.** Server and client use the same pattern.
- **Raw bytes only.** No framing, no serialization.
- **Transport-agnostic callers.** Pass a URI, get the right transport.

## Architecture

```
┌──────────────────────────────────────────────────────┐
│                   Consumer Thread                     │
│            (masqued / main event loop)                │
│                                                       │
│  epoll_wait([server_event_fd, client_event_fd])       │
│  ↓                                                    │
│  server: server_read_event() → ipc_event_t*           │
│  client: client_read_event() → ipc_event_t*           │
│  ↓                                                    │
│  Handle events, send messages via server_send()        │
└───────────────┬──────────────────────┬───────────────┘
                │ self-pipe            │ self-pipe
┌───────────────┴──────────┐ ┌────────┴───────────────┐
│  NNG: recv thread        │ │  QUIC: packet loop      │
│  nng_recvmsg loop        │ │  picoquic_packet_loop   │
│  map pipe → handle       │ │  callback → event_write │
└───────────────────────────┘ └─────────────────────────┘
```

## Transport Abstraction

`transport.h` defines the interface:

```c
typedef struct masque_server_ops {
    const char *scheme;      /* "unix" or "quic" */
    int  (*server_init)(masque_transport_t *t, const char *uri, int flags);
    int  (*server_send)(masque_transport_t *t, int handle, const void *data, size_t len);
    int  (*server_broadcast)(masque_transport_t *t, const void *data, size_t len);
    int  (*server_get_event_fd)(const masque_transport_t *t);
    ipc_event_t *(*server_read_event)(const masque_transport_t *t);
    void (*server_destroy)(masque_transport_t *t);
} masque_server_ops_t;
```

`transport_scheme(uri)` extracts the scheme. `transport_server_ops(uri)`
returns the right ops table. Callers don't know or care which transport
is underneath.

## NNG Transport (unix://)

Uses NNG's PAIR1 polyamorous mode over Unix Domain Sockets.

- Server: one `pair1` socket, listens on `~/.masque/sock/<name>.sock`
- Clients: standard `pair1` sockets dialing into the server path
- Handle map: `nng_pipe_t` → `int` handle (1-based, max 64)
- Pipe notify: connect/disconnect events via `nng_pipe_notify`

### NNG Quirks

1. `nng_listen()` fails with IPC + pair1 poly → use `nng_listener_create()` + `nng_listener_start()`
2. `nng_listener_create` needs full URL (`ipc:///path`), not bare path
3. NNG v2 requires `nng_init(NULL)` before any socket ops
4. `pair1` poly mode is deprecated (still works, but heads up)
5. SIGPIPE: `signal(SIGPIPE, SIG_IGN)` at init

## QUIC Transport (quic://)

Wraps picoquic. Same self-pipe event pattern as NNG.

- Server: `picoquic_create()` → `picoquic_packet_loop()` in background thread
- Client: `picoquic_create_client_cnx()` → packet loop in background thread
- Callbacks write events to self-pipe (`picoquic_callback_ready`, `_stream_data`, `_close`)
- Handle map: `picoquic_cnx_t` → `int` handle (same pattern as NNG)
- Cert/key via `MASQUE_QUIC_CERT` / `MASQUE_QUIC_KEY` env vars

### Building with QUIC

The Makefile checks for `~/dev/picoquic/build/libpicoquic-core.a`. If found,
compiles `quic_transport.c` and links picoquic + picotls. If not, NNG only.

```bash
# Build picoquic (one-time)
cd ~/dev/picoquic && mkdir build && cd build
cmake .. -DPICOQUIC_FETCH_PTLS=Y && make -j$(nproc)

# Build IPC library — QUIC auto-detected
cd masque/src/com && make all
```

Link note: picoquic-log and picoquic-core have circular dependencies.
Must use `--start-group`/`--end-group` to resolve.

## Wire Protocol

Wire format defined in `wire.h` — single source of truth for all opcodes.

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 1 | MSG_HELLO | app → masqued | Session start |
| 2 | MSG_REGISTER | app → masqued | Request blueprint |
| 10 | MSG_OK_GET_READY | masqued → app | Session acknowledged |
| 11 | MSG_OK_SURFACE | masqued → app | Face connected, URI |
| 20 | MSG_FACE_HELLO | face → masqued | Face registers |
| 21 | MSG_FACE_READY | face → masqued | Widget tree built |
| 22 | MSG_FACE_SIGNAL | app ↔ face | Signal (after handoff) |
| 23 | MSG_FACE_VAR | app ↔ face | Var update (after handoff) |
| 31 | MSG_NEW_SURFACE | masqued → face | Blueprint + style |
| 40 | MSG_RECONNECT | masqued → app | Swap facade URI |
| 64 | MSG_CMD_SWITCH_FACADE | admin → masqued | Request facade swap |

## Server API

```c
ipc_server_t *ipc_server_init(const char *path, int flags);
int           ipc_server_send(ipc_server_t *srv, int client_handle, const void *data, size_t len);
int           ipc_server_broadcast(ipc_server_t *srv, const void *data, size_t len);
int           ipc_server_get_event_fd(const ipc_server_t *srv);
ipc_event_t  *ipc_server_read_event(const ipc_server_t *srv);
int           ipc_server_get_peer_pid(ipc_server_t *srv, int client_handle, int *pid_out);
void          ipc_server_destroy(ipc_server_t *srv);
```

## Client API

```c
ipc_client_t *ipc_client_connect(const char *path);
int           ipc_client_send(ipc_client_t *cli, const void *data, size_t len);
int           ipc_client_get_event_fd(const ipc_client_t *cli);
ipc_event_t  *ipc_client_read_event(const ipc_client_t *cli);
void          ipc_client_destroy(ipc_client_t *cli);
```

## Testing

```bash
# NNG tests
make -C masque/src/com test_ipc && masque/src/com/test_ipc

# QUIC tests
make -C masque/tests/quic run
```

The QUIC test forks: parent = server, child = client. Client sends
"hello from client", server replies "hello from server".

## What's Next

| Task | Status |
|------|--------|
| Transport abstraction | ✅ |
| NNG adapter | ✅ |
| picoquic wrapper | ✅ |
| QUIC integration test | ✅ |
| Wire transport into masqued | ✅ |
| `quic_listen` config option | ✅ |
| PSK authentication | ✅ |
| Hot reload (var cache, MSG_RECONNECT) | ✅ |
| Remote facade test | ❌ |
| Connection migration | ❌ |

## IPC layer serendipities

The IPC layer is a message pipe. It doesn't parse messages, doesn't
know about the wire protocol, doesn't manage sessions. It just
delivers bytes reliably between two endpoints. This minimal
responsibility gives us things we didn't design for.

### Everything is a file descriptor

The server exposes an fd. The client exposes an fd. poll() works on
both. The event loop is trivial:

```c
int fd = ipc_server_get_event_fd(srv);
struct pollfd pfd = { .fd = fd, .events = POLLIN };
poll(&pfd, 1, timeout_ms);
```

This means any fd-producing thing can be integrated into the event
loop. Sockets, pipes, eventfd, inotify, timerfd, signalfd, device
files. If it has an fd, it can participate.

The QUIC transport uses a self-pipe: picoquic's callback writes a
byte to a pipe, the event loop polls the pipe's read end. Same
pattern. Same poll() call. The event loop doesn't know or care
which transport produced the fd.

### The self-pipe trick

NNG's recv thread writes to a pipe when a message arrives. The event
loop reads from the pipe. Writes are atomic (≤PIPE_BUF = 4096 bytes
on Linux). No locking needed on the read side.

```
NNG recv thread:  write(pipe_fd, &byte, 1)  → atomic, no lock
Event loop:       poll(pipe_fd) → read → dispatch  → no lock
```

This bridges NNG's threaded model into our single-threaded event
loop. The pipe is the synchronization primitive. One byte = one
event. The event loop wakes up, reads the byte, processes the event.

### Opaque client handles

Client connections are identified by integer handles. The IPC layer
assigns handles sequentially. The application uses handles to send
messages and identify clients.

```c
ipc_server_send(srv, client_handle, data, len);
```

The handle is an index into an internal map. O(1) lookup. No string
keys, no UUIDs, no connection objects to manage. Just an int.

This maps directly to our indexed array dispatch in the broker.
session_id → session array. surface_id → surface array. face_handle
→ face array. All O(1). All because the IPC layer gives us integers.

### SO_PEERCRED — kernel-enforced identity

On UDS, the kernel provides the connecting process's PID, UID, and
GID via SO_PEERCRED. No authentication handshake. No tokens. No
passwords. The kernel says "this connection is from PID 12345, UID
1000." That's it.

```c
ipc_server_get_peer_pid(srv, handle, &pid);
// pid = 12345, guaranteed by the kernel
```

This is how we compute app identity: read `/proc/{pid}/exe`, hash
it, get `name=hash[0:8]`. The kernel enforces this. The app can't
lie about its PID.

For remote transports (QUIC, SSH), identity comes from the auth
layer (certificates, keys). The IPC layer reports -1 for PID, and
the auth layer handles it. Different mechanism, same result.

### Binary framing by length

NNG frames messages by length. Each message is a self-contained blob
with a known size. No delimiters, no escaping, no partial reads.

```
NNG delivers: [4 bytes: length] [N bytes: message]
Application receives: complete message, every time
```

No message fragmentation. No reassembly. No "read more bytes to
complete the message." The IPC layer handles all of that. The
application gets complete messages or nothing.

This makes parsing trivial. Read the message. Parse from byte 0.
No buffering, no state machines, no edge cases.

### Broadcast is free

```c
ipc_server_broadcast(srv, data, len);
```

One call sends to all connected clients. The IPC layer handles the
fan-out. The application doesn't maintain a client list, doesn't
iterate, doesn't handle partial failures.

For the relay mesh, this is the foundation. The broker broadcasts
var updates to all connected facades. One call. The IPC layer does
the rest.

### Disconnect detection is immediate

When a client disconnects, poll() returns POLLHUP or POLLERR on the
server's event fd. The next `ipc_server_read_event()` returns
`IPC_EVENT_DISCONNECT` with the client handle.

No polling for liveness. No heartbeat. No timeout. The kernel
detects the disconnect (socket close, process exit, network drop)
and signals it through the fd.

This is how crash recovery works: the face process dies, the kernel
detects the socket close, the IPC layer delivers DISCONNECT, the
broker spawns a new face. All automatic, all immediate.

### The event model is simple

Three event types. That's the entire IPC API surface:

```c
IPC_EVENT_MSG       // message received
IPC_EVENT_CONNECT   // new client connected
IPC_EVENT_DISCONNECT // client disconnected
```

No partial messages. No flow control. No backpressure. No
multiplexing. No prioritization. Just: here's a message, here's a
connect, here's a disconnect.

The complexity lives in the wire protocol (which messages mean what)
and the transport layer (how bytes get from A to B). The IPC layer
is the thin middle. It's simple because it doesn't need to be
complex.

### Thread safety is built in

NNG handles internal locking. `ipc_server_send()` and
`ipc_client_send()` are thread-safe (NNG serializes concurrent
sends). The recv thread writes to a pipe (atomic). The event loop
reads from the pipe (single thread).

The IPC layer doesn't need our application-level locking. The
thread safety concerns in `libmasque-bind` are about the bind
library's mutable state, not the IPC layer.

### The IPC layer is replaceable

The IPC layer has 12 functions:

```
Server: init, send, broadcast, get_event_fd, read_event, get_peer_pid, destroy
Client: connect, send, get_event_fd, read_event, destroy
```

Implement these 12 functions for any transport, and the transport
works with everything. The transport abstraction in `transport.h`
is just these 12 functions as a vtable.

NNG implements them for UDS. picoquic implements them for QUIC.
SSH would implement them for SSH tunnels. WebSocket would implement
them for browser connections. Same 12 functions. Same everything.

### The wire protocol is invisible

The IPC layer carries opaque bytes. It doesn't know about message
types, surface IDs, opcodes, or payloads. The wire protocol is
invisible to it.

This means:
- **Change the wire protocol without touching the IPC layer**
- **Test the wire protocol with any transport**
- **Debug the wire protocol independently of transport**
- **Add new message types without IPC changes**

The IPC layer is a pipe. The wire protocol flows through it. They
don't know about each other. This separation is the foundation of
the entire architecture.
