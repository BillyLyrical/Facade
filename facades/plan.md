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

/* Callbacks (global — surface_id tells you which surface) */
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
typedef void (*face_var_fn)(uint16_t surface_id, uint32_t node_id,
                            int32_t prop_key, uint8_t type,
                            const void *val, uint16_t val_len, void *ud);
typedef void (*face_signal_fn)(uint16_t surface_id, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);

int masque_face_on_widget(masque_face_conn_t *f, face_widget_fn fn, void *ud);
int masque_face_on_prop(masque_face_conn_t *f, face_prop_fn fn, void *ud);
int masque_face_on_bind(masque_face_conn_t *f, face_bind_fn fn, void *ud);
int masque_face_on_done(masque_face_conn_t *f, face_done_fn fn, void *ud);
int masque_face_on_var(masque_face_conn_t *f, face_var_fn fn, void *ud);
int masque_face_on_signal(masque_face_conn_t *f, face_signal_fn fn, void *ud);

/* Send to app (via app_srv, NOT masqued) */
int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                             const char *name, uint8_t type, const void *val);
int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                          const char *name, uint8_t type, const void *val);

/* Typed convenience wrappers */
int masque_face_send_signal_string(masque_face_conn_t *f, uint16_t surface_id,
                                    const char *name, const char *val);
int masque_face_send_var_string(masque_face_conn_t *f, uint16_t surface_id,
                                 const char *name, const char *val);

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

## Supported Widgets

All facades must handle these opcodes. The full list is in `masque/spec/widgets.master` and generated `opcodes.h`.

Core layout: App(2), Window(3), Box(5), Grid(29), ScrolledViewport(7)
Content: Label(6), Button(18), Entry(14), TextArea(15), Image(11), Link(13)
Input: Checkbox(19), Radio(20), ComboBox(21), Slider(17), Stepper(16), FilePicker(30)
Feedback: ProgressBar(22), StatusBar(28), Separator(12)
Navigation: Notebook(8), MenuBar(23), Menu(24), MenuItem(25), Toolbar(26), ToolItem(27)
Windows: Dialog(31) — renders as a sub-window or overlay panel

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

**What NOT to do:**
- Facade must NOT call `exit()` or toolkit quit directly without sending the signal first
- App must NOT assume the facade is dead after receiving `"exit"` — the facade still
  needs to disconnect cleanly
- Facade must NOT send `"exit"` when the app closes a single sub-window while other
  windows remain open (only when the session is ending)

**Existing facade behavior:**

| Facade | Exit signal | Toolkit quit |
|--------|-------------|-------------|
| rapture | sends `"exit"` before `Clay_Raylib_Close()` | WindowShouldClose loop ends |
| veneer | sends `"exit"` in destroy callback, then `gtk_main_quit()` | All windows destroyed |
| waxeye | TODO | Exits without signal |

## Hot Reload (added 2026-07-14)

Masqued can re-send the widget tree at runtime (CMD_RELOAD_BLUEPRINT).
The facade must handle a close + rebuild cycle without restarting.

**Sequence:**
1. masqued sends `MSG_CLOSE_SURFACE(surface_id)`
2. Facade destroys widgets/windows for that surface
3. masqued sends `MSG_NEW_SURFACE(surface_id)` with new tree
4. Facade rebuilds from scratch

**Face library API:**
```c
/* Register close callback (call before hello) */
masque_face_on_close(face, on_close, user_data);

void on_close(uint16_t surface_id, void *ud) {
    /* Destroy all windows for this surface_id */
    /* Reset widget tree state */
    /* Do NOT disconnect from masqued */
}
```

**Veneer pattern (GTK3):**
- `on_close`: destroy windows, reset tree, set `g_rebuilding` flag
- `on_done`: if rebuilding, schedule rebuild via `g_idle_add(rebuild_tree)`
- `rebuild_tree`: build new widgets, apply stylesheet, show windows
- Skip exit signal during rebuild (don't quit gtk_main)

**Key constraint:** veneer is single-surface. One facade process renders
one surface at a time. Multiple surfaces need multiple facade processes.

## Session/Surface Model (Phase 1, 2026-07-14)

See `masque/todo/session_model.md` for full proposal.

**Current data model:**
```
Session (auth boundary)
├── App connection (one socket)
├── Identity, admin flag
├── Surface[] (array, grows dynamically)
│   ├── Surface 1: face, blueprint, lifecycle
│   ├── Surface 2: ...
│   └── Surface N: ...
```

**What this means for facades:**
- Each `MSG_NEW_SURFACE` carries its own stylesheet
- `on_close` receives `surface_id` — only destroy that surface's widgets
- Multiple surfaces = multiple windows, independent lifecycles
- App can open/close surfaces without killing the session

**Future phases:**
- Phase 2: App sends multiple REGISTER calls, each creates a surface
- Phase 3: Static mode (broker serves trees directly, no app process)
- Phase 4: Light mode (one app, N surfaces, per-surface var routing)

## Thread Safety (from threadsafe.md)

**Status:** Proposal, needed by Phase 4.

**Current:** libmasque-face is single-threaded. No locking.
libmasque-bind is single-threaded. Concurrent access crashes.

**Proposed:** Separate send/recv locks in libmasque-bind:
- `send_lock` protects IPC send operations
- `recv_lock` protects poll/dispatch/callback registration
- Lock order: recv → send (never reversed)
- Callbacks can safely call send (recv held, send acquired)

**When to implement:** Before Phase 4. Can be incremental:
1. Add `pthread_mutex_t` fields to structs
2. Wrap send operations
3. Wrap receive/dispatch
4. Test with helgrind

**Performance:** ~20ns/lock. Negligible overhead.

## Multi-Surface (Phase 2, 2026-07-14)

One app can register multiple surfaces. Each surface gets its own
facade process, its own widget tree, its own stylesheet.

**Wire protocol:** surface_id in every message header routes to
the correct surface. No protocol changes needed.

**App registers multiple blueprints:**
```
HELLO → session_id
REGISTER("main")    → OK_SURFACE(sid=1, uri1) → facade 1
REGISTER("info")    → OK_SURFACE(sid=2, uri2) → facade 2
```

**Facade receives per-surface messages:**
- `MSG_NEW_SURFACE(sid=1)` → build window 1
- `MSG_NEW_SURFACE(sid=2)` → build window 2
- `MSG_CLOSE_SURFACE(sid=1)` → destroy window 1 only

**Close callback:** `on_close(surface_id, ud)` — facade must only
destroy widgets for that surface, not all windows.

**Var cache:** per-surface. On reconnect, only that surface's vars
are replayed to the new face_conn.

**Bind library:**
- `masque_bind_send_var_to(b, surface_id, ...)` — explicit targeting
- `masque_bind_close_surface(b, surface_id)` — close one window
- `masque_bind_surface_count/at` — enumerate all surfaces
- Multiple face connections tracked in `surfaces[]` array

**Fonzie test:** two windows (font selector + info panel). Selecting
a font sends info to the info window via `send_var_to`.
