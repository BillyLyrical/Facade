# IPC Transport Layer

## Overview

The `com/` directory implements Facade's transport layer — the pipe between
apps, facaded, and faces. Two transports:

- **NNG** (`unix://`): Local UDS, fast, same-machine IPC
- **picoquic** (`quic://`): Remote QUIC, encrypted, cross-network IPC

Both carry the same wire protocol: `[cmd:u8][session:u16][surface:u8][payload...]` (4 bytes).

## Files

| File | Purpose |
|------|---------|
| `ipc.h` | Shared types: `ipc_event_t`, `ipc_event_type_t` |
| `ipc.c` | `ipc_event_free`, `ipc_err_str` |
| `ipc_server.h/c` | NNG server: pair1 poly, listener, handle map |
| `ipc_client.h/c` | NNG client: pair1, dial |
| `transport.h` | Transport abstraction interface |
| `nng_transport.h/c` | NNG adapter |
| `quic_transport.h/c` | picoquic wrapper |
| `wire.h` | All opcodes — single source of truth |

Logging is **not** here — it is `libfacade-log.so` in [`../log/`](../log/plan.md).

## Design Principles

- **No blocking in consumer thread.** Self-pipe event dispatch.
- **Symmetric architecture.** Server and client use the same pattern.
- **Raw bytes only.** No framing, no serialization in IPC layer.
- **Transport-agnostic.** Pass a URI, get the right transport.

## Architecture

```
Consumer Thread (facaded event loop)
  epoll_wait([server_event_fd, client_event_fd])
  ↓
  server: server_read_event() → ipc_event_t*
  client: client_read_event() → ipc_event_t*
  ↓
  Handle events, send via server_send()
          │ self-pipe            │ self-pipe
  NNG recv thread          QUIC packet loop
  nng_recvmsg loop         picoquic_packet_loop
  map pipe → handle        callback → event_write
```

## Server API

```c
ipc_server_t *ipc_server_init(const char *path, int flags);
int           ipc_server_send(ipc_server_t *srv, int handle, const void *data, size_t len);
int           ipc_server_broadcast(ipc_server_t *srv, const void *data, size_t len);
int           ipc_server_get_event_fd(const ipc_server_t *srv);
ipc_event_t  *ipc_server_read_event(const ipc_server_t *srv);
int           ipc_server_get_peer_pid(ipc_server_t *srv, int handle, int *pid_out);
void          ipc_server_destroy(ipc_server_t *srv);
```

`ipc_server_init` unlinks a stale unix path before bind. `ipc_server_destroy`
unlinks again (tidy-up — binder owns the file). Socket home policy P1–P6:
paths live under `$FACADE_HOME/sock/` — see `facade/doc/install.md`.

## Client API

```c
ipc_client_t *ipc_client_connect(const char *path);
int           ipc_client_send(ipc_client_t *cli, const void *data, size_t len);
int           ipc_client_get_event_fd(const ipc_client_t *cli);
ipc_event_t  *ipc_client_read_event(const ipc_client_t *cli);
void          ipc_client_destroy(ipc_client_t *cli);
```

## Wire Protocol

All opcodes defined in `wire.h` — single source of truth. See wire.h for
documented comments on every opcode.

## NNG Quirks

1. `nng_listen()` fails with IPC + pair1 poly → use `nng_listener_create()` + `nng_listener_start()`
2. `nng_listener_create` needs full URL (`ipc:///path`), not bare path
3. NNG v2 requires `nng_init(NULL)` before any socket ops
4. `pair1` poly mode is deprecated (still works)
5. SIGPIPE: `signal(SIGPIPE, SIG_IGN)` at init

## IPC Layer Serendipities

- **Everything is a file descriptor** — poll() works on both server and client fds
- **Self-pipe trick** — bridges NNG's threaded model into single-threaded event loop
- **Opaque client handles** — integer IDs, O(1) lookup, maps to indexed arrays
- **SO_PEERCRED** — kernel-enforced identity, no auth handshake needed
- **Binary framing** — NNG delivers complete messages, no partial reads
- **Broadcast is free** — one call sends to all connected clients
- **Disconnect is immediate** — kernel detects socket close, delivers DISCONNECT event
- **Thread safety built in** — NNG handles locking for send operations
- **Replaceable** — 12 functions implement any transport (NNG, QUIC, SSH, WebSocket)
- **Wire protocol invisible** — IPC layer carries opaque bytes, doesn't know about opcodes
