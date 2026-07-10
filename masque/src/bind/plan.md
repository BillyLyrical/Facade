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
├── bind.h             # Public API
├── bind_internal.h    # Struct internals, dispatch
├── bind.c             # Implementation
├── _masque_bind.c     # Python C extension
├── Makefile
└── plan.md
```

## Public API (bind.h)

```c
/* --- Connection --- */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);
int            masque_bind_fd(const masque_bind_t *b);

/* --- Session setup --- */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text);

/* --- Callbacks --- */
typedef void (*masque_signal_fn)(masque_bind_t *b, const char *name,
                                 uint8_t type, const void *val,
                                 uint16_t val_len, void *ud);
typedef void (*masque_var_fn)(masque_bind_t *b, const char *name,
                              uint8_t type, const void *val,
                              uint16_t val_len, void *ud);
typedef void (*masque_face_crashed_fn)(masque_bind_t *b, void *ud);

int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud);
int masque_bind_on_var(masque_bind_t *b, const char *name,
                       masque_var_fn fn, void *ud);
int masque_bind_on_var_all(masque_bind_t *b, masque_var_fn fn, void *ud);
int masque_bind_on_face_crashed(masque_bind_t *b,
                                masque_face_crashed_fn fn, void *ud);

/* --- Send (after handoff, direct to FACE) --- */
int masque_bind_send_signal(masque_bind_t *b, const char *name,
                            uint8_t type, const void *val);
int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val);

/* Typed convenience wrappers */
int masque_bind_send_signal_string(masque_bind_t *b, const char *name, const char *val);
int masque_bind_send_signal_int(masque_bind_t *b, const char *name, int32_t val);
int masque_bind_send_signal_float(masque_bind_t *b, const char *name, double val);
int masque_bind_send_signal_none(masque_bind_t *b, const char *name);

int masque_bind_send_var_string(masque_bind_t *b, const char *name, const char *val);
int masque_bind_send_var_int(masque_bind_t *b, const char *name, int32_t val);
int masque_bind_send_var_float(masque_bind_t *b, const char *name, double val);
int masque_bind_send_var_bool(masque_bind_t *b, const char *name, int val);

/* --- Event loop --- */
int masque_bind_poll(masque_bind_t *b, int timeout_ms);

/* --- Error --- */
const char *masque_bind_error_string(int err);
```

## Struct Internals (bind_internal.h)

```c
#define BIND_MAX_SIGNALS 64
#define BIND_MAX_VARS    64

typedef struct {
    char name[64];
    masque_signal_fn fn;
    void *ud;
} bind_signal_entry_t;

typedef struct {
    char name[64];
    masque_var_fn fn;
    void *ud;
    int is_catchall;   /* 1 = on_var_all, matches any name */
} bind_var_entry_t;

struct masque_bind {
    /* IPC connections */
    ipc_client_t *conn;         /* MASQUED BIND socket */
    ipc_client_t *face_conn;    /* FACE direct connection (after handoff) */

    /* Session state */
    uint32_t session_id;
    uint16_t surface_id;
    int      state;             /* CONNECTING, WAITING_FACE, WAITING_READY, RUNNING */

    /* Callbacks */
    bind_signal_entry_t signals[BIND_MAX_SIGNALS];
    int signal_count;

    bind_var_entry_t vars[BIND_MAX_VARS];
    int var_count;

    masque_face_crashed_fn on_face_crashed;
    void *face_crashed_ud;
};
```

## State Machine

```
CONNECTING → (HELLO sent) → WAITING_FACE → (REGISTER sent) → WAITING_READY
  → (OK_SURFACE received, auto-connect to FACE) → RUNNING
  → (FACE_CRASHED or disconnect) → DEAD
```

- `poll()` advances the state machine automatically
- Callbacks fire during `poll()` when messages arrive
- Auto-connect to FACE happens inside `recv()` when OK_SURFACE arrives

## Callback Dispatch

During `poll()`, when a message arrives:

1. **From MASQUED (conn):**
   - `MSG_OK_GET_READY` → store session_id, advance state
   - `MSG_OK_SURFACE` → store surface_id, auto-connect to FACE, advance state
   - `MSG_FACE_CRASHED` → call `on_face_crashed` callback, advance state
   - `MSG_ERROR` → log error, advance state

2. **From FACE (face_conn):**
   - Signal message → lookup in `signals[]` by name, call handler
   - Var message → lookup in `vars[]` by name, call handler; also call catchall

## Pack/Unpack Helpers

Same as masqued — pack_u16, pack_u32, unpack_u16, unpack_u32.
Value packing: pack_value() handles TAG_STRING, TAG_INT, TAG_FLOAT, TAG_BOOL.

## Usage Example

```c
#include "bind.h"

static void on_clicked(masque_bind_t *b, const char *name,
                        uint8_t type, const void *val,
                        uint16_t val_len, void *ud) {
    int *count = (int *)ud;
    (*count)++;
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", *count);
    masque_bind_send_var_string(b, "count", buf);
}

static void on_count_var(masque_bind_t *b, const char *name,
                          uint8_t type, const void *val,
                          uint16_t val_len, void *ud) {
    printf("count changed to: %.*s\n", val_len, (const char *)val);
}

int main(void) {
    masque_bind_t *b = masque_bind_connect("unix:///tmp/masqued.sock");
    masque_bind_hello(b, "myapp", 0);
    masque_bind_register(b, "main.masque");

    int count = 0;
    masque_bind_on_signal(b, "clicked", on_clicked, &count);
    masque_bind_on_var(b, "count", on_count_var, NULL);

    while (running)
        masque_bind_poll(b, 16);  /* ~60fps */

    masque_bind_disconnect(b);
    return 0;
}
```

## Message Format

### App → FACE (via face_conn, after handoff)

| Type | Name | Payload |
|------|------|---------|
| 22 | FACE_SIGNAL | name_len, name, val_type, val |
| 23 | FACE_VAR | name_len, name, val_type, val |

**CRITICAL: `build_msg()` already writes `[msg_type(1)][surface_id(2)]` as the 3-byte header.
`send_to_face()` must NOT include surface_id in the extra payload — the header already carries it.
Including it twice causes the face to read the duplicate surface_id as the name_len, producing an empty var name and silent failure.**

### App → MASQUED (via conn)

| Type | Name | Payload |
|------|------|---------|
| 1 | HELLO | name_len, name, flags |
| 2 | REGISTER | bp_len, bp |
| 4 | QUIT | (none) |

### MASQUED → App (via conn)

| Type | Name | Payload |
|------|------|---------|
| 10 | OK_GET_READY | session_id |
| 11 | OK_SURFACE | surface_id, uri_len, uri |
| 12 | ERROR | msg_len, msg |
| 13 | FACE_CRASHED | surface_id |

### FACE → App (via face_conn, after handoff)

| Type | Name | Payload |
|------|------|---------|
| 22 | FACE_SIGNAL | name_len, name, val_type, val |
| 23 | FACE_VAR | name_len, name, val_type, val |

**Note: After handoff, signals/vars go directly between app and face.
The payload starts at the name — no surface_id in the payload (it's in the 3-byte header).**

## Gotchas

### Duplicate surface_id in send_to_face
`build_msg()` puts `[msg_type][surface_id]` in the 3-byte header. `send_to_face()` must NOT
also put surface_id in the extra payload. The face's `dispatch_app()` strips the 3-byte header
before reading the payload, so duplicate surface_id causes the name_len field to be wrong.

### MSG_FACE_VAR vs MSG_FACE_VAR_SET
After handoff, the app talks directly to the face's app server. The correct opcodes for
the app channel are `MSG_FACE_SIGNAL` (22) and `MSG_FACE_VAR` (23), NOT `MSG_FACE_SIGNAL_SEND`
(34) and `MSG_FACE_VAR_SET` (33). The latter are for the masqued→face command channel.

## Error Codes

```c
#define MASQUE_BIND_ERR_CONN   -1
#define MASQUE_BIND_ERR_SEND   -2
#define MASQUE_BIND_ERR_RECV   -3
#define MASQUE_BIND_ERR_PROTO  -4
#define MASQUE_BIND_ERR_NOMEM  -5
```

## Implementation Order

1. bind_internal.h — struct, constants
2. bind.h — public API
3. bind.c — connection, session setup, callbacks, poll, send, recv
4. _masque_bind.c — Python C extension (CPython)
5. Makefile — build libmasque-bind.so + Python extension
