# libmasque-bind.so — Plan

## Overview

App-facing shared library. Handles all MASQUED/FACE communication.
All protocol complexity lives here — app developers and language binding
writers get a clean, simple API.

## Design Principles

- **Complexity inside, simplicity outside.** App devs never see raw messages.
- **Callback-driven.** `on_signal()`, `on_var()` — app reacts to events.
- **Non-blocking.** `poll()` drives the event loop, fires callbacks.
- **Language-binding friendly.** C API maps cleanly to Python/Perl/etc.

## Files

```
src/bind/
├── bind.h             # Public API (MASQUE_API visibility)
├── bind_internal.h    # Struct internals, shared function declarations
├── bind.c             # Core: connect, session, callbacks, send, event loop
├── bind_recv.c        # Recv dispatch: recv_one, signal/var handlers, MSG_RECONNECT
├── bind_admin.c       # Admin commands: all CMD_* wrapper functions
├── _masque_bind.c     # Python C extension
├── Makefile
└── plan.md
```

## Why split?

bind.c was 978 lines with three distinct concerns. Splitting by concern:

| File | Lines | Concern |
|------|-------|---------|
| `bind.c` | ~370 | Core API: connect, session, callbacks, send, wrappers, event loop |
| `bind_recv.c` | ~250 | Message dispatch: recv_one, signal/var handlers, MSG_RECONNECT |
| `bind_admin.c` | ~210 | Admin commands: 17 CMD_* wrapper functions |

## Dependency graph

```
bind.c  ──→  bind_internal.h  (shared types + function decls)
bind_recv.c  ──→  bind_internal.h
bind_admin.c  ──→  bind_internal.h
```

Shared functions (non-static, declared in `bind_internal.h`):
- `bind_pack_u16`, `bind_unpack_u16`, `bind_unpack_u32` — wire encoding
- `bind_value_size`, `bind_pack_value` — value serialization
- `bind_build_msg`, `bind_append_str`, `bind_append_u8`, `bind_append_value` — msg builder
- `bind_send_to_face` — send to face connection
- `bind_var_cache_update`, `bind_var_cache_free`, `bind_var_cache_replay` — var cache
- `bind_recv_one` — message dispatch (recv)

## Var Cache

`masque_bind_send_var()` caches every var on send. On MSG_RECONNECT,
`bind_var_cache_replay()` replays all cached vars to the new facade.

```c
typedef struct {
    char    name[128];
    uint8_t type;
    uint8_t *val;
    uint16_t val_len;
} var_cache_entry_t;
```

Fixed-size array: `var_cache[128]`. Scalars only. ~10KB max.

## State Machine

```
CONNECTING → (HELLO sent) → WAITING_FACE → (REGISTER sent) → WAITING_READY
  → (OK_SURFACE received, auto-connect to FACE) → RUNNING
  → (FACE_CRASHED or disconnect) → DEAD
```

- `poll()` advances the state machine automatically
- Callbacks fire during `poll()` when messages arrive
- Auto-connect to FACE happens inside `recv_one()` when OK_SURFACE arrives

## Callback Dispatch

During `poll()`, when a message arrives:

1. **From MASQUED (conn):**
   - `MSG_OK_GET_READY` → store session_id, advance state
   - `MSG_OK_SURFACE` → store surface_id, auto-connect to FACE, advance state
   - `MSG_RECONNECT` → disconnect old face, connect new, replay var cache
   - `MSG_FACE_CRASHED` → call `on_face_crashed` callback, advance state
   - `MSG_ERROR` → log error, advance state

2. **From FACE (face_conn):**
   - Signal message → lookup in `signals[]` by name, call handler
   - Var message → lookup in `vars[]` by name, call handler; also call catchall

## Public API (bind.h)

```c
/* Connection */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);
int            masque_bind_fd(const masque_bind_t *b);

/* Session setup */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text);

/* Callbacks */
int masque_bind_on_signal(masque_bind_t *b, const char *name, masque_signal_fn fn, void *ud);
int masque_bind_on_var(masque_bind_t *b, const char *name, masque_var_fn fn, void *ud);
int masque_bind_on_var_all(masque_bind_t *b, masque_var_fn fn, void *ud);
int masque_bind_on_face_crashed(masque_bind_t *b, masque_face_crashed_fn fn, void *ud);

/* Send (after handoff) */
int masque_bind_send_signal(masque_bind_t *b, const char *name, uint8_t type, const void *val);
int masque_bind_send_var(masque_bind_t *b, const char *name, uint8_t type, const void *val);

/* Typed convenience wrappers */
int masque_bind_send_signal_string(masque_bind_t *b, const char *name, const char *val);
int masque_bind_send_var_string(masque_bind_t *b, const char *name, const char *val);
/* ... etc */

/* Event loop */
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
int masque_bind_drain(masque_bind_t *b);
```

## Wire Format

### App → FACE (after handoff)

| Type | Name | Payload |
|------|------|---------|
| 22 | FACE_SIGNAL | name_len, name, val_type, val |
| 23 | FACE_VAR | name_len, name, val_type, val |

### App → MASQUED

| Type | Name | Payload |
|------|------|---------|
| 1 | HELLO | name_len, name, flags |
| 2 | REGISTER | bp_len, bp |
| 4 | QUIT | (none) |

### MASQUED → App

| Type | Name | Payload |
|------|------|---------|
| 10 | OK_GET_READY | session_id |
| 11 | OK_SURFACE | surface_id, uri_len, uri |
| 40 | MSG_RECONNECT | uri_len, uri |
| 12 | ERROR | msg_len, msg |
| 13 | FACE_CRASHED | surface_id |

## Gotchas

- `build_msg()` writes `[msg_type][surface_id]` in the 3-byte header.
  `send_to_face()` must NOT duplicate surface_id in the payload.
- After handoff, app uses opcodes 22/23, NOT 33/34.
  33/34 are for the masqued→face command channel.
- `MSG_RECONNECT` is intercepted by `recv_one()` — the app never sees it.

## Error Codes

```c
#define MASQUE_BIND_ERR_CONN   -1
#define MASQUE_BIND_ERR_SEND   -2
#define MASQUE_BIND_ERR_RECV   -3
#define MASQUE_BIND_ERR_PROTO  -4
#define MASQUE_BIND_ERR_NOMEM  -5
```
