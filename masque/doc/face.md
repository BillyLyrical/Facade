# libmasque-face.so — Facade-Side Library

## Overview

Facade-facing shared library. Hides all protocol complexity — 3rd party facade devs
get a clean, callback-driven API.

Mirrors libmasque-bind.so in philosophy: complexity inside, simplicity outside.

## Architecture

```
MASQUED ──FACE socket──▶ face_cmd.c (commands: NEW_SURFACE, VAR_SET, SIGNAL)
                              │
                              ▼
                         face_tree.c (parse binary tree → staged callbacks)
                              │
                              ▼
                         face.c (glue: poll, drain, surface mgmt, send)
                              │
                              ▼
                         face_data.c (app connections: signals, vars)
                              │
                              ▼
                         Facade (your code: on_widget, on_prop, on_done, render)
```

## Two Channels

| Channel | File | Connection | Purpose |
|---------|------|------------|---------|
| Command | face_cmd.c | MASQUED FACE socket | Receive NEW_SURFACE, VAR_SET, SIGNAL, CLOSE_SURFACE |
| Data | face_data.c | App UDS (app_srv) | Accept app connections, receive signals/vars from apps |

`drain()` reads both channels in a loop — no deadlocks, no stalls, no spins.

## Quick Start

```c
#include "face.h"

static void on_widget(uint16_t sid, int32_t type, uint32_t node_id, void *ud) {
    /* Widget dispatched — type is opcode, node_id is unique ID */
}

static void on_prop(uint16_t sid, uint32_t node_id, int32_t prop_key,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
    /* Property value dispatched — prop_key is PROP_TEXT, PROP_WIDTH, etc. */
}

static void on_done(uint16_t sid, void *ud) {
    /* Tree fully parsed — run your opcode dispatch table to build the view */
}

int main(int argc, char **argv) {
    uint32_t session_id = atoi(argv[1]);
    masque_face_conn_t *f = masque_face_connect("unix:///tmp/masqued-face.sock", session_id);

    uint32_t widgets[] = { 3, 5, 6, 7, 8 }; /* Window, Box, Label, Button, Entry */
    masque_face_set_capabilities(f, widgets, 5, NULL, 0);
    masque_face_hello(f, "unix:///tmp/my-facade.sock");

    masque_face_on_widget(f, on_widget, NULL);
    masque_face_on_prop(f, on_prop, NULL);
    masque_face_on_done(f, on_done, NULL);

    while (running) {
        masque_face_poll(f, 16);
        masque_face_drain(f);
        /* render all active surfaces */
    }

    masque_face_disconnect(f);
}
```

## Callbacks

All callbacks receive `surface_id` as first param — identifies which surface:

| Callback | When | Data |
|----------|------|------|
| `on_widget` | Widget node in tree | widget_type (opcode), node_id |
| `on_prop` | Property on widget | prop_key (opcode), type, val, val_len |
| `on_bind` | Var binding on widget | prop_key, bind_type, var_name |
| `on_done` | Tree fully parsed | — (run your dispatch table) |
| `on_var` | Variable update from MASQUED/app | node_id, prop_key, type, val |
| `on_signal` | Signal from MASQUED/app | name, type, val |
| `on_log` | Diagnostic log | level, msg |

## Opcode Dispatch Table

In `on_done`, run your dispatch table to construct the view:

```c
typedef void (*WidgetRenderer)(uint32_t node_id, void *ctx);
static WidgetRenderer render_table[] = {
    [3]  = render_window,   /* WIDGET_WINDOW */
    [5]  = render_box,      /* WIDGET_BOX */
    [6]  = render_label,    /* WIDGET_LABEL */
    [7]  = render_button,   /* WIDGET_BUTTON */
    [8]  = render_entry,    /* WIDGET_ENTRY */
};

static void on_done(uint16_t sid, void *ud) {
    /* Staged tree is ready — iterate and dispatch */
    for (uint32_t i = 0; i < staged_node_count; i++) {
        int32_t type = staged_nodes[i].widget_type;
        if (type >= 0 && type < 32 && render_table[type])
            render_table[type](staged_nodes[i].node_id, ctx);
    }
}
```

## Send to App

```c
masque_face_send_signal_string(f, surface_id, "clicked", "ok");
masque_face_send_var_int(f, surface_id, "count", 42);
masque_face_send_signal_none(f, surface_id, "close");
```

## Binding Introspection

After `on_done`, query bindings to find which widgets are bound to which vars:

```c
uint32_t count = face_binding_count(f, surface_id);
for (uint32_t i = 0; i < count; i++) {
    face_binding_t *b = face_binding_at(f, surface_id, i);
    printf("var '%s' → node %u prop %d\n",
           face_binding_var_name(b),
           face_binding_node_id(b),
           face_binding_prop_key(b));
}
```

## Event Loop

```c
while (running) {
    masque_face_poll(f, 16);   /* wait up to 16ms */
    masque_face_drain(f);       /* process all available messages */
    /* render */
}
```

- `poll()` monitors both MASQUED and app connections
- `drain()` reads all available messages from both channels
- Non-blocking — never blocks, never spins
- No var queue, no flush — var updates dispatch immediately

## Files

```
src/face/
├── face.h             # Public API
├── face_internal.h    # Struct internals
├── face.c             # Core: connect, poll, drain, surface mgmt, send
├── face_cmd.c         # MASQUED channel: dispatch_cmd, drain_cmd
├── face_data.c        # App channel: dispatch_app, drain_data
├── face_tree.c        # Widget tree parser (binary → staged callbacks)
├── Makefile
└── plan.md
```

## API Reference

### Connection
- `masque_face_connect(uri, session_id)` — connect to MASQUED FACE socket
- `masque_face_disconnect(f)` — disconnect and free
- `masque_face_fd(f)` — get fd for external poll

### Lifecycle
- `masque_face_hello(f, listen_uri)` — send FACE_HELLO, create app listener
- `masque_face_ready(f, surface_id)` — notify MASQUED surface is ready
- `masque_face_close(f, surface_id)` — close surface

### Capabilities
- `masque_face_set_capabilities(f, widgets, count, props, count)` — set supported widgets/props

### Callbacks
- `masque_face_on_widget(f, fn, ud)` — register widget callback
- `masque_face_on_prop(f, fn, ud)` — register property callback
- `masque_face_on_bind(f, fn, ud)` — register binding callback
- `masque_face_on_done(f, fn, ud)` — register done callback
- `masque_face_on_var(f, fn, ud)` — register var update callback
- `masque_face_on_signal(f, fn, ud)` — register signal callback
- `masque_face_set_log(f, fn, ud)` — register log callback

### Send
- `masque_face_send_var(f, sid, name, type, val)` — send var to app
- `masque_face_send_signal(f, sid, name, type, val)` — send signal to app
- Typed wrappers: `send_var_string/int/float/bool`, `send_signal_string/int/none`

### Event Loop
- `masque_face_poll(f, timeout_ms)` — wait for events
- `masque_face_drain(f)` — process all available messages

### Binding Introspection
- `face_binding_count(f, sid)` — number of bindings on surface
- `face_binding_at(f, sid, idx)` — get binding by index
- `face_binding_var_name(b)` — binding's variable name
- `face_binding_node_id(b)` — bound widget's node_id
- `face_binding_prop_key(b)` — bound property key
