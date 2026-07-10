# libmasque-face.so — Plan

## Overview

Facade-facing shared library. Handles MASQUED communication.
All protocol complexity lives here — 3rd party facade devs get a clean,
callback-driven API.

Mirrors libmasque-bind.so in philosophy: complexity inside, simplicity outside.

## What's Different From Old Face

Old face had functions that are no longer needed:
- `masque_face_connect(broker_uri)` — MASQUED spawns face, face connects to FACE socket
- `masque_face_wrap_conn()` / `masque_face_set_conn()` — not needed
- `masque_face_wait_handoff()` — MASQUED handles handoff
- `masque_face_conn()` — raw connection hidden
- `masque_face_create_surface()` — MASQUED-initiated only (NEW_SURFACE)
- `masque_face_add_surface()` — handled internally by drain()
- `masque_face_destroy_surface()` — handled internally by CLOSE_SURFACE
- `masque_face_flush()` — var queue removed, updates dispatched immediately
- `masque_face_send_tree()` — face doesn't send trees, only receives them
- Per-surface callback registration — replaced by global callbacks (surface_id in every callback)

## Design Principles

- **Complexity inside, simplicity outside.** Facade devs never see raw messages.
- **Callback-driven.** on_widget, on_prop, on_bind, on_var, on_signal — facade reacts.
- **Non-blocking.** poll/drain drives the event loop.
- **Surface multiplexer.** One connection, N in-process surfaces, O(1) routing by surface_id.
- **Language-binding friendly.** C API maps cleanly to Perl/Python/etc.

## Also: Add drain() to libmasque-bind.so

Bind needs the same drain() pattern. Currently bind only has poll().
Add `masque_bind_drain()` that processes all available messages:

```c
/* bind.c — drain both MASQUED and FACE channels */
int masque_bind_drain(masque_bind_t *b) {
    int count = 0;
    int more = 1;
    while (more) {
        more = 0;
        /* Drain MASQUED */
        while (poll(ipc_client_get_event_fd(b->conn), 0) > 0) {
            recv_one(b, b->conn);
            count++;
            more = 1;
        }
        /* Drain FACE (after handoff) */
        if (b->face_conn) {
            while (poll(ipc_client_get_event_fd(b->face_conn), 0) > 0) {
                recv_one(b, b->face_conn);
                count++;
                more = 1;
            }
        }
    }
    return count;
}
```

## Files

```
src/face/
├── face.h             # Public API
├── face_internal.h    # Struct internals, surface hash, binding table
├── face.c             # Core: connect, poll, drain, surface management, send
├── face_cmd.c         # MASQUED channel: recv commands, dispatch to surfaces
├── face_data.c        # App channel: accept apps, recv signals/vars from apps
├── face_tree.c        # Widget tree parser (binary → callbacks)
├── Makefile
└── plan.md
```

### face_cmd.c — MASQUED channel

Handles messages from MASQUED (FACE socket):
- MSG_NEW_SURFACE → create surface, parse widget tree
- MSG_CLOSE_SURFACE → mark surface inactive
- MSG_FACE_VAR_SET → lookup binding, fire on_var callback
- MSG_FACE_SIGNAL → fire on_signal callback
- FACE_HELLO/FACE_READY lifecycle

### face_data.c — App channel

Handles messages from apps (app_srv):
- IPC_EVENT_CONNECT → new app connected
- IPC_EVENT_MSG from app → dispatch signal/var to callbacks
- Send signals/vars to app via app_srv

### face.c — Glue

- `masque_face_connect()` / `masque_face_disconnect()`
- `masque_face_poll()` — monitors both fds
- `masque_face_drain()` — calls drain_cmd() + drain_data()
- Surface management (hash, lookup, active)
- Binding table management
- Send functions (send_var, send_signal)

## Public API (face.h)

```c
/* --- Connection --- */
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void                masque_face_disconnect(masque_face_conn_t *f);
int                 masque_face_fd(const masque_face_conn_t *f);

/* --- Lifecycle --- */
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_close(masque_face_conn_t *f, uint16_t surface_id);

/* --- Capabilities (set once at startup) --- */
int masque_face_set_capabilities(masque_face_conn_t *f,
                                  const uint32_t *widgets, uint32_t widget_count,
                                  const uint32_t *props, uint32_t prop_count);

/* --- Surface info --- */
void *masque_face_surface_data(const masque_face_conn_t *f, uint16_t surface_id);
int   masque_face_surface_active(const masque_face_conn_t *f, uint16_t surface_id);

/* --- Callbacks (global — surface_id tells you which surface) --- */
typedef void (*face_widget_fn)(uint16_t surface_id, int32_t widget_type,
                               uint32_t node_id, void *ud);
typedef void (*face_prop_fn)(uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t type,
                             const void *val, uint16_t val_len, void *ud);
typedef void (*face_bind_fn)(uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t bind_type,
                             const char *var_name, void *ud);
typedef void (*face_done_fn)(uint16_t surface_id, void *ud);
typedef void (*face_var_fn)(uint16_t surface_id, uint32_t node_id,
                            int32_t prop_key, uint8_t type,
                            const void *val, uint16_t val_len, void *ud);
typedef void (*face_signal_fn)(uint16_t surface_id, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*face_log_fn)(int level, const char *msg, void *ud);

int masque_face_on_widget(masque_face_conn_t *f, face_widget_fn fn, void *ud);
int masque_face_on_prop(masque_face_conn_t *f, face_prop_fn fn, void *ud);
int masque_face_on_bind(masque_face_conn_t *f, face_bind_fn fn, void *ud);
int masque_face_on_done(masque_face_conn_t *f, face_done_fn fn, void *ud);
int masque_face_on_var(masque_face_conn_t *f, face_var_fn fn, void *ud);
int masque_face_on_signal(masque_face_conn_t *f, face_signal_fn fn, void *ud);
int masque_face_set_log(masque_face_conn_t *f, face_log_fn fn, void *ud);

/* --- Send to app (via MASQUED) --- */
int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val);
int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

/* Typed convenience wrappers */
int masque_face_send_var_string(masque_face_conn_t *f, uint16_t surface_id,
                                const char *name, const char *val);
int masque_face_send_var_int(masque_face_conn_t *f, uint16_t surface_id,
                             const char *name, int32_t val);
int masque_face_send_var_float(masque_face_conn_t *f, uint16_t surface_id,
                               const char *name, double val);
int masque_face_send_var_bool(masque_face_conn_t *f, uint16_t surface_id,
                              const char *name, int val);
int masque_face_send_signal_string(masque_face_conn_t *f, uint16_t surface_id,
                                   const char *name, const char *val);
int masque_face_send_signal_int(masque_face_conn_t *f, uint16_t surface_id,
                                const char *name, int32_t val);
int masque_face_send_signal_none(masque_face_conn_t *f, uint16_t surface_id,
                                 const char *name);

/* --- App connections (after handoff) --- */
int masque_face_accept_app(masque_face_conn_t *f);
int masque_face_app_fd(masque_face_conn_t *f);

/* --- Event loop --- */
int masque_face_poll(masque_face_conn_t *f, int timeout_ms);
int masque_face_drain(masque_face_conn_t *f);

/* --- Binding introspection --- */
typedef struct face_binding face_binding_t;
uint32_t        face_binding_count(const masque_face_conn_t *f, uint16_t surface_id);
face_binding_t *face_binding_at(const masque_face_conn_t *f, uint16_t surface_id, uint32_t idx);
const char     *face_binding_var_name(const face_binding_t *b);
uint32_t        face_binding_node_id(const face_binding_t *b);
int32_t         face_binding_prop_key(const face_binding_t *b);
uint8_t         face_binding_val_type(const face_binding_t *b);
int             face_binding_has_default(const face_binding_t *b);
const void     *face_binding_default(const face_binding_t *b);

/* --- Error --- */
#define MASQUE_FACE_ERR_CONN   -1
#define MASQUE_FACE_ERR_SEND   -2
#define MASQUE_FACE_ERR_RECV   -3
#define MASQUE_FACE_ERR_PROTO  -4
#define MASQUE_FACE_ERR_NOMEM  -5
#define MASQUE_FACE_ERR_TREE   -6

const char *masque_face_error_string(int err);
```

## Struct Internals (face_internal.h)

```c
#define FACE_MAX_SURFACES 64
#define FACE_MAX_BINDINGS 256
#define FACE_VAR_HASH_SIZE 128
#define FACE_SURFACE_HASH_SIZE 64

/* Binding: tracks Var[ bind("name") ] on a widget */
typedef struct face_binding {
    char     var_name[64];
    uint32_t node_id;
    int32_t  prop_key;
    uint8_t  val_type;
    int      has_default;
    union { int64_t i; double f; uint8_t b; } default_val;
    char     default_str[64];
} face_binding_t;

/* Per-surface state */
typedef struct face_surface {
    uint16_t surface_id;
    void    *user_data;
    int      active;

    /* Binding table */
    face_binding_t bindings[FACE_MAX_BINDINGS];
    uint32_t binding_count;
    uint32_t var_hash_head[FACE_VAR_HASH_SIZE];
    uint32_t var_hash_next[FACE_MAX_BINDINGS];

    uint32_t next_node_id;
    struct face_surface *hash_next;
} face_surface_t;

/* Face connection */
struct masque_face_client {
    ipc_client_t *conn;         /* MASQUED FACE socket */
    ipc_server_t *app_srv;      /* accepts app connections */
    uint32_t      session_id;
    char         *listen_uri;

    /* Capabilities */
    uint32_t *cap_widgets;
    uint32_t  cap_widget_count;
    uint32_t *cap_props;
    uint32_t  cap_prop_count;

    /* Surfaces */
    face_surface_t surfaces[FACE_MAX_SURFACES];
    uint32_t surface_count;
    face_surface_t *surface_hash[FACE_SURFACE_HASH_SIZE];

    /* Global callbacks */
    face_widget_fn on_widget;   void *widget_ud;
    face_prop_fn   on_prop;     void *prop_ud;
    face_bind_fn   on_bind;     void *bind_ud;
    face_done_fn   on_done;     void *done_ud;
    face_var_fn    on_var;      void *var_ud;
    face_signal_fn on_signal;   void *signal_ud;
    face_log_fn    on_log;      void *log_ud;
};
```

## Event Loop — No Deadlocks, Stalls, or Spins

All I/O is non-blocking via IPC library's self-pipe trick.

### poll()

Monitors BOTH MASQUED and app connections. Timeout prevents infinite block:

```c
int masque_face_poll(masque_face_conn_t *f, int timeout_ms) {
    struct pollfd fds[2];
    fds[0].fd = ipc_client_get_event_fd(f->conn);      // MASQUED
    fds[0].events = POLLIN;
    fds[1].fd = ipc_server_get_event_fd(f->app_srv);    // Apps
    fds[1].events = POLLIN;
    return poll(fds, 2, timeout_ms);
}
```

### drain()

Reads ALL available messages from BOTH connections.
Split into drain_cmd() and drain_data() for clarity:

```c
/* face_cmd.c — drain MASQUED channel */
int drain_cmd(masque_face_conn_t *f) {
    int count = 0;
    while (poll(ipc_client_get_event_fd(f->conn), 0) > 0) {
        ipc_event_t *evt = ipc_client_read_event(f->conn);
        if (!evt) break;
        if (evt->type == IPC_EVENT_MSG) {
            const uint8_t *p = (const uint8_t *)evt->data;
            uint8_t msg_type = p[0];
            uint16_t surface_id = unpack_u16(p + 1);
            const uint8_t *payload = p + 3;
            uint16_t payload_len = evt->len - 3;
            dispatch_cmd(f, msg_type, surface_id, payload, payload_len);
        }
        ipc_event_free(evt);
        count++;
    }
    return count;
}

/* face_data.c — drain app channel */
int drain_data(masque_face_conn_t *f) {
    int count = 0;
    while (poll(ipc_server_get_event_fd(f->app_srv), 0) > 0) {
        ipc_event_t *evt = ipc_server_read_event(f->app_srv);
        if (!evt) break;
        if (evt->type == IPC_EVENT_CONNECT) {
            log_debug("face: app %d connected", evt->client_handle);
        } else if (evt->type == IPC_EVENT_MSG) {
            dispatch_app(f, evt->client_handle, evt->data, evt->len);
        }
        ipc_event_free(evt);
        count++;
    }
    return count;
}

/* face.c — main drain */
int masque_face_drain(masque_face_conn_t *f) {
    int count = 0;
    int more = 1;
    while (more) {
        more = 0;
        count += drain_cmd(f);
        count += drain_data(f);
        if (count > 0) more = 1;
    }
    return count;
}
```

**Why this works:**
- Inner `poll(fd, 0)` — non-blocking check, returns immediately
- `more` flag — if anything happened, re-check both fds (handles the case where MASQUED message caused state change that makes app data available)
- No locks, no threads — single-threaded event loop
- IPC recv thread handles actual I/O, consumer thread just reads events
- No var queue, no flush — var updates dispatch immediately in dispatch_var()
- Outer `poll(fds, 2, timeout_ms)` provides the wait; inner `poll(fd, 0)` provides the drain

## Widget Tree Parser (face_tree.c)

Parses the binary widget tree emitted by masque-parse:

```
[int32 widget_opcode]
  [negated_prop_opcode: int32, type_tag: int8, value: ...] × N
  [PROP_END: int32 0]
  [child_count: uint16]
  [child_node_index: uint32] × child_count
[int32 0] (end)
```

Dispatches:
- `on_widget(surface_id, widget_type, node_id)` — widget node encountered
- `on_prop(surface_id, node_id, prop_key, type, val, val_len)` — property value
- `on_bind(surface_id, node_id, prop_key, bind_type, var_name)` — Var binding
- `on_done(surface_id)` — tree fully parsed

## Binding Table

When tree parser encounters a `TAG_BIND_*` value:
1. Create `face_binding_t` entry (var_name, node_id, prop_key, type)
2. Hash var_name → insert into var_hash for O(1) lookup
3. Call `on_bind` callback

When `MSG_FACE_VAR_SET` arrives:
1. Hash var_name → lookup binding by name
2. Fire on_var callback immediately (no queue)

## Usage Example

```c
#include "face.h"

static void on_widget(uint16_t sid, int32_t type, uint32_t node_id, void *ud) {
    printf("surface %u: widget type=%d node=%u\n", sid, type, node_id);
}

static void on_done(uint16_t sid, void *ud) {
    printf("surface %u: tree parsed, ready to render\n", sid);
}

static void on_var(uint16_t sid, uint32_t node_id, int32_t prop_key,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
    printf("surface %u: var update node=%u prop=%d\n", sid, node_id, prop_key);
}

static void on_signal(uint16_t sid, const char *name, uint8_t type,
                       const void *val, uint16_t len, void *ud) {
    printf("surface %u: signal '%s'\n", sid, name);
}

int main(int argc, char **argv) {
    uint32_t session_id = atoi(argv[1]);
    masque_face_conn_t *f = masque_face_connect("unix:///tmp/masqued-face.sock", session_id);

    /* Set capabilities */
    uint32_t widgets[] = { 3, 5, 6, 7, 8 }; /* Window, Box, Label, Button, Entry */
    masque_face_set_capabilities(f, widgets, 5, NULL, 0);

    /* Send FACE_HELLO with our listen URI */
    masque_face_hello(f, "unix:///tmp/my-facade.sock");

    /* Register global callbacks */
    masque_face_set_log(f, my_log, NULL);

    /* Main loop */
    while (running) {
        masque_face_poll(f, 16);
        masque_face_drain(f);

        /* Render all active surfaces */
        for (int i = 0; i < surface_count; i++) {
            if (surface_active(i))
                render_surface(surface_id(i));
        }
    }

    masque_face_disconnect(f);
    return 0;
}
```

## Message Format

### FACE → MASQUED (via conn)

| Type | Name | Payload |
|------|------|---------|
| 20 | FACE_HELLO | session_id (uint32), uri_len, uri |
| 21 | FACE_READY | surface_id |
| 22 | FACE_SIGNAL | name_len, name, val_type, val |
| 23 | FACE_VAR | name_len, name, val_type, val |
| 24 | FACE_LOG | level (uint8), msg_len, msg |

**NOTE: After handoff, app sends MSG_FACE_SIGNAL (22) / MSG_FACE_VAR (23) directly to face's app server.
The face's `dispatch_app()` strips the 3-byte header `[msg_type][surface_id]` then reads the payload
starting at `[name_len][name][type][val]`. Do NOT expect surface_id in the payload.**

### MASQUED → FACE (via conn)

| Type | Name | Payload |
|------|------|---------|
| 31 | NEW_SURFACE | surface_id, tree_len, widget_tree bytes |
| 32 | CLOSE_SURFACE | surface_id |
| 33 | VAR_SET | surface_id, name_len, name, val_type, val |
| 34 | SIGNAL | surface_id, name_len, name, val_type, val |

### App → FACE (via app_srv, after handoff)

App sends signals and var updates directly to face's listen socket.

## Error Codes

```c
#define MASQUE_FACE_ERR_CONN   -1
#define MASQUE_FACE_ERR_SEND   -2
#define MASQUE_FACE_ERR_RECV   -3
#define MASQUE_FACE_ERR_PROTO  -4
#define MASQUE_FACE_ERR_NOMEM  -5
#define MASQUE_FACE_ERR_TREE   -6
```

## Implementation Order

1. face_internal.h — struct, constants, hash macros
2. face.h — public API
3. face_cmd.c — MASQUED channel: dispatch_cmd, drain_cmd
4. face_data.c — App channel: dispatch_app, drain_data
5. face.c — core: connect, poll, drain, surface mgmt, send, binding table
6. face_tree.c — widget tree parser (binary → callbacks)
7. Makefile — build libmasque-face.so
8. Add drain() to bind.c

## Gotchas

### Var binding registration must set prop_vals
When `face_tree.c` parses a BIND_STR/BIND_INT/BIND_FLOAT/BIND_BOOL prop, it MUST set
`node->prop_vals[pi]` to point at the var name string in the wire data, and
`node->prop_val_lens[pi]` to the name length. Without this, `on_bind` callbacks receive a
NULL var name, and the face's internal var hash table has no name to match against.
The on_bind callback fires AFTER the binding is registered in the hash — so facades can
use on_bind for their own bookkeeping, but the face library handles the hash internally.

### MSG_FACE_READY has empty payload
`MSG_FACE_READY` only carries surface_id in the 3-byte header `[type=21][sid_h][sid_l]`.
The payload is 0 bytes. Handlers must get surface_id from `unpack_u16(p + 1)`, NOT from
the stripped payload. This differs from MSG_FACE_VAR which has name/type/value in the payload.

### Visibility: -fvisibility=hidden + MASQUE_API
Both libmasque-bind.so and libmasque-face.so compile with `-fvisibility=hidden`. All public
API functions MUST be marked `MASQUE_API` (`__attribute__((visibility("default")))`) in the
header, or the linker will strip them. This is intentional — it prevents internal helpers
from leaking into the ABI. If a new public function is missing MASQUE_API, it will compile
but fail to link at runtime (undefined symbol).
