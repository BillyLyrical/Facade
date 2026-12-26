# libfacade-face — Face-Facing Library

## Overview

`libfacade-face.so` is the face-facing library that handles communication with facaded and apps. Faces never touch raw sockets — they use this library's C API.

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   facaded   │────▶│   FACE      │◀────│   App A     │
│             │     │  (face)   │     │  (direct)   │
│  libface    │     │  libface    │     │  libbind    │
└─────────────┘     └─────────────┘     └─────────────┘
```

### Two Channels

The library manages two IPC connections:

1. **Command channel** (`conn`): Connects to facaded's FACE socket. Receives INIT, NEW_SURFACE, CLOSE_SURFACE, VAR_SET, SIGNAL messages.
2. **Data channel** (`app_srv`): Listens for app connections. Receives signals and vars from apps after handoff.

## Lifecycle

```
1. facade_face_connect(uri, session_id)  # Connect to facaded
2. facade_face_hello(listen_uri)         # Start listening for apps
3. facade_face_drain()                   # Wait for NEW_SURFACE
4. [on_widget/on_prop/on_done callbacks] # Tree arrives
5. facade_face_ready(surface_id)         # Tell facaded we're ready
6. [send/receive signals/vars]           # Direct communication with apps
7. facade_face_disconnect()              # Clean up
```

## API Reference

### Connection

```c
facade_face_conn_t *facade_face_connect(const char *facaded_uri, uint32_t session_id);
/* One face process serves MANY sessions' windows. `session_id` is the
 * spawning session only. Per-window state is keyed (session, surface). */
void                facade_face_disconnect(facade_face_conn_t *f);
int                 facade_face_fd(const facade_face_conn_t *f);
```

- `facaded_uri`: URI of facaded's FACE socket
- `session_id`: Session that spawned this face process (bookkeeping only).
  **Not** the identity of later windows: a shared face is reused across
  sessions (`FACE_REUSE`). Every surface is named `(session, surface)` —
  see “Surface identity” in `actual_command_flow.md`. Do not key face
  state by `surface_id` alone.
- Returns `NULL` on failure

### Lifecycle

```c
int facade_face_hello(facade_face_conn_t *f, const char *listen_uri);
int facade_face_ready(facade_face_conn_t *f, uint16_t surface_id);
int facade_face_close(facade_face_conn_t *f, uint16_t surface_id);
/* surface_id is the SESSION-LOCAL window index. Pair it with the
 * session id from the NEW_SURFACE / callback context. */
```

- `facade_face_hello()`: Start listening for app connections on `listen_uri`
- `facade_face_ready()`: Tell facaded the surface is built and ready
- `facade_face_close()`: Close a surface (called when facaded sends CLOSE_SURFACE)

### Attach API (option B)

Discover / take / release on the FACE socket — no bind link, no admin.
Works before `facade_face_hello()` when taking. See
`facade/doc/facade_ctl.md` and opcodes 0x28–0x2A in `wire.h`.

```c
int facade_face_query_sessions(facade_face_conn_t *f, facade_face_sessions_t *out);

int facade_face_attach(facade_face_conn_t *f, uint8_t mode,
                       uint32_t session_id, uint8_t surface_id,
                       const char *face_type,
                       uint8_t *out_surface_id, uint32_t *out_session_id);

int facade_face_release(facade_face_conn_t *f,
                        uint32_t session_id, uint8_t surface_id,
                        uint8_t *out_surface_id, uint32_t *out_session_id);
```

- Modes: `FACADE_FACE_ATTACH_TAKE` / `GIVEN` / `OBSERVE` (OBSERVE reserved)
- Return: `>= 0` is `FACADE_FACE_ATTACH_*` status (`0` = ok); `< 0` is `FACADE_FACE_ERR_*`
- Synchronous: each helper drains until the same-cmd reply (3s timeout)
- TAKE → `facade_face_hello()` + wait tree; RELEASE → reply then disconnect
- Disconnect without release is crash recovery, not a clean hand-back

### Callbacks

Register callbacks before calling `hello()`:

```c
facade_face_on_widget(f, on_widget_fn, ud);
facade_face_on_prop(f, on_prop_fn, ud);
facade_face_on_bind(f, on_bind_fn, ud);
facade_face_on_done(f, on_done_fn, ud);
facade_face_on_var(f, on_var_fn, ud);
facade_face_on_signal(f, on_signal_fn, ud);
facade_face_on_config(f, on_config_fn, ud);   /* stylesheet delivery */
facade_face_on_capture(f, on_capture_fn, ud); /* window capture request */
facade_face_set_log(f, on_log_fn, ud);
```

#### Widget Callback

```c
void on_widget(uint16_t surface_id, int32_t widget_type,
               uint32_t node_id, uint8_t child_count,
               const uint32_t *child_ids, void *ud);
```

Called for each widget in the tree. The `widget_type` is the opcode (see `opcodes.h`). The `child_ids` are node IDs of children.

#### Property Callback

```c
void on_prop(uint16_t surface_id, uint32_t node_id,
             int32_t prop_key, uint8_t type,
             const void *val, uint16_t val_len, void *ud);
```

Called for each property on a widget. The `prop_key` is the property opcode (see `opcodes.h`).

#### Bind Callback

```c
void on_bind(uint16_t surface_id, uint32_t node_id,
             int32_t prop_key, uint8_t bind_type,
             const char *var_name, void *ud);
```

Called for each variable binding in the tree. The `var_name` is the name of the bound variable.

#### Done Callback

```c
void on_done(uint16_t surface_id, void *ud);
```

Called when the entire tree has been parsed. The face can now run its dispatch table.

#### Config Callback (Stylesheet)

```c
void on_config(uint16_t surface_id, uint8_t dialect,
               const char *content, uint32_t len, void *ud);
```

Called when a stylesheet arrives — either bundled with NEW_SURFACE or via MSG_CONFIG (hot-reload).

- `dialect`: `STYLE_DIALECT_FACADE_KV` (1), `STYLE_DIALECT_CSS` (2), or `STYLE_DIALECT_QSS` (3)
- `content`: Raw stylesheet text
- `len`: Content length

Faces that don't support stylesheet changes simply don't register this callback — MSG_CONFIG messages are silently dropped.

### Stylesheet Parser

For faces using the default facade-kv format:

```c
/* Allocate/free */
facade_stylesheet_t *facade_stylesheet_alloc(void);
void facade_stylesheet_free(facade_stylesheet_t *s);

/* Parse key=value text */
int facade_parse_stylesheet(const char *text, facade_stylesheet_t *s);

/* Query parsed values */
int facade_stylesheet_has_font(const facade_stylesheet_t *s);
const char *facade_stylesheet_font(const facade_stylesheet_t *s);
int facade_stylesheet_font_size(const facade_stylesheet_t *s);
```

Facade-kv format:
```
font = /path/to/font.ttf
font_size = 18
```

### Sending

Send signals and vars to connected apps:

```c
/* Typed convenience wrappers */
facade_face_send_signal_string(f, surface_id, "clicked", "ok");
facade_face_send_signal_int(f, surface_id, "count", 42);
facade_face_send_signal_none(f, surface_id, "refresh");

facade_face_send_var_string(f, surface_id, "label", "Hello");
facade_face_send_var_int(f, surface_id, "count", 42);
facade_face_send_var_float(f, surface_id, "ratio", 3.14);
facade_face_send_var_bool(f, surface_id, "enabled", 1);

/* Log to facaded */
facade_face_send_log(f, LOG_LEVEL_INFO, "surface ready");
```

### Capture Response

When a capture request arrives, send the PNG back:

```c
void on_capture(uint16_t surface_id, void *ud) {
    /* Capture using native toolkit, encode to PNG */
    uint8_t *png; uint32_t png_len;
    /* ... capture and encode ... */

    facade_face_send_capture_image(f, surface_id, png, png_len);
    /* Or on failure: facade_face_send_capture_image(f, surface_id, NULL, 0); */
}
```

- `png_len = 0` signals unsupported or error
- PNG encoding is face-specific (GDK, FLTK, wxWidgets)
- See `capture.md` for implementation details per face

### Event Loop

```c
/* Poll-based */
while (running) {
    int rc = facade_face_poll(f, 100);
    if (rc < 0) break;
}

/* Drain-based */
facade_face_drain(f);  /* process all pending events */
```

### Surface Info

```c
void *facade_face_surface_data(const facade_face_conn_t *f, uint16_t surface_id);
int   facade_face_surface_active(const facade_face_conn_t *f, uint16_t surface_id);
```

- `facade_face_surface_data()`: Get user data attached to a surface
- `facade_face_surface_active()`: Check if a surface is still active

### Binding Introspection

After the tree arrives, inspect bindings:

```c
uint32_t count = face_binding_count(f, surface_id);
for (uint32_t i = 0; i < count; i++) {
    face_binding_t *b = face_binding_at(f, surface_id, i);
    const char *var = face_binding_var_name(b);
    uint32_t node = face_binding_node_id(b);
    int32_t prop = face_binding_prop_key(b);
    /* ... */
}
```

## Value Types

| Type | Tag | Value Format |
|------|-----|--------------|
| String | `TAG_STRING` (1) | `const char *` |
| Int | `TAG_INT` (2) | `int32_t *` (8 bytes) |
| Float | `TAG_FLOAT` (3) | `double *` (8 bytes) |
| Bool | `TAG_BOOL` (4) | `uint8_t *` (1 byte) |

## Example: Minimal Face

```c
#include "face.h"
#include <stdio.h>
#include <unistd.h>

static facade_face_conn_t *face;
static FlintTree tree;

void on_widget(uint16_t sid, int32_t wtype, uint32_t nid,
               uint8_t child_count, const uint32_t *child_ids, void *ud) {
    /* Build your widget tree from callbacks */
    printf("widget type=%d node=%u children=%d\n", wtype, nid, child_count);
}

void on_done(uint16_t sid, void *ud) {
    printf("tree ready, sending FACE_READY\n");
    facade_face_ready(face, sid);
}

int main(int argc, char **argv) {
    const char *uri = argv[1];
    uint32_t session_id = atoi(argv[2]);

    face = facade_face_connect(uri, session_id);
    if (!face) return 1;

    facade_face_on_widget(face, on_widget, NULL);
    facade_face_on_done(face, on_done, NULL);

    facade_face_hello(face, "myface");  /* → $FACADE_HOME/sock/ */

    while (1) {
        facade_face_drain(face);
        usleep(10000);
    }

    facade_face_disconnect(face);
    return 0;
}
```

## Thread Safety

Contracts are normative in [`concurrency.md`](concurrency.md) (C1 thread / C2 re-enter / C3 instance).

- **Send** (`facade_face_send_*`): any thread (`send_lock`).
- **Poll / drain / callback registration**: one owner thread only.
- **Callbacks:** may call send APIs; must **not** re-enter `facade_face_drain` / `facade_face_poll` (returns `FACADE_FACE_ERR_REENTRANT`).
- Concrete faces stay single-threaded on the toolkit thread.

## Building

```bash
cd facade/src/face
make
cp libfacade-face.so ~/.facade/lib/
```

Links against: `libipc.a` (com/), NNG (`libnng`).
