# State Public API — HowTo for 3rd Party Devs

What you need to build a face, bind client, or app. The state machine
is internal — you just register callbacks and call functions.

---

## Building a Face (renderer)

A face connects to facaded, receives widget trees, and renders them.
You implement the rendering. The face library handles state.

### Minimal face

```c
#include "facade/src/face/face.h"

/* Your rendering context */
typedef struct {
    facade_face_conn_t *face;
    /* your renderer state: window handles, widgets, etc. */
} MyRenderer;

/* Called when facaded sends a widget (tree node) */
static void on_widget(uint16_t surface_id, int32_t widget_type,
                      uint32_t node_id, uint8_t child_count,
                      const uint32_t *child_ids, void *ud) {
    MyRenderer *r = ud;
    /* Create a widget of widget_type, store by node_id */
}

/* Called when facaded sends a property on a widget */
static void on_prop(uint16_t surface_id, uint32_t node_id,
                    int32_t prop_key, uint8_t type,
                    const void *val, uint16_t val_len, void *ud) {
    MyRenderer *r = ud;
    /* Set property prop_key on widget node_id */
}

/* Called when a var binding is defined on a widget */
static void on_bind(uint16_t surface_id, uint32_t node_id,
                    int32_t prop_key, uint8_t bind_type,
                    const char *var_name, void *ud) {
    MyRenderer *r = ud;
    /* Register: when var_name changes, update prop_key on node_id */
}

/* Called when the tree is fully delivered */
static void on_done(uint16_t surface_id, void *ud) {
    MyRenderer *r = ud;
    /* All widgets and properties delivered — present the window */
}

/* Called when a var value changes (from app or another face) */
static void on_var(uint16_t surface_id, uint32_t node_id,
                   int32_t prop_key, uint8_t type,
                   const void *val, uint16_t val_len, void *ud) {
    MyRenderer *r = ud;
    /* Update the widget's property */
}

/* Called when the app sends a signal */
static void on_signal(uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
    MyRenderer *r = ud;
    /* Handle the signal (e.g. "clicked", "submit") */
}

/* Called when facaded tells you to close this surface */
static void on_close(uint16_t surface_id, void *ud) {
    MyRenderer *r = ud;
    /* Destroy the window for this surface */
}

/* Called when your CLOSE is acknowledged — exit now */
static void on_close_ack(uint16_t surface_id, void *ud) {
    MyRenderer *r = ud;
    /* Clean up and call your event loop quit */
}

/* Called when stylesheet changes (hot reload) */
static void on_config(uint16_t surface_id, uint8_t dialect,
                      const char *content, uint32_t len, void *ud) {
    MyRenderer *r = ud;
    /* Re-apply stylesheet */
}

int main(int argc, char **argv) {
    MyRenderer renderer = {0};

    /* Connect to facaded */
    uint32_t session_id = 1; /* from argv or discovery */
    renderer.face = facade_face_connect("unix:///run/facade/face.sock", session_id);
    if (!renderer.face) return 1;

    /* Register callbacks */
    facade_face_on_widget(renderer.face, on_widget, &renderer);
    facade_face_on_prop(renderer.face, on_prop, &renderer);
    facade_face_on_bind(renderer.face, on_bind, &renderer);
    facade_face_on_done(renderer.face, on_done, &renderer);
    facade_face_on_var(renderer.face, on_var, &renderer);
    facade_face_on_signal(renderer.face, on_signal, &renderer);
    facade_face_on_close(renderer.face, on_close, &renderer);
    facade_face_on_close_ack(renderer.face, on_close_ack, &renderer);
    facade_face_on_config(renderer.face, on_config, &renderer);

    /* Say hello — tell facaded your listen URI */
    facade_face_hello(renderer.face, "unix:///tmp/myface.sock");

    /* Wait for the first tree */
    int rc = facade_face_wait_for_tree(renderer.face, 5000);
    if (rc <= 0) { /* timeout or error */ }

    /* Event loop */
    while (g_running) {
        facade_face_poll(renderer.face, 100);

        /* Process your renderer events (GTK main, Raylib frame, etc.) */
    }

    facade_face_disconnect(renderer.face);
    return 0;
}
```

### Face lifecycle (what happens internally)

```
facade_face_connect()     → IPC connect to facaded FACE socket
facade_face_hello()       → send CMD_FACE_HELLO with your listen URI
facade_face_wait_for_tree() → poll until first tree arrives

facaded sends:
  CMD_INIT          → (internal, sets session)
  CMD_NEW_SURFACE   → on_widget × N, on_prop × N, on_bind × N, on_done
  CMD_VAR_SET       → on_var
  CMD_SIGNAL_SEND   → on_signal
  CMD_CONFIG        → on_config
  CMD_CLOSE         → on_close (you destroy the window)
  CMD_CLOSE_ACK     → on_close_ack (you exit)

You send:
  facade_face_ready()     → after rendering the tree
  facade_face_send_var()  → send a var value to the app
  facade_face_send_signal() → send a signal to the app
  facade_face_close()     → request to close this surface
```

### State machine (internal, you don't touch this)

```
DEAD → WAITING → READY → RENDERING → CLOSING → DEAD
```

Invalid transitions are logged and ignored. You can't corrupt state.

---

## Building an App (using bind library)

An app connects to facaded, registers blueprints, and communicates
with its face via signals and vars.

### Minimal app

```c
#include "facade/src/bind/bind.h"

static volatile int g_running = 1;

/* Called when your last (or only) surface closes */
static void on_last_surface(facade_bind_t *b, uint16_t surface_id,
                            uint32_t running, void *ud) {
    (void)b; (void)surface_id; (void)running; (void)ud;
    g_running = 0;  /* exit the event loop */
}

/* Called when the face crashes */
static void on_face_crashed(facade_bind_t *b, void *ud) {
    (void)b; (void)ud;
    g_running = 0;
}

/* Called when you receive a signal from the face */
static void on_click(facade_bind_t *b, uint16_t surface_id,
                     const char *name, uint8_t type,
                     const void *val, uint16_t val_len, void *ud) {
    (void)b; (void)surface_id; (void)type; (void)val; (void)val_len; (void)ud;
    /* The user clicked something named "name" */
}

/* Called when a var changes (from the face or another app) */
static void on_count_changed(facade_bind_t *b, uint16_t surface_id,
                             const char *name, uint8_t type,
                             const void *val, uint16_t val_len, void *ud) {
    (void)b; (void)surface_id; (void)type; (void)val_len; (void)ud;
    /* var "count" changed — val contains the new value */
}

int main(int argc, char **argv) {
    facade_bind_t *b = facade_bind_connect("unix:///run/facade/bind.sock");
    if (!b) return 1;

    /* Register callbacks */
    facade_bind_on_last_surface(b, on_last_surface, NULL);
    facade_bind_on_face_crashed(b, on_face_crashed, NULL);
    facade_bind_on_var(b, "count", on_count_changed, NULL);

    /* Handshake */
    facade_bind_hello(b, "myapp", 0);

    /* Register a blueprint (inline text or named) */
    facade_bind_register(b,
        "App[\n"
        "  Window[\n"
        "    Box[direction(vertical)] {\n"
        "      Label[text(Var[bind(\"count\") default(\"0\")])]\n"
        "      Button[text(\"Click\")] {\n"
        "        Signal[on_click(\"increment\")]\n"
        "      }\n"
        "    }\n"
        "  ]\n"
        "]");

    /* Event loop */
    while (g_running) {
        facade_bind_poll(b, 100);
    }

    facade_bind_quit(b);
    facade_bind_disconnect(b);
    return 0;
}
```

### App lifecycle (what happens internally)

```
facade_bind_connect()     → IPC connect to facaded BIND socket
facade_bind_hello()       → send CMD_HELLO, get session_id back
facade_bind_register()    → send CMD_REGISTER with blueprint

facaded sends:
  CMD_OK_HELLO        → (internal, stores session_id)
  CMD_OK_SURFACE      → (internal, connects to face)
  CMD_LAST_SURFACE    → on_last_surface callback
  CMD_FACE_CRASHED    → on_face_crashed callback
  CMD_FACE_SIGNAL     → dispatched to on_signal handlers
  CMD_FACE_VAR        → dispatched to on_var handlers
  CMD_STATE_*         → on_state callback (admin)

You send:
  facade_bind_send_signal_to()  → send a signal to the face
  facade_bind_send_var_to()     → send a var to the face
  facade_bind_close_surface()   → close a specific surface
  facade_bind_quit()            → close all surfaces and exit
  facade_bind_reload()          → hot-reload with new blueprint
```

### State machine (internal)

```
DEAD → WAITING_HELLO → WAITING_READY → RUNNING → CRASHED
                                    ↗ (reconnect on OK_SURFACE)
```

---

## Building a Face Dev's Guide

### What you MUST implement

| Callback | When | What to do |
|----------|------|------------|
| `on_widget` | Widget node delivered | Create the widget, store by node_id |
| `on_prop` | Property on a widget | Set the property value |
| `on_done` | Tree fully delivered | Present the window |
| `on_close` | Facaded says close | Destroy the window |

### What you SHOULD implement

| Callback | When | What to do |
|----------|------|------------|
| `on_bind` | Var binding defined | Register for var changes |
| `on_var` | Var value changed | Update the bound widget property |
| `on_signal` | App sends signal | Handle app-initiated action |
| `on_close_ack` | Close acknowledged | Exit your event loop |
| `on_config` | Stylesheet changed | Re-apply stylesheet |

### What you can ignore

| Callback | When | Safe to skip? |
|----------|------|---------------|
| `on_log` | Face library logs | Yes — defaults to stderr |
| `on_capture` | Screenshot requested | Yes — returns empty image |

### Threading

The face library is thread-safe. You can call `facade_face_send_var()`
and `facade_face_send_signal()` from any thread. But callbacks fire
from `facade_face_poll()` — stay on your main thread.

### Style dialects

Tell facaded which stylesheets you support:

```c
uint8_t dialects[] = { STYLE_DIALECT_CSS, STYLE_DIALECT_FACADE_KV };
facade_face_set_style_dialects(f, dialects, 2);
```

The `on_config` callback delivers the stylesheet content. Parse it
with `facade_parse_stylesheet()` for facade-kv, or raw CSS for GTK.

---

## Building an App Dev's Guide

### What you MUST implement

| Callback | When | What to do |
|----------|------|------------|
| `on_last_surface` | Surface closes | Exit if no surfaces remain |

### What you SHOULD implement

| Callback | When | What to do |
|----------|------|------------|
| `on_face_crashed` | Face died | Reconnect or exit |
| `on_var` | Var changed from face | React to UI state changes |
| `on_signal` | Signal from face | Handle face-initiated action |

### Sending data to the face

```c
/* Send a var (state update) */
facade_bind_send_var_int_to(b, surface_id, "count", 42);
facade_bind_send_var_string_to(b, surface_id, "label", "Hello");

/* Send a signal (event) */
facade_bind_send_signal_none_to(b, surface_id, "clicked");
facade_bind_send_signal_string_to(b, surface_id, "submit", "form_data");
```

### Closing

```c
/* Close one surface */
facade_bind_close_surface(b, surface_id);

/* Close everything and exit */
facade_bind_quit(b);
```

### Hot reload

Three things can be hot-reloaded independently or together:

```c
/* 1. Blueprint — replace the widget tree */
facade_bind_reload(b, "App[ Window[ Label[text(\"new\")] ] ]");

/* 2. Face — switch to a different renderer (e.g. veneer → rapture) */
facade_bind_cmd_switch_face(b, "rapture");

/* 3. Stylesheet — facaded sends CMD_CONFIG to the face */
/*    Triggered automatically when you change styles via admin commands */
facade_bind_cmd_set_pref(b, "veneer", "font_size", "24");
```

All three can happen in any combination. The face receives:
- New blueprint → `on_close` (old surface) → `on_widget`×N → `on_prop`×N → `on_done`
- New face → old face exits, new face connects, full tree delivery
- New stylesheet → `on_config` callback with dialect + content

The face library handles the state transitions internally. Your
`on_close` and `on_done` callbacks fire at the right times.

### Threading

The bind library is thread-safe. You can call send functions from
any thread. Callbacks fire from `facade_bind_poll()`.

---

## Quick Reference

### Face library (`facade/src/face/face.h`)

```c
/* Connect */
facade_face_conn_t *facade_face_connect(const char *uri, uint32_t session_id);
void facade_face_disconnect(facade_face_conn_t *f);
int  facade_face_fd(const facade_face_conn_t *f);

/* Lifecycle */
int facade_face_hello(facade_face_conn_t *f, const char *listen_uri);
int facade_face_ready(facade_face_conn_t *f, uint16_t surface_id);
int facade_face_close(facade_face_conn_t *f, uint16_t surface_id);

/* Callbacks */
int facade_face_on_widget(facade_face_conn_t *f, face_widget_fn fn, void *ud);
int facade_face_on_prop(facade_face_conn_t *f, face_prop_fn fn, void *ud);
int facade_face_on_bind(facade_face_conn_t *f, face_bind_fn fn, void *ud);
int facade_face_on_done(facade_face_conn_t *f, face_done_fn fn, void *ud);
int facade_face_on_var(facade_face_conn_t *f, face_var_fn fn, void *ud);
int facade_face_on_signal(facade_face_conn_t *f, face_signal_fn fn, void *ud);
int facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud);
int facade_face_on_close_ack(facade_face_conn_t *f, void (*fn)(uint16_t, void*), void *ud);
int facade_face_on_config(facade_face_conn_t *f, face_config_fn fn, void *ud);
int facade_face_on_capture(facade_face_conn_t *f, face_capture_fn fn, void *ud);

/* Send */
int facade_face_send_var(facade_face_conn_t *f, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val);
int facade_face_send_signal(facade_face_conn_t *f, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);
int facade_face_send_capture_image(facade_face_conn_t *f, uint16_t surface_id,
                                   const uint8_t *png, uint32_t png_len);

/* Capabilities */
int facade_face_set_capabilities(facade_face_conn_t *f,
                                 const uint32_t *widgets, uint32_t widget_count,
                                 const uint32_t *props, uint32_t prop_count);
int facade_face_set_style_dialects(facade_face_conn_t *f,
                                   const uint8_t *dialects, uint8_t count);

/* Event loop */
int facade_face_poll(facade_face_conn_t *f, int timeout_ms);
int facade_face_drain(facade_face_conn_t *f);
int facade_face_wait_for_tree(facade_face_conn_t *f, int timeout_ms);
```

### Bind library (`facade/src/bind/bind.h`)

```c
/* Connect */
facade_bind_t *facade_bind_connect(const char *uri);
void           facade_bind_disconnect(facade_bind_t *b);
int            facade_bind_fd(const facade_bind_t *b);

/* Session */
int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text);
int facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id);
int facade_bind_quit(facade_bind_t *b);
int facade_bind_reload(facade_bind_t *b, const char *bp_text);

/* Callbacks */
int facade_bind_on_signal(facade_bind_t *b, const char *name, facade_signal_fn fn, void *ud);
int facade_bind_on_var(facade_bind_t *b, const char *name, facade_var_fn fn, void *ud);
int facade_bind_on_var_all(facade_bind_t *b, facade_var_fn fn, void *ud);
int facade_bind_on_face_crashed(facade_bind_t *b, facade_face_crashed_fn fn, void *ud);
int facade_bind_on_disconnected(facade_bind_t *b, facade_disconnected_fn fn, void *ud);
int facade_bind_on_last_surface(facade_bind_t *b, facade_last_surface_fn fn, void *ud);
int facade_bind_on_state(facade_bind_t *b, facade_state_fn fn, void *ud);
int facade_bind_on_capture(facade_bind_t *b, facade_capture_fn fn, void *ud);

/* Send */
int facade_bind_send_signal_to(facade_bind_t *b, uint16_t surface_id,
                               const char *name, uint8_t type, const void *val);
int facade_bind_send_var_to(facade_bind_t *b, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

/* Typed convenience */
int facade_bind_send_signal_string_to(facade_bind_t *b, uint16_t surface_id,
                                      const char *name, const char *val);
int facade_bind_send_signal_int_to(facade_bind_t *b, uint16_t surface_id,
                                   const char *name, int32_t val);
int facade_bind_send_var_string_to(facade_bind_t *b, uint16_t surface_id,
                                   const char *name, const char *val);
int facade_bind_send_var_int_to(facade_bind_t *b, uint16_t surface_id,
                                const char *name, int32_t val);
int facade_bind_send_var_float_to(facade_bind_t *b, uint16_t surface_id,
                                  const char *name, double val);
int facade_bind_send_var_bool_to(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, int val);

/* Event loop */
int facade_bind_poll(facade_bind_t *b, int timeout_ms);
int facade_bind_drain(facade_bind_t *b);
```
