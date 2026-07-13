# IPC Server/Client Libraries — Implementation Plan

## Overview

Two minimal C99 libraries wrapping NNG's PAIR1 polyamorous mode over Unix Domain Sockets. Both sides are fully non-blocking via self-pipe event dispatch. Neither side ever blocks on NNG I/O in the consumer thread.

Single server socket. Single recv thread per socket. Simple.

## Files

All files in `masque/src/com/`. Internal implementation — not exported.

| File | Purpose |
|------|---------|
| `ipc.h` | Shared types: `ipc_event_t`, `ipc_event_type_t`, `ipc_event_free`, `ipc_err_str` |
| `ipc.c` | Shared function implementations |
| `ipc_server.h` | Server API — init, send, broadcast, get_event_fd, read_event, destroy |
| `ipc_server.c` | Server: pair1 poly, listener, recv thread, handle map, pipe notify, self-pipe |
| `ipc_client.h` | Client API — connect, send, get_event_fd, read_event, destroy |
| `ipc_client.c` | Client: pair1, dial, recv thread, self-pipe |
| `test_ipc.c` | Integration test: fork, server + client, epoll, send/recv/disconnect |
| `Makefile` | Build: libipc.a + test_ipc, NNG paths |

## Design Principles

- **No blocking in consumer thread.** Both server and client spawn a background recv thread. Consumer polls an event fd.
- **Symmetric architecture.** Server and client use the same self-pipe pattern.
- **Raw bytes only.** No framing, no serialization. Caller manages data format.
- **Single-purpose functions.** Each function does one thing.

## Design Decisions

### Topology
- **Server**: One `pair1` socket in polyamorous mode. Listens on `~/.masque/sock/<name>.sock`.
- **Clients**: Standard `pair1` sockets dialing into the server path.
- Client gets the path from Masqued. Library doesn't handle discovery.

### Error Handling
- Return negative `int` codes on error. Set `errno` where applicable.
- Provide `ipc_err_str(int err)` for human-readable error messages.

### Client Identity
- Server maintains a map: `nng_pipe_t` -> `int` handle (auto-assigned 1, 2, 3...).
- Consumer never sees raw pipe IDs. Client handles are stable integers.
- Client-side API is completely pipe-ID-unaware.

### Event Dispatch — Self-Pipe Trick (Both Sides)

**Server:**
- Background thread loops `nng_recvmsg`.
- On message: map pipe ID to handle, write event to pipe.
- On pipe-notify connect/disconnect: write control event to pipe.
- Consumer polls `ipc_server_get_event_fd()`.

**Client:**
- Background thread loops `nng_recvmsg`.
- On message: write event to pipe.
- On disconnect: write disconnect event to pipe.
- Consumer polls `ipc_client_get_event_fd()`.

Both sides use the same event struct and the same pipe mechanism.

## Server API

```c
typedef struct ipc_server ipc_server_t;

ipc_server_t *ipc_server_init(const char *path, int flags);
int ipc_server_send(ipc_server_t *srv, int client_handle, const void *data, size_t len);
int ipc_server_broadcast(ipc_server_t *srv, const void *data, size_t len);
int ipc_server_get_event_fd(const ipc_server_t *srv);
ipc_event_t *ipc_server_read_event(const ipc_server_t *srv);
void ipc_server_destroy(ipc_server_t *srv);
```

## Client API

```c
typedef struct ipc_client ipc_client_t;

ipc_client_t *ipc_client_connect(const char *path);
int ipc_client_send(ipc_client_t *cli, const void *data, size_t len);
int ipc_client_get_event_fd(const ipc_client_t *cli);
ipc_event_t *ipc_client_read_event(const ipc_client_t *cli);
void ipc_client_destroy(ipc_client_t *cli);
```

## Internal Architecture

### Symmetric Pattern

```
┌──────────────────────────────────────────────────────┐
│                   Consumer Thread                     │
│            (GUI / main event loop)                    │
│                                                       │
│  epoll_wait([server_event_fd, client_event_fd])       │
│  ↓                                                    │
│  server: ipc_server_read_event() → ipc_event_t*       │
│  client: ipc_client_read_event() → ipc_event_t*       │
│  ↓                                                    │
│  Handle events, send messages via API                  │
└───────────────┬──────────────────────┬───────────────┘
                │ self-pipe            │ self-pipe
┌───────────────┴──────────┐ ┌────────┴───────────────┐
│    Server Recv Thread     │ │    Client Recv Thread   │
│                           │ │                         │
│  nng_recvmsg loop:        │ │  nng_recvmsg loop:      │
│    map pipe → handle      │ │    just forward data    │
│    write event to pipe    │ │    write event to pipe  │
│                           │ │                         │
│  Pipe Notify:             │ │  On disconnect:         │
│    on_connect → map       │ │    write DISCONNECT     │
│    on_disconnect → unmap  │ │    event to pipe        │
└───────────────────────────┘ └─────────────────────────┘
```

### Handle Map (Server Only)

- `nng_pipe_t pipes[MAX_CLIENTS]` and `int handles[MAX_CLIENTS]`.
- `MAX_CLIENTS` = 64 (compile-time, overridable).
- Linear scan — acceptable at 64 max.
- Handles are 1-based (0 = invalid).
- Freed on disconnect, reused.
- Protected by `nng_mtx` (pipe-notify callbacks run on NNG's internal thread, not the recv thread).

### Client Recv Thread

1. `ipc_client_connect()` creates socket, dials, starts recv thread.
2. Thread loops `nng_recvmsg(cli->sock, &msg, 0)`.
3. On message: allocate event, write to event pipe.
4. On error/disconnect: write IPC_EVENT_DISCONNECT, thread exits.
5. `ipc_client_destroy()` closes socket, thread exits, joins.

## NNG Quirks Discovered During Implementation

### 1. `nng_listen` fails with IPC + pair1 poly

`nng_listen()` returns `NNG_ENOTSUP` when used with IPC transport on a polyamorous pair1 socket. Inproc works fine. The workaround is to use `nng_listener_create()` + `nng_listener_start()` instead.

```c
// BROKEN:
nng_listen(sock, "ipc:///home/masque/dev/Masque/sock/foo.sock", NULL, 0);  // returns NNG_ENOTSUP

// WORKS:
nng_listener listener;
nng_listener_create(&listener, sock, "ipc:///home/masque/dev/Masque/sock/foo.sock");
nng_listener_start(listener, 0);
```

### 2. `nng_listener_create` requires full URL, `nng_listen` auto-prepends `ipc://`

- `nng_listen(sock, "/home/masque/dev/Masque/sock/foo.sock", ...)` — auto-prepends `ipc://`, works
- `nng_listener_create(&l, sock, "/home/masque/dev/Masque/sock/foo.sock")` — fails, needs `"ipc:///home/masque/dev/Masque/sock/foo.sock"`

The library constructs the full URL internally from the bare path.

### 3. NNG v2 requires `nng_init(NULL)` before any socket operations

Without it, the first socket operation crashes with a floating-point exception. The library calls `nng_init(NULL)` once (guarded by a static flag) on first `ipc_server_init` or `ipc_client_connect`.

### 4. Client uses `nng_recvmsg` not `nng_recv`

Both server and client use `nng_recvmsg` in their recv threads, not `nng_recv`. This gives us `nng_msg` objects which are needed for pipe ID extraction on the server side. The client doesn't need pipe IDs but uses the same API for consistency.

### 5. `pair1` poly mode is deprecated

NNG source comments state: "THIS FEATURE IS DEPRECATED. We discourage use in new applications." It works, but be aware of this for future NNG versions.

### 6. SIGPIPE handling

Both `ipc_server_init` and `ipc_client_connect` call `signal(SIGPIPE, SIG_IGN)` at entry. This prevents the process from being killed when writing to a closed peer. NNG returns `NNG_ECONNRESET` instead.

## Trap Mitigations

| Trap | Action |
|------|--------|
| SIGPIPE | `signal(SIGPIPE, SIG_IGN)` at init |
| Stale socket files | `unlink(path)` before listener create |
| Path length (108 bytes) | Not validated yet — `~/.masque/sock/` is short enough |
| `nng_listen` + IPC + poly | Use `nng_listener_create` + `nng_listener_start` |
| NNG v2 init | `nng_init(NULL)` called once on first use |
| Handle map thread safety | `nng_mtx` protects pipe-notify callbacks vs recv thread |

## Build

```bash
# Build NNG from source (once)
cd /home/masque/dev/nng && mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release && make -j$(nproc)

# Build IPC library + test
cd masque/src/com
make all

# Run test
LD_LIBRARY_PATH=/home/masque/dev/nng/build ./test_ipc
```

## Verification Results

| Test | Status |
|------|--------|
| Clean compile (`-Wall -Wextra -pedantic`) | Pass — zero warnings |
| Client connect + send + recv reply | Pass |
| Server receive + targeted reply | Pass |
| Epoll integration (self-pipe fd) | Pass |
| Stale socket cleanup (unlink before bind) | Pass |
| Multi-client | Not yet tested |
| Broadcast | Not yet tested |
| Disconnect event | Not yet tested |
| Destroy/cleanup | Not yet tested |

## Transport Abstraction

The IPC layer now supports multiple transports via a clean abstraction:

```
URI scheme → transport ops → implementation
  "unix://" → nng_server_ops / nng_client_ops → ipc_server.c / ipc_client.c
  "quic://" → quic_server_ops / quic_client_ops → quic_transport.c (picoquic)
```

### Files

| File | Purpose |
|------|---------|
| `transport.h` | Transport interface: `masque_server_ops_t`, `masque_client_ops_t` |
| `transport.c` | URI scheme resolution, transport selection |
| `nng_transport.h/c` | NNG adapter wrapping existing ipc_server/ipc_client |
| `quic_transport.h/c` | picoquic wrapper (requires HAVE_QUIC=1) |

### How It Works

1. Caller passes URI (e.g., `quic://host:port`) to transport API
2. `transport_scheme()` extracts "quic" from URI
3. `transport_server_ops()` returns `quic_server_ops`
4. Transport ops dispatch to picoquic wrapper
5. Same wire protocol over both transports

### QUIC Transport Architecture

```
┌─────────────────────────────────────────────────────────┐
│                    Consumer Thread                        │
│              (masqued / main event loop)                  │
│                                                          │
│  epoll_wait([server_event_fd, client_event_fd])          │
│  ↓                                                       │
│  server: quic_server_read_event() → ipc_event_t*         │
│  client: quic_client_read_event() → ipc_event_t*         │
│  ↓                                                       │
│  Handle events, send messages via quic_server_send()     │
└───────────────┬─────────────────────────┬────────────────┘
                │ self-pipe               │ self-pipe
┌───────────────┴───────────────┐ ┌──────┴─────────────────┐
│    Server Packet Loop Thread  │ │  Client Packet Loop    │
│                               │ │                        │
│  picoquic_packet_loop():      │ │  picoquic_packet_loop: │
│    → server_stream_callback   │ │    → client_callback   │
│    → event_write(pipe, ...)   │ │    → event_write(...)  │
│                               │ │                        │
│  Handle map: cnx → handle     │ │  Single connection     │
└───────────────────────────────┘ └────────────────────────┘
```

### Building with QUIC

picoquic is optional. The Makefile auto-detects if it's built:

```bash
# Build picoquic first (one-time)
cd ~/dev/picoquic
mkdir -p build && cd build
cmake .. -DPICOQUIC_FETCH_PTLS=Y
make -j$(nproc)

# Then build IPC library — QUIC support auto-detected
cd masque/src/com
make all
```

If picoquic isn't built, only NNG compiles. No errors, no warnings.

## Next Steps

1. Multi-client test (3 clients simultaneously)
2. Broadcast test (server sends to all)
3. Disconnect event handling test
4. Clean destroy/cleanup test
5. Path length validation
6. Remove `fprintf` debug output from server (already cleaned)
7. **QUIC**: Test local QUIC connection (quic://localhost:4433)
8. **QUIC**: Test remote QUIC connection (quic://host:4433)
