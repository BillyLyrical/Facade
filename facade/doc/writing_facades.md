# Face Developer Guide

Practical guide for building Facade faces. Read `face.md` for the
`libfacade-face` API reference. This document covers architecture,
patterns, and lessons learned from veneer (GTK3) and flintlock (FLTK).

## What a Face Does

A face renders Facade blueprints into native widgets. It receives
a widget tree from facaded, builds native widgets, handles user
interaction, and sends signals/vars back to apps.

```
facaded ──NEW_SURFACE──▶ face ──builds──▶ native widgets
                           │                     │
                           │◀──user clicks───────│
                           │
                           ──SIGNAL──▶ app
```

The face never knows what the app does. It renders structure and
forwards events. This separation is the core of Facade.

## Face Packages

A face is a **package**, not a bare binary. `tools/update.sh` installs
each face whole to `$FACADE_HOME/faces/<face>/`:

```
$FACADE_HOME/faces/<face>/
├── <face>          the binary
├── styles/         selectable skins (shipped on install, user-edited in place)
└── …               any runtime assets (dandy: index.html, style.css, client.js)
```

`~/bin/<face>` is only a symlink into the package (a PATH shim). Resolve
assets from the **real** executable path — `dirname(/proc/self/exe)` follows
the symlink to the package dir:

```c
char exe[512];
ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
exe[n] = '\0';
char *slash = strrchr(exe, '/');
if (slash) *slash = '\0';          /* exe is now the package dir */
```

A bare binary dropped in `~/bin` cannot find its assets (docroot would be
`~/bin`) — that is why the install is a package + symlink.

`styles/` is **the** styles dir: there is no separate user library.
Skinned names live there from install; users edit those files in place
(and `update.sh` installs with no-clobber, so edits survive — ship new
skins as **new filenames** rather than mutating existing ones). Faces with
a name resolver (`--theme NAME`, `theme=NAME`) read their skins from the
package `styles/` dir; everything else takes explicit style paths
(`CMD_SET_STYLE`).

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   facaded   │────▶│   FACE      │◀────│   App       │
│  (broker)   │     │  (face)   │     │  (logic)    │
│             │     │  libface    │     │  libbind    │
└─────────────┘     └─────────────┘     └─────────────┘
```

Two IPC channels:
1. **Command channel**: facaded → face (INIT, NEW_SURFACE, CLOSE, VAR_SET, CONFIG)
2. **Data channel**: app ↔ face (signals, vars after handoff)

## Lifecycle

```
1. facade_face_connect(uri, session_id)
2. facade_face_hello(stem_or_uri)  /* "veneer" → $FACADE_HOME/sock/; or full URI */
3. facade_face_on_widget(f, on_widget, ud)
4. facade_face_on_prop(f, on_prop, ud)
5. facade_face_on_done(f, on_done, ud)
6. facade_face_on_close(f, on_close, ud)   /* for hot reload */
7. facade_face_on_var(f, on_var, ud)
8. facade_face_on_signal(f, on_signal, ud)
9. facade_face_on_config(f, on_config, ud)
10. facade_face_wait_for_tree(f, timeout_ms)  /* recommended for startup */
11. [event loop: facade_face_drain()]
12. facade_face_disconnect()
```

Key: register callbacks **before** calling `hello()`. The tree arrives
as a stream of `on_widget` + `on_prop` callbacks, then `on_done`.

### Startup: use facade_face_wait_for_tree()

**Do NOT hand-roll the startup wait loop.** There are timing subtleties
between `on_done`, idle callbacks (e.g. `g_idle_add`), and the main event
loop (`gtk_main`) that cause crashes when done incorrectly. The helper
handles this correctly:

```c
int got_tree = facade_face_wait_for_tree(f, 2000);
if (got_tree <= 0) {
    log_error("no tree received");
    facade_face_disconnect(f);
    return 1;
}
/* Safe to build widgets now */
build_widgets(f);
/* Topology A: (session_id, surface_id) — never surface alone */
facade_face_ready(f, session_id, surface_id);
```

Build against the installed C SDK:

```bash
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myface myface.c $(pkg-config --cflags --libs facade-face)
```

```c
#include <facade/facade-face.h>
```

## State Machine (Internal)

The face library has a table-driven state machine (`sm_t` in
`facade_face_client`). You never touch it — it runs internally in
`drain_cmd()`. States: DEAD → WAITING → READY → RENDERING → CLOSING.

Invalid transitions are logged and ignored. You can't corrupt state.

If you need to check the face state (rare), use `sm_state(&f->sm)`.
But typically you don't need to — the callbacks fire at the right times.

## Building the Widget Tree

The tree arrives as callbacks, not a data structure. Build your
native widget tree as callbacks fire.

### Callback Order

```
on_widget(surface_id, WIDGET_WINDOW, node=1, children=[2,3])
on_prop(surface_id, node=1, PROP_TITLE, "My App")
on_prop(surface_id, node=1, PROP_WIDTH, 800)
on_widget(surface_id, WIDGET_BOX, node=2, children=[4,5])
on_prop(surface_id, node=2, PROP_ORIENTATION, "vertical")
on_widget(surface_id, WIDGET_LABEL, node=3, children=[])
on_prop(surface_id, node=3, PROP_TEXT, "Hello")
on_done(surface_id)
```

Widgets arrive top-down. Properties arrive interleaved with widgets.
Use `on_done` to finalize (send `FACE_READY`).

**All callbacks receive `surface_id`** — the **session-local** window
index. One face process renders **many sessions' surfaces** (the mature
install is one face for most apps).

**Always key face state by `(session, surface)`, never `surface` alone.**
Session A’s window 1 and session B’s window 1 are different windows.
A flat `surface_id` map will cross-wire them (empty lists, wrong app’s
OK_SURFACE). u8 is the per-session index size, not a face-wide id.

Your face must work in both production shapes: **one shared face** for a
whole busy desktop (many sessions at once), and **one of many faces**
(the user may run veneer + flintlock + dandy + third-party concurrently).
Either way the table key is `(session, surface)`. Face type is not part
of the window id — the same pair can move to another face on switch.

### Dispatch Tables

Don't use switch statements for widget dispatch. Use an
opcode-indexed jump table:

```c
typedef GtkWidget* (*WidgetFn)(VeneerWidget *w, VeneerCtx *ctx);

static WidgetFn dispatch[WIDGET_MARKDOWN + 1] = {
    [WIDGET_WINDOW]  = w_window,
    [WIDGET_BOX]     = w_box,
    [WIDGET_LABEL]   = w_label,
    [WIDGET_BUTTON]  = w_button,
    /* ... */
};

GtkWidget *widget_build(VeneerWidget *w, VeneerCtx *ctx) {
    if (w->type >= 0 && w->type <= WIDGET_MARKDOWN && dispatch[w->type])
        return dispatch[w->type](w, ctx);
    return NULL;
}
```

**Keep the array size in sync with opcodes.h.** When new widgets are
added (check `WIDGET_*` constants), expand the dispatch table and
update the bounds check. Same pattern for render tables in other
faces (flintlock uses `RenderFn`).

Adding a new widget: write the function, add one table entry. No
scanning, no string comparison.

## Property Handling

### Veneer: Opcode-Indexed Jump Table

With many properties, if/else chains are unwieldy. Veneer uses a
property handler jump table (retained-mode faces read props in a
table; immediate-mode faces read them during render):

```c
typedef void (*PropHandler)(VeneerWidget *w, GtkWidget *gtk);

static PropHandler prop_handlers[PROP_TABLE_SIZE] = {
    [PROP_TOOLTIP]       = ph_tooltip,
    [PROP_BOLD]          = ph_bold,
    [PROP_ITALIC]        = ph_italic,
    [PROP_STRIKETHROUGH] = ph_strikethrough,
    [PROP_MUTED]         = ph_muted,
    [PROP_HEFT]          = ph_heft,
    [PROP_ALIGNMENT]     = ph_alignment,
    [PROP_MARGIN]        = ph_margin,
};

static void apply_properties(VeneerWidget *w, GtkWidget *gtk) {
    for (int i = 0; i < w->prop_count; i++) {
        int32_t key = w->props[i].key;
        if (key >= 0 && key < PROP_TABLE_SIZE && prop_handlers[key])
            prop_handlers[key](w, gtk);
    }
}
```

O(1) dispatch per property. Adding a new property: write one
handler function, add one table entry.

### Universal vs Widget-Specific Properties

**Universal properties** (applied to all widgets via jump table):
tooltip, alignment, margin, bold, italic, strikethrough, muted, heft

**Widget-specific properties** (handled in widget builder):
text (Label), options (ComboBox), placeholder (Entry), etc.

Split: universal properties go through `apply_properties()`.
Widget-specific properties go in the `w_<widget>()` function.

### Immediate-mode faces: inline property reads

Immediate-mode faces read properties during the render pass,
directly in each `r_<widget>()` function:

```c
static void r_label(FlintWidget *w) {
    const char *text = flint_get_str(w, PROP_TEXT, "");
    /* draw label using text + current style */
}
```

No separate property handler table — properties are consumed where
they're used.

## Handling Stylesheets

Facade delivers stylesheets via the `on_config` callback. Format
depends on dialect:

| Dialect | Value | Format |
|---------|-------|--------|
| NONE | 0 | No stylesheet |
| FACADE_KV | 1 | `key = value` lines |
| CSS | 2 | Standard CSS |
| QSS | 3 | Qt StyleSheet |

### Each Face Has Its Own Style System

A face does **not** have to follow another face's styling schema.
Veneer's GTK CSS conventions are veneer's; dandy's `mw-*` classes
and `:root` tokens are dandy's. There is no shared cross-face style
contract — only the widget properties in the spec.

The one constraint: **the style source must be a text file.** The
broker has to be able to read it, cache it in the db, and send it
to the face as a string (`MSG_CONFIG` → `on_config`). Anything the
broker can't load as text can't enter that pipeline.

So a face is free to define its own classes, variables, and layout
rules — as long as the deliverable is a text string the broker can
store and forward. dandy, for example:

- `style.css` — base widget rules (`mw-*` classes) with design
  tokens in `:root`
- `styles/<name>.css` — themes that only override tokens
  (`--theme NAME`, resolved by the face itself)
- session CSS from the broker, injected into the page as a
  `<style>` element and replayed on reload

### GTK CSS

Veneer applies CSS via `GtkCssProvider`:

```c
GtkCssProvider *provider = gtk_css_provider_new();
gtk_css_provider_load_from_data(provider, content, len, NULL);
gtk_style_context_add_provider_for_screen(
    gdk_screen_get_default(),
    GTK_STYLE_PROVIDER(provider),
    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
```

### Hot Reload

Stylesheets can arrive at any time via MSG_CONFIG. The face
must re-apply without restarting. For GTK, replace the CSS
provider content. For Qt, call `setStyleSheet()`.

## User Zoom (Ctrl+Wheel)

Faces that **can scale their own type** SHOULD honour
Ctrl+mouse-wheel as **user zoom**: a scale factor over the
stylesheet's base `font_size`, not a new value of `font_size`.
The app's blueprint is untouched; zoom is presentation, like
window placement.

Ctrl+wheel is the universal desktop convention (Firefox, Chrome,
VS Code). Shift+wheel is horizontal scroll in browsers — do not
use it for zoom.

If the face cannot rescale its text (fixed cell grid, external
renderer that owns the type), it ignores the gesture. Silence is
fine — half-working zoom is not.

**Scope is the surface** (window K of session S). One dense debug
window must not shrink every other window in the session.
Zoom does not survive `CMD_SWITCH_FACE`.

| | |
|---|---|
| Gesture | Ctrl + wheel up/down (only if the face can zoom) |
| Meaning | scale = 0.5 … 3.0, step ~1.1× per notch |
| Store | `surface_id → zoom` in the face (default 1.0) |
| Seed | new surfaces may inherit the session's last zoom |
| Persist | optional; `[face] zoom` in `~/.facade/config` is the factory default only |
| Apply | multiply the stylesheet base size (GTK CSS, WebKit zoom level, …) |

**Window size follows zoom, both ways.** Toolkits grow a toplevel
when content outgrows it, but they do not shrink it — leave the
frame alone and zoom-out husks the window at its previous extent.
After the type is rescaled, snap the window to its new natural
size: zoom-in grows, zoom-out shrinks. Skip the snap when the
window is maximized or fullscreen, and never exceed the work
area.

**Not a widget or property.** Do not add `zoom` to the spec or send
it as a Var. If it were a Var, the app could lock or fight the
user's reading size — that violates "the user is sovereign."

**TUIs are not automatically exempt.** A TUI face that draws its
own type (own font atlas / cell renderer) can and should zoom the
same way. A TUI that is a thin passthrough to a terminal emulator
cannot — the terminal owns the type size, so the face ignores
Ctrl+wheel and the human zooms the terminal instead.

Stylesheet hot-reload must re-apply at the **current** zoom, not
reset to 1.0.

## Handling Signals and Vars

### Sending to Apps

All faces use the same `libfacade-face` API:

```c
/* Signal: user interaction (button click, selection change) */
facade_face_send_signal_string(f, sid, "clicked", "ok");
facade_face_send_signal_int(f, sid, "count", 42);
facade_face_send_signal_none(f, sid, "refresh");

/* Var: update bound widget property */
facade_face_send_var_string(f, sid, "label", "Hello");
facade_face_send_var_int(f, sid, "count", 42);
facade_face_send_var_float(f, sid, "ratio", 3.14);
facade_face_send_var_bool(f, sid, "enabled", 1);
```

### Receiving from Apps

The `on_var` callback fires when an app updates a bound property.
Each face stores widget references differently:

**Veneer:** Flat array lookup by node_id → `GtkWidget *gtk`
```c
void on_var(uint16_t sid, uint32_t node_id, int32_t pkey,
            uint8_t type, const void *val, uint16_t val_len, void *ud) {
    VeneerWidget *w = veneer_find(&tree, node_id);
    if (w && w->gtk) {
        if (pkey == PROP_TEXT && type == TAG_STRING)
            gtk_label_set_text(GTK_LABEL(w->gtk), (const char *)val);
    }
}
```

**Immediate-mode:** Flat array lookup by node_id → `FlintWidget`, re-render next frame
```c
void on_var(uint16_t sid, uint32_t node_id, int32_t pkey,
            uint8_t type, const void *val, uint16_t val_len, void *ud) {
    FlintWidget *w = flint_find(&tree, node_id);
    if (w) {
        if (pkey == PROP_TEXT && type == TAG_STRING)
            flint_set_str(w, pkey, (const char *)val);
        /* re-render next frame */
    }
}
```

## Handling Capture Requests

Apps can request a picture of a surface (`facade_bind_capture_surface()`)
or a text snapshot (`facade_bind_capture_text()`). Both are optional:
a face that registers no handler gets an automatic `len = 0` reply
("unsupported") — do not add a no-op just to satisfy the protocol.

### Image capture (PNG)

Request: `CMD_CAPTURE_REQUEST` on the command/data channel.

The face must:
1. Look up the surface by `surface_id` from the header
2. Capture what the user sees (native pixels, or text→PNG for TUIs)
3. Encode to PNG
4. Send `CMD_CAPTURE_IMAGE` with `[u32 len][bytes]` payload
5. On failure or unsupported: send `CMD_CAPTURE_IMAGE` with `len = 0`

PNG stays an image. Tools that expect a picture always get a picture.

### Text capture (plain grid)

Request: `CMD_CAPTURE_TEXT_REQUEST`. Reply: `CMD_CAPTURE_TEXT` with
`[u32 len][bytes]` — UTF-8, no NUL required, `len = 0` means unsupported.

Payload is a **plain character grid** of the rendered surface:
- UTF-8 lines, one per screen row, `'\n'` separated (no trailing colour codes)
- **Includes chrome** — tab strip, help line, decorations. Capture is
  "what the user sees", not a widget-tree dump. Mismatch here produces
  heisenbugs in agent loops that screenshot then click.
- **No ANSI / no colours.** Colour and style live in the PNG path. A
  caller who needs colour asks for an image.

TUI faces (pewter) snapshot the terminal grid. Pixel faces may reply
`len = 0`, or later offer a text projection of the widget tree if a
use case appears.

### Face API

```c
/* Image: existing */
facade_face_on_capture(f, on_capture, ud);
facade_face_send_capture_image(f, session_id, surface_id, png, png_len);

/* Text: parallel */
facade_face_on_capture_text(f, on_capture_text, ud);
facade_face_send_capture_text(f, session_id, surface_id, text, text_len);
```

App side: `facade_bind_capture_surface()` (PNG) and
`facade_bind_capture_text()` (UTF-8 grid). Both callbacks deliver
`len = 0` on failure.

pewter implements both: the text grid is the terminal contents; the PNG
is that same grid rasterised (embedded font + stylesheet colours) so
image-only tools still see a faithful, coloured screen.

See `capture.md` for wire format and per-face implementation details.

## Multi-Surface

One face process can render multiple surfaces. Each surface gets
its own widget tree, its own windows, its own lifecycle.

### How It Works

1. App registers multiple blueprints → multiple surfaces
2. Each surface gets its own `MSG_NEW_SURFACE` with unique surface_id
3. Face builds separate widget trees for each surface
4. Vars/signals are routed by surface_id

### Close / Hide / Prompt Callbacks

| Callback | When | You must |
|---|---|---|
| `on_close` | Broker destroy (`CMD_CLOSE` / `SURFACE_GONE`) | Destroy that surface's widgets only |
| `on_close_ack` | Final confirm (`CLOSE_ACK`) | Full cleanup / process may exit |
| `on_hide` | `CMD_HIDE_SURFACE` (reload/swap) | **Hide** widgets; do **not** send `CMD_CLOSE` |
| `on_prompt_reopen` | `CMD_PROMPT_REOPEN` | Show Because dialog; answer OK / Force Close |

```c
void on_close(uint16_t surface_id, void *ud) {
    /* Destroy only this surface's windows */
}

void on_hide(uint16_t surface_id, uint8_t reason, void *ud) {
    /* gtk_widget_hide / MinimizeWindow / etc. Keep the slot. */
}

void on_prompt_reopen(uint16_t sid, uint8_t reason, uint32_t remaining,
                      const char *text, void *ud) {
    /* Dialog: text + [OK] / [Force Close] */
    if (user_ok)
        facade_face_reopen_ok(face, sid);   /* unhide first */
    else {
        /* destroy windows */
        facade_face_force_close(face, sid);
    }
}
```

### Window Close (User Clicks X) — Hide First

Desktop expectation: the window disappears immediately. Destroy waits
for facaded.

1. **Intercept `delete-event`** (GTK) — hide, do not destroy.
2. **`facade_face_close(face, sid)`** — sends `CMD_CLOSE(USER_CLOSED)`.
3. **Wait for `CLOSE_ACK` / `SURFACE_GONE`** — then destroy widgets.
4. **`on_done` after reload** — show the new tree.

```c
static gboolean on_delete_event(GtkWidget *w, GdkEvent *e, gpointer ud) {
    (void)e;
    VeneerSurface *surf = ud;
    gtk_widget_hide(w);
    facade_face_close(face, surf->id);
    return TRUE; /* do not destroy yet */
}
```

**Don't kill the process when sending `CMD_CLOSE`.** Wait for
`CLOSE_ACK` (or let `face_kill_ms` handle a hung broker).

**The SM prevents double-close.** A second close while CLOSING is
rejected. No manual `closing` flag.

### GTK signal ordering: delete-event before destroy

`delete-event` fires *before* `destroy`. By the time `destroy` runs, GTK has
already started tearing down the widget tree. For protocol messages that need
the widget alive (e.g., waiting for CLOSE_ACK), use `delete-event` and return
TRUE to block destruction. For simple cleanup with no round-trip, `destroy`
is fine. Getting this backwards means your ACK handler touches freed widgets.

### Re-Entrant Tree Build (REPLACING)

Hot reload / swap: `on_hide` → `NEW_SURFACE` → `on_done` (show).

1. `on_hide` → hide windows (keep widgets until new tree)
2. `on_widget`/`on_prop` → build new tree
3. `on_done` → show windows (and `render_show` if minimized)

Don't rebuild inline during callback dispatch — use an idle/timer
callback (GTK) to avoid re-entrancy.

### Veneer Pattern (GTK3)

```c
static int g_rebuilding = 0;

void on_close(uint16_t sid, void *ud) {
    /* destroy windows for sid */
    g_rebuilding = 1;
}

void on_done(uint16_t sid, void *ud) {
    if (g_rebuilding)
        g_idle_add(rebuild_tree, NULL);  /* schedule idle */
}

gboolean rebuild_tree(gpointer data) {
    /* build new windows, apply style, show all */
    g_rebuilding = 0;
    return FALSE;  /* remove idle handler */
}
```

## Thread Safety

Normative contracts: [`concurrency.md`](concurrency.md) (C1 thread / C2 re-enter / C3 instance).

**Both `libfacade-face` and `libfacade-bind`:**
- **Send** from any thread (`send_lock`).
- **Poll / drain / registration** on one owner thread (`recv_lock`).
- Lock order: recv → send (never reversed).
- Callbacks may **send**; they must **not** re-enter poll/drain
  (`FACADE_*_ERR_REENTRANT`).
- Concrete faces stay single-threaded on the toolkit thread.

## Adding New Widgets

### Spec Pipeline

1. Create `facade/spec/Widgets.d/W<NNNN>-<Name>.spec`
2. Run from `facade/`:
   ```bash
   perl tools/make_master_spec.pl
   perl tools/compile_spec.pl
   perl tools/make_validate.pl
   ```
3. Implement `w_<name>()` in your face
4. Add to dispatch table

### Face Implementation

**Veneer (retained mode):**
```c
static GtkWidget *w_mywidget(VeneerWidget *w, VeneerCtx *ctx) {
    const char *text = veneer_get_str(w, PROP_TEXT, "");
    GtkWidget *widget = /* create native widget */;
    apply_properties(w, widget);
    return widget;
}

/* In dispatch table: */
[WIDGET_MYWIDGET] = w_mywidget,
```

**Immediate mode:**
```c
static void r_mywidget(FlintWidget *w) {
    const char *text = flint_get_str(w, PROP_TEXT, "");
    /* draw widget using text; size from props / layout */
}

/* In render_table_default: */
[WIDGET_MYWIDGET] = r_mywidget,
```

## Adding New Properties

### Spec Pipeline

1. Create `facade/spec/properties.d/P<NNNN>-<name>.spec`
2. Add name to widget spec's `properties(...)` list
3. Run the pipeline (same 3 tools above)
4. Add handler + jump table entry in your face

### Face Implementation

**Veneer:** Add a handler function + jump table entry:
```c
static void ph_myprop(VeneerWidget *w, GtkWidget *gtk) {
    /* Check widget type, read value, apply */
}

/* In prop_handlers table: */
[PROP_MYPROP] = ph_myprop,
```

**Immediate mode:** Read the property inline in the render function:
```c
static void r_mywidget(FlintWidget *w) {
    int32_t myprop = flint_get_bool(w, PROP_MYPROP, 0);
    /* Use myprop when laying out this widget */
}
```

## Common Pitfalls

### Zombie Processes

If the face crashes, facaded spawns a new one. The old process
becomes a zombie until facaded calls `wait()`. If you see zombies,
check your signal handlers and main loop exit conditions.

### Stale Shared Libraries

After rebuilding `libfacade-face.so` or `libipc.a`, copy to
`~/.facade/lib/`:

```bash
cp facade/lib/*.so ~/.facade/lib/
```

Otherwise the face loads the old version and gets undefined
symbol errors.

### EINTR in Event Loops

`poll()` returns -1 with errno=EINTR when a signal is delivered.
Handle it by retrying:

```c
int n = poll(&pfd, 1, timeout_ms);
if (n < 0) {
    if (errno == EINTR) continue;
    break;  /* real error */
}
```

### Thread Safety

See [`concurrency.md`](concurrency.md). Send is multi-thread safe; poll/drain
and callbacks stay on the owner (UI) thread. Worker threads may send only.
Current faces are single-threaded and need no changes.

### Multiple Faces

Don't start veneer manually in test scripts AND let facaded spawn
one. Two faces fighting over the same socket path causes
`FACE_HELLO: unknown session` errors. Let facaded manage spawning.

### Hot Reload Re-Entrancy

Don't rebuild the widget tree inline during callback dispatch.
Schedule the rebuild via an idle callback (GTK) or equivalent.
Otherwise you'll hit re-entrancy issues when `on_done` fires
while you're still processing `on_widget` callbacks.

## Testing

### squiz (Preview Tool)

`squiz` renders a blueprint to a preview window without facaded:

```bash
facade/src/squiz/squiz -b my_blueprint.face -f /path/to/veneer
```

Validates parsing, emits the tree, launches the face, renders.
Use for quick iteration on widget/property implementation.

### Manual Testing

1. Start facaded: `FACADE_HOME=tests/tmp/.face facaded`
2. Start your face (or let facaded spawn it)
3. Start an app: `FACADE_HOME=tests/tmp/.face app_binary`
4. Check logs: `tests/tmp/.facade/log/`

## Reference

- `face.md` — libface API reference
- `ipc_flow.md` — IPC protocol, message types
- `all_widgets.md` — Widget catalog, property tables
- `spec/plan.md` — Spec pipeline, adding widgets/properties
- `faces/veneer/` — GTK3 reference implementation (retained mode)
- `faces/flintlock/` — FLTK implementation (immediate mode)
