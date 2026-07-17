# libmasque-face — Facade-Facing Library

## Overview

`libmasque-face.so` is the facade-facing library that handles communication with masqued and apps. Facades never touch raw sockets — they use this library's C API.

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   masqued   │────▶│   FACE      │◀────│   App A     │
│             │     │  (facade)   │     │  (direct)   │
│  libface    │     │  libface    │     │  libbind    │
└─────────────┘     └─────────────┘     └─────────────┘
```

### Two Channels

The library manages two IPC connections:

1. **Command channel** (`conn`): Connects to masqued's FACE socket. Receives INIT, NEW_SURFACE, CLOSE_SURFACE, VAR_SET, SIGNAL messages.
2. **Data channel** (`app_srv`): Listens for app connections. Receives signals and vars from apps after handoff.

## Lifecycle

```
1. masque_face_connect(uri, session_id)  # Connect to masqued
2. masque_face_hello(listen_uri)         # Start listening for apps
3. masque_face_drain()                   # Wait for NEW_SURFACE
4. [on_widget/on_prop/on_done callbacks] # Tree arrives
5. masque_face_ready(surface_id)         # Tell masqued we're ready
6. [send/receive signals/vars]           # Direct communication with apps
7. masque_face_disconnect()              # Clean up
```

## API Reference

### Connection

```c
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void                masque_face_disconnect(masque_face_conn_t *f);
int                 masque_face_fd(const masque_face_conn_t *f);
```

- `masqued_uri`: URI of masqued's FACE socket
- `session_id`: Session ID from INIT message
- Returns `NULL` on failure

### Lifecycle

```c
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_close(masque_face_conn_t *f, uint16_t surface_id);
```

- `masque_face_hello()`: Start listening for app connections on `listen_uri`
- `masque_face_ready()`: Tell masqued the surface is built and ready
- `masque_face_close()`: Close a surface (called when masqued sends CLOSE_SURFACE)

### Callbacks

Register callbacks before calling `hello()`:

```c
masque_face_on_widget(f, on_widget_fn, ud);
masque_face_on_prop(f, on_prop_fn, ud);
masque_face_on_bind(f, on_bind_fn, ud);
masque_face_on_done(f, on_done_fn, ud);
masque_face_on_var(f, on_var_fn, ud);
masque_face_on_signal(f, on_signal_fn, ud);
masque_face_on_config(f, on_config_fn, ud);   /* stylesheet delivery */
masque_face_on_capture(f, on_capture_fn, ud); /* window capture request */
masque_face_set_log(f, on_log_fn, ud);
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

Called when the entire tree has been parsed. The facade can now run its dispatch table.

#### Config Callback (Stylesheet)

```c
void on_config(uint16_t surface_id, uint8_t dialect,
               const char *content, uint32_t len, void *ud);
```

Called when a stylesheet arrives — either bundled with NEW_SURFACE or via MSG_CONFIG (hot-reload).

- `dialect`: `STYLE_DIALECT_MASQUE_KV` (1), `STYLE_DIALECT_CSS` (2), or `STYLE_DIALECT_QSS` (3)
- `content`: Raw stylesheet text
- `len`: Content length

Facades that don't support stylesheet changes simply don't register this callback — MSG_CONFIG messages are silently dropped.

### Stylesheet Parser

For facades using the default masque-kv format:

```c
/* Allocate/free */
masque_stylesheet_t *masque_stylesheet_alloc(void);
void masque_stylesheet_free(masque_stylesheet_t *s);

/* Parse key=value text */
int masque_parse_stylesheet(const char *text, masque_stylesheet_t *s);

/* Query parsed values */
int masque_stylesheet_has_font(const masque_stylesheet_t *s);
const char *masque_stylesheet_font(const masque_stylesheet_t *s);
int masque_stylesheet_font_size(const masque_stylesheet_t *s);
```

Masque-kv format:
```
font = /path/to/font.ttf
font_size = 18
```

### Sending

Send signals and vars to connected apps:

```c
/* Typed convenience wrappers */
masque_face_send_signal_string(f, surface_id, "clicked", "ok");
masque_face_send_signal_int(f, surface_id, "count", 42);
masque_face_send_signal_none(f, surface_id, "refresh");

masque_face_send_var_string(f, surface_id, "label", "Hello");
masque_face_send_var_int(f, surface_id, "count", 42);
masque_face_send_var_float(f, surface_id, "ratio", 3.14);
masque_face_send_var_bool(f, surface_id, "enabled", 1);

/* Log to masqued */
masque_face_send_log(f, LOG_LEVEL_INFO, "surface ready");
```

### Capture Response

When a capture request arrives, send the PNG back:

```c
void on_capture(uint16_t surface_id, void *ud) {
    /* Capture using native toolkit, encode to PNG */
    uint8_t *png; uint32_t png_len;
    /* ... capture and encode ... */

    masque_face_send_capture_image(f, surface_id, png, png_len);
    /* Or on failure: masque_face_send_capture_image(f, surface_id, NULL, 0); */
}
```

- `png_len = 0` signals unsupported or error
- PNG encoding is facade-specific (GDK, Raylib, wxWidgets)
- See `capture.md` for implementation details per facade

### Event Loop

```c
/* Poll-based */
while (running) {
    int rc = masque_face_poll(f, 100);
    if (rc < 0) break;
}

/* Drain-based */
masque_face_drain(f);  /* process all pending events */
```

### Surface Info

```c
void *masque_face_surface_data(const masque_face_conn_t *f, uint16_t surface_id);
int   masque_face_surface_active(const masque_face_conn_t *f, uint16_t surface_id);
```

- `masque_face_surface_data()`: Get user data attached to a surface
- `masque_face_surface_active()`: Check if a surface is still active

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

## Example: Minimal Facade

```c
#include "face.h"
#include <stdio.h>
#include <unistd.h>

static masque_face_conn_t *face;
static RaptureTree tree;

void on_widget(uint16_t sid, int32_t wtype, uint32_t nid,
               uint8_t child_count, const uint32_t *child_ids, void *ud) {
    /* Build your widget tree from callbacks */
    printf("widget type=%d node=%u children=%d\n", wtype, nid, child_count);
}

void on_done(uint16_t sid, void *ud) {
    printf("tree ready, sending FACE_READY\n");
    masque_face_ready(face, sid);
}

int main(int argc, char **argv) {
    const char *uri = argv[1];
    uint32_t session_id = atoi(argv[2]);

    face = masque_face_connect(uri, session_id);
    if (!face) return 1;

    masque_face_on_widget(face, on_widget, NULL);
    masque_face_on_done(face, on_done, NULL);

    masque_face_hello(face, "unix:///tmp/my-facade.sock");

    while (1) {
        masque_face_drain(face);
        usleep(10000);
    }

    masque_face_disconnect(face);
    return 0;
}
```

## Thread Safety

`libmasque-face` is **not** thread-safe. Use from a single thread only. For multi-threaded facades, use a mutex around the `masque_face_conn_t` handle.

## Building

```bash
cd masque/src/face
make
cp libmasque-face.so ~/.masque/lib/
```

Links against: `libipc.a` (com/), NNG (`libnng`).
