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
