# libmasque-bind.so — App Library

## Overview

App-facing shared library. Handles all MASQUED/FACE communication.
All protocol complexity lives here — app developers get a clean API.

## Design Principles

- **Complexity inside, simplicity outside.** App devs never see raw messages.
- **Callback-driven.** on_signal, on_var — app reacts to events.
- **Non-blocking.** poll/drain drives the event loop.
- **Multi-surface.** Tracks multiple surfaces with per-surface var cache.
- **Thread-safe.** send_lock + recv_lock. Callbacks can safely send.

## Files

```
bind/
├── bind.h             # Public API (MASQUE_API visibility)
├── bind_internal.h    # Struct internals, bind_surface_t, shared functions
├── bind.c             # Core: connect, session, multi-surface, callbacks, send, event loop
├── bind_recv.c        # Recv dispatch: MSG_RECONNECT, per-surface routing
├── bind_admin.c       # Admin commands: all CMD_* wrappers
└── plan.md
```

## Multi-Surface Tracking

```c
struct masque_bind {
    ipc_client_t *conn;
    uint32_t session_id;
    bind_state_t state;

    pthread_mutex_t send_lock;  /* protects all IPC send */
    pthread_mutex_t recv_lock;  /* protects poll/dispatch/registration */

    /* Per-surface tracking */
    bind_surface_t surfaces[BIND_MAX_SURFACES];
    int surface_count;
    int active_surface_idx;
};
```

Each surface has its own face_conn and var cache.

## Thread Safety

Two locks, strict ordering:

```
recv_lock → send_lock (never reversed)
```

| Lock | Protects |
|------|----------|
| send_lock | All `ipc_client_send()` calls, surface array mutations |
| recv_lock | poll/dispatch, callback registration, state changes |

Callbacks can safely call send: recv held → callback → send acquires send_lock.

## Var Cache

Per-surface. On MSG_RECONNECT, only that surface's cache is replayed.

```c
typedef struct {
    uint16_t surface_id;
    ipc_client_t *face_conn;
    var_cache_entry_t var_cache[128];
    int var_cache_count;
} bind_surface_t;
```

## State Machine

```
CONNECTING → (HELLO) → WAITING_FACE → (REGISTER) → WAITING_READY
  → (OK_SURFACE, auto-connect to FACE) → RUNNING
  → (FACE_CRASHED or disconnect) → DEAD
```

## Public API

```c
/* Connection */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);

/* Session setup — repeatable */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text);

/* Surface management */
int      masque_bind_close_surface(masque_bind_t *b, uint16_t surface_id);
int      masque_bind_set_surface(masque_bind_t *b, uint16_t surface_id);
uint32_t masque_bind_surface_count(const masque_bind_t *b);
uint16_t masque_bind_surface_at(const masque_bind_t *b, int index);

/* Callbacks — receive surface_id */
int masque_bind_on_signal(masque_bind_t *b, const char *name, masque_signal_fn fn, void *ud);
int masque_bind_on_var(masque_bind_t *b, const char *name, masque_var_fn fn, void *ud);

/* Send — active surface or explicit */
int masque_bind_send_var(masque_bind_t *b, const char *name, uint8_t type, const void *val);
int masque_bind_send_var_to(masque_bind_t *b, uint16_t surface_id, ...);

/* Event loop */
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
int masque_bind_drain(masque_bind_t *b);
```

## Callback Signatures

```c
typedef void (*masque_signal_fn)(masque_bind_t *b, uint16_t surface_id,
                                 const char *name, uint8_t type,
                                 const void *val, uint16_t val_len, void *ud);
typedef void (*masque_var_fn)(masque_bind_t *b, uint16_t surface_id,
                              const char *name, uint8_t type,
                              const void *val, uint16_t val_len, void *ud);
```

## Gotchas

- `build_msg()` writes `[msg_type][surface_id]` in the 3-byte header.
- After handoff, app uses opcodes 22/23, NOT 33/34.
- MSG_RECONNECT is intercepted by recv_one() — app never sees it.
- Admin commands use `send_lock` (go through BIND socket, not FACE).
