# Facades — How to Build

A facade is a GUI renderer that displays widget trees from the masque protocol.
It links against `libmasque-face.so` which handles IPC, tree parsing, and var/signal dispatch.

## Architecture

```
masqued spawns facade
    ↓
facade connects to masqued FACE socket
    ↓
facade sends FACE_HELLO (session_id, listen_uri)
    ↓
masqued sends NEW_SURFACE (widget tree bytecode)
    ↓
facade parses tree via callbacks (on_widget, on_prop, on_bind, on_done)
    ↓
facade renders using its toolkit (Raylib, wxWidgets, GTK, etc.)
    ↓
app connects directly to facade's listen_uri
    ↓
app ↔ facade communicate directly (masqued steps aside)
```

## Key Rules

1. **Signals and vars between app and facade do NOT go to masqued.** After handoff, the face library sends signals/vars directly to connected apps via its `app_srv`.

2. **`ipc_client_connect()` expects bare paths**, not `unix://` URIs. The face library strips `unix://` before connecting.

3. **`msg_begin()` puts surface_id in the 3-byte header**, not the payload. Consumers parsing payload must NOT re-read surface_id.

4. **dispatch_signal/dispatch_var compute val_len from remaining payload.** Wire format is `[name_len:2][name][type:1][value...]`. NO val_len field between type and value.

5. **All callbacks receive `surface_id`** — identifies which surface the event is from. One facade can render multiple surfaces.

## Files

| File | Purpose |
|------|---------|
| `masque/src/face/face.h` | Public API: connect, drain, callbacks, send |
| `masque/src/face/face.c` | Core: connect, poll, drain, surface mgmt, send |
| `masque/src/face/face_cmd.c` | MASQUED channel: dispatch commands |
| `masque/src/face/face_data.c` | App channel: accept apps, dispatch signals/vars |
| `masque/src/face/face_tree.c` | Widget tree parser (bytecode → callbacks) |
| `masque/src/face/face_internal.h` | Struct internals |

## Face API (face.h)

```c
/* Connection */
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void                masque_face_disconnect(masque_face_conn_t *f);

/* Lifecycle */
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_close(masque_face_conn_t *f, uint16_t surface_id);

/* Capabilities (set once at startup) */
int masque_face_set_capabilities(masque_face_conn_t *f,
                                  const uint32_t *widgets, uint32_t widget_count,
                                  const uint32_t *props, uint32_t prop_count);

/* Callbacks (surface_id tells you which surface) */
typedef void (*face_widget_fn)(uint16_t surface_id, int32_t widget_type,
                               uint32_t node_id, uint8_t child_count,
                               const uint32_t *child_ids, void *ud);
typedef void (*face_prop_fn)(uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t type,
                             const void *val, uint16_t val_len, void *ud);
typedef void (*face_bind_fn)(uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t bind_type,
                             const char *var_name, void *ud);
typedef void (*face_done_fn)(uint16_t surface_id, void *ud);
typedef void (*face_close_fn)(uint16_t surface_id, void *ud);
typedef void (*face_var_fn)(uint16_t surface_id, uint32_t node_id,
                            int32_t prop_key, uint8_t type,
                            const void *val, uint16_t val_len, void *ud);
typedef void (*face_signal_fn)(uint16_t surface_id, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*face_config_fn)(uint16_t surface_id, uint8_t dialect,
                               const char *content, uint32_t len, void *ud);

int masque_face_on_widget(masque_face_conn_t *f, face_widget_fn fn, void *ud);
int masque_face_on_prop(masque_face_conn_t *f, face_prop_fn fn, void *ud);
int masque_face_on_bind(masque_face_conn_t *f, face_bind_fn fn, void *ud);
int masque_face_on_done(masque_face_conn_t *f, face_done_fn fn, void *ud);
int masque_face_on_close(masque_face_conn_t *f, face_close_fn fn, void *ud);
int masque_face_on_var(masque_face_conn_t *f, face_var_fn fn, void *ud);
int masque_face_on_signal(masque_face_conn_t *f, face_signal_fn fn, void *ud);
int masque_face_on_config(masque_face_conn_t *f, face_config_fn fn, void *ud);

/* Send to app (via app_srv, NOT masqued) */
int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                             const char *name, uint8_t type, const void *val);
int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                          const char *name, uint8_t type, const void *val);

/* Event loop */
int masque_face_poll(masque_face_conn_t *f, int timeout_ms);
int masque_face_drain(masque_face_conn_t *f);
```

## Minimal Facade Template

```c
#include "face.h"

static void on_widget(uint16_t sid, int32_t type, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
    // Build your widget model from type, nid, child_ids
}

static void on_prop(uint16_t sid, uint32_t nid, int32_t key,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
    // Set property on widget by nid
}

static void on_done(uint16_t sid, void *ud) {
    // Tree complete — start rendering
}

static void on_close(uint16_t sid, void *ud) {
    // Surface closed — destroy widgets for this sid only
}

static void on_signal(uint16_t sid, const char *name, uint8_t type,
                       const void *val, uint16_t len, void *ud) {
    // Handle signal from app
}

int main(int argc, char **argv) {
    const char *uri = argv[1];      // --masqued-socket
    uint32_t session_id = atoi(argv[2]); // --session-id

    masque_face_conn_t *face = masque_face_connect(uri, session_id);
    masque_face_on_widget(face, on_widget, NULL);
    masque_face_on_prop(face, on_prop, NULL);
    masque_face_on_done(face, on_done, NULL);
    masque_face_on_close(face, on_close, NULL);
    masque_face_on_signal(face, on_signal, NULL);

    char listen[128];
    snprintf(listen, sizeof(listen), "unix:///tmp/myface-%u.sock", session_id);
    masque_face_hello(face, listen);

    // Wait for tree, then render loop
    while (!done) {
        masque_face_drain(face);
        // render...
    }

    masque_face_disconnect(face);
    return 0;
}
```

## Hot Reload

When masqued re-sends a tree (CMD_RELOAD_BLUEPRINT), the facade receives:
1. `MSG_CLOSE_SURFACE` → `on_close` callback
2. `MSG_NEW_SURFACE` → `on_widget`/`on_prop`/`on_done`

**Facade must handle close + rebuild cycle:**
- Destroy all existing windows in `on_close`
- Reset widget tree state
- Rebuild from scratch on next `MSG_NEW_SURFACE`
- Use idle callback to avoid re-entrancy during tree parse

**Veneer pattern:**
```c
static int g_rebuilding = 0;

void on_close(uint16_t sid, void *ud) {
    destroy_windows_for_surface(sid);
    g_rebuilding = 1;
}

void on_done(uint16_t sid, void *ud) {
    if (g_rebuilding)
        g_idle_add(rebuild_tree, NULL);
}

gboolean rebuild_tree(gpointer data) {
    build_new_windows();
    apply_stylesheet();
    show_all_windows();
    g_rebuilding = 0;
    return FALSE;
}
```

## Multi-Surface

One facade process can render multiple surfaces. Each surface has
its own widget tree, windows, and lifecycle.

**Close callback:** `on_close(surface_id)` — only destroy widgets
for that surface, not all windows.

**Var cache:** per-surface. On reconnect, only that surface's vars
are replayed to the new face_conn.

**Veneer supports up to 64 surfaces** in a single process. Each surface
gets its own `VeneerSurface` with独立 widget tree and windows.

## Thread Safety

`libmasque-face` is thread-safe. Uses `send_lock` and `recv_lock`
mutexes to protect concurrent access:
- `send_lock` protects all IPC send operations
- `recv_lock` protects poll/drain/callback registration
- Callbacks fire under `recv_lock` — safe to call send from callbacks

Facades (veneer, rapture, waxeye) are currently single-threaded
and don't need changes. The library is safe if you add worker threads later.

## Supported Widgets

All facades must handle these opcodes. The full list is in `masque/spec/widgets.master` and generated `opcodes.h`.

Core layout: App(2), Window(3), Box(5), Grid(29), ScrolledViewport(7)
Content: Label(6), Button(18), Entry(14), TextArea(15), Image(11), Link(13), Markdown(35)
Input: Checkbox(19), Radio(20), ComboBox(21), Slider(17), Stepper(16), FilePicker(30)
Feedback: ProgressBar(22), StatusBar(28), Separator(12)
Navigation: Notebook(8), MenuBar(23), Menu(24), MenuItem(25), Toolbar(26), ToolItem(27)
Windows: Dialog(31) — renders as a sub-window or overlay panel
Display: Emoji(32), Title(33)
Container: Expander(34) — collapsible section

## Exiting

When the user closes a window, the facade MUST send an `"exit"` signal to the
app before disconnecting. The app owns the session lifecycle — not the facade.

**Facade responsibility:**
1. User closes window → toolkit destroy callback fires
2. Facade sends `masque_face_send_signal_string(face, surface_id, "exit", NULL)`
3. Facade calls toolkit shutdown (e.g. `gtk_main_quit`, `CloseWindow`)
4. Facade calls `masque_face_disconnect(face)`

**App responsibility:**
1. App registers handler for `"exit"` signal
2. App sets `g_running = 0` to break its main loop
3. App cleans up and exits

**Why:** The facade is a renderer, not an app. It must not decide when to quit
the session. The app may have cleanup to do, other windows to manage, or may
want to ignore the close. Sending a signal gives the app control.

## Building

```bash
cd facades/myface
make
```

The Makefile should link against:
- `-lmasque-face` (in `~/.masque/lib/`)
- `-lipc` (in `masque/src/com/`)
- `-lnng -lpthread` (in `nng/build/`)
- Your toolkit libraries

## Existing Facades

| Facade | Toolkit | Location |
|--------|---------|----------|
| rapture | Clay + Raylib | `facades/rapture/` |
| veneer | GTK3 (native) | `facades/veneer/` |
| waxeye | wxWidgets (C++) | `facades/waxeye/` |
| dandy | HTML + WebSocket | `facades/dandy/` |
