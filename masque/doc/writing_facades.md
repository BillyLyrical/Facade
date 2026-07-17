# Facade Developer Guide

Practical guide for building Masque facades. Read `face.md` for the
`libmasque-face` API reference. This document covers architecture,
patterns, and lessons learned from veneer (GTK3) and rapture (Clay/Raylib).

## What a Facade Does

A facade renders Masque blueprints into native widgets. It receives
a widget tree from masqued, builds native widgets, handles user
interaction, and sends signals/vars back to apps.

```
masqued ──NEW_SURFACE──▶ facade ──builds──▶ native widgets
                           │                     │
                           │◀──user clicks───────│
                           │
                           ──SIGNAL──▶ app
```

The facade never knows what the app does. It renders structure and
forwards events. This separation is the core of Masque.

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   masqued   │────▶│   FACE      │◀────│   App       │
│  (broker)   │     │  (facade)   │     │  (logic)    │
│             │     │  libface    │     │  libbind    │
└─────────────┘     └─────────────┘     └─────────────┘
```

Two IPC channels:
1. **Command channel**: masqued → facade (INIT, NEW_SURFACE, CLOSE, VAR_SET, CONFIG)
2. **Data channel**: app ↔ facade (signals, vars after handoff)

## Lifecycle

```
1. masque_face_connect(uri, session_id)
2. masque_face_hello(listen_uri)
3. masque_face_on_widget(f, on_widget, ud)
4. masque_face_on_prop(f, on_prop, ud)
5. masque_face_on_done(f, on_done, ud)
6. masque_face_on_close(f, on_close, ud)   /* for hot reload */
7. masque_face_on_var(f, on_var, ud)
8. masque_face_on_signal(f, on_signal, ud)
9. masque_face_on_config(f, on_config, ud)
10. masque_face_wait_for_tree(f, timeout_ms)  /* recommended for startup */
11. [event loop: masque_face_drain()]
12. masque_face_disconnect()
```

Key: register callbacks **before** calling `hello()`. The tree arrives
as a stream of `on_widget` + `on_prop` callbacks, then `on_done`.

### Startup: use masque_face_wait_for_tree()

**Do NOT hand-roll the startup wait loop.** There are timing subtleties
between `on_done`, idle callbacks (e.g. `g_idle_add`), and the main event
loop (`gtk_main`) that cause crashes when done incorrectly. The helper
handles this correctly:

```c
int got_tree = masque_face_wait_for_tree(f, 2000);
if (got_tree <= 0) {
    log_error("no tree received");
    masque_face_disconnect(f);
    return 1;
}
/* Safe to build widgets now */
build_widgets(f);
masque_face_ready(f, surface_id);
```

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

**All callbacks receive `surface_id`** — this identifies which surface
the event is from. One facade process can render multiple surfaces.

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
facades (rapture uses `RenderFn`).

Adding a new widget: write the function, add one table entry. No
scanning, no string comparison.

## Property Handling

### Veneer: Opcode-Indexed Jump Table

With many properties, if/else chains are unwieldy. Veneer uses a
property handler jump table (rapture reads props inline in render
functions since Clay is immediate-mode):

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

### Rapture: Inline Property Reads

Rapture uses Clay's immediate-mode rendering. Properties are read
directly in each `r_<widget>()` render function:

```c
static void r_label(RaptureWidget *w) {
    const char *text = rapture_get_str(w, PROP_TEXT, "");
    Clay_String ct = { .chars = text, .length = strlen(text) };
    CLAY(CLAY_IDI("label", w->id), { /* layout config */ }) {
        CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ /* style */ }));
    }
}
```

No separate property handler table — properties are consumed where
they're used.

## Handling Stylesheets

Masque delivers stylesheets via the `on_config` callback. Format
depends on dialect:

| Dialect | Value | Format |
|---------|-------|--------|
| NONE | 0 | No stylesheet |
| MASQUE_KV | 1 | `key = value` lines |
| CSS | 2 | Standard CSS |
| QSS | 3 | Qt StyleSheet |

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

Stylesheets can arrive at any time via MSG_CONFIG. The facade
must re-apply without restarting. For GTK, replace the CSS
provider content. For Qt, call `setStyleSheet()`.

## Handling Signals and Vars

### Sending to Apps

All facades use the same `libmasque-face` API:

```c
/* Signal: user interaction (button click, selection change) */
masque_face_send_signal_string(f, sid, "clicked", "ok");
masque_face_send_signal_int(f, sid, "count", 42);
masque_face_send_signal_none(f, sid, "refresh");

/* Var: update bound widget property */
masque_face_send_var_string(f, sid, "label", "Hello");
masque_face_send_var_int(f, sid, "count", 42);
masque_face_send_var_float(f, sid, "ratio", 3.14);
masque_face_send_var_bool(f, sid, "enabled", 1);
```

### Receiving from Apps

The `on_var` callback fires when an app updates a bound property.
Each facade stores widget references differently:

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

**Rapture:** Flat array lookup by node_id → `RaptureWidget`, re-render next frame
```c
void on_var(uint16_t sid, uint32_t node_id, int32_t pkey,
            uint8_t type, const void *val, uint16_t val_len, void *ud) {
    RaptureWidget *w = rapture_find(&tree, node_id);
    if (w) {
        if (pkey == PROP_TEXT && type == TAG_STRING)
            rapture_set_str(w, pkey, (const char *)val);
        /* Clay re-renders automatically on next frame */
    }
}
```

## Handling Capture Requests

Apps can request a PNG image of any surface via `masque_bind_capture_surface()`.
The request arrives as `CMD_CAPTURE_REQUEST` on the command channel.

The facade must:
1. Look up the surface by `surface_id` from the header
2. Capture using its native API (GDK, Raylib, wxWidgets)
3. Encode to PNG
4. Send `CMD_CAPTURE_IMAGE` with `[u32 len][bytes]` payload
5. On failure or unsupported: send `CMD_CAPTURE_IMAGE` with `len = 0`

See `capture.md` for wire format and per-facade implementation details.

## Multi-Surface

One facade process can render multiple surfaces. Each surface gets
its own widget tree, its own windows, its own lifecycle.

### How It Works

1. App registers multiple blueprints → multiple surfaces
2. Each surface gets its own `MSG_NEW_SURFACE` with unique surface_id
3. Facade builds separate widget trees for each surface
4. Vars/signals are routed by surface_id

### Close Callback

When a surface is closed by masqued (hot reload or admin), facade receives
`on_close(surface_id)`. **Only destroy widgets for that surface.**

```c
void on_close(uint16_t surface_id, void *ud) {
    /* Find windows belonging to this surface_id */
    /* Destroy only those windows */
    /* Do NOT destroy other surfaces' windows */
}
```

### Window Close (User Clicks X)

When the user clicks X, the facade sends `CMD_CLOSE` to masqued. Masqued
enters `SURFACE_CLOSING`, sends `LAST_SURFACE` to the app, and waits for
the app to decide (quit or new surface). Then masqued sends `CLOSE_ACK`
back to the facade.

The facade must:

1. **Detect the window close** — GTK: `delete-event` or `destroy` signal.
2. **Send `CMD_CLOSE`** — `masque_face_close(face, surface_id)`.
3. **Wait for `CLOSE_ACK`** — Don't call `exit()` immediately.
4. **On `CLOSE_ACK`** — Clean up and exit (or render new surface).

```c
void on_window_destroy(GtkWidget *window, gpointer user_data) {
    VeneerSurface *surf = user_data;
    if (!surf || !face || !surf->id) return;

    masque_face_close(face, surf->id);
}

void on_close_ack(uint16_t sid, void *ud) {
    /* Clean up surface, exit */
    gtk_main_quit();
}
```

**Don't kill the process in the same call as sending `CMD_CLOSE`.**
The message is buffered in the IPC pipe. If the process exits before
draining, the message is lost — masqued never sees `CLOSE_ACK` and
the app never receives `LAST_SURFACE`.

**Don't block the event loop waiting for `CLOSE_ACK`.** Use a timeout
(fallback exit after 2s) or let masqued's 3s `kill_deadline` handle it.
Masqued is single-threaded with `poll()` — blocking freezes the entire
broker.

**Reset the `closing` flag in `on_close`.** When masqued sends `CMD_CLOSE`
to the face (not `CLOSE_ACK`), reset `closing = 0` so subsequent
close attempts work across sessions.

### Re-Entrant Tree Build

Hot reload sends CLOSE + NEW_SURFACE. If the facade is already
rendering, it must handle re-entrant tree build:

1. `on_close` → destroy old windows, reset state
2. `on_widget`/`on_prop` → build new tree
3. `on_done` → schedule rebuild via idle callback (GTK) or equivalent
4. Rebuild: create new windows, apply stylesheet, show

Don't rebuild inline during callback dispatch — use an idle/timer
callback to avoid re-entrancy issues.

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

Both libraries are thread-safe:

**`libmasque-face`:**
- `send_lock` protects all IPC send operations
- `recv_lock` protects poll/drain/callback registration
- Callbacks fire under `recv_lock` — safe to call send from callbacks
- Facades (veneer, rapture, waxeye) are single-threaded, no changes needed

**`libmasque-bind`:**
- `send_lock` protects all send operations
- `recv_lock` protects poll/dispatch/registration
- Lock order: recv → send (never reversed)
- Callbacks can safely call send (recv held → callback → send)

## Adding New Widgets

### Spec Pipeline

1. Create `masque/spec/Widgets.d/W<NNNN>-<Name>.spec`
2. Run from `masque/`:
   ```bash
   perl tools/make_master_spec.pl
   perl tools/compile_spec.pl
   perl tools/make_validate.pl
   ```
3. Implement `w_<name>()` in your facade
4. Add to dispatch table

### Facade Implementation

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

**Rapture (immediate mode):**
```c
static void r_mywidget(RaptureWidget *w) {
    const char *text = rapture_get_str(w, PROP_TEXT, "");
    Clay_String ct = { .chars = text, .length = strlen(text) };
    CLAY(CLAY_IDI("mywidget", w->id), {
        .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(40) } },
    }) {
        CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size }));
    }
}

/* In render_table_default: */
[WIDGET_MYWIDGET] = r_mywidget,
```

## Adding New Properties

### Spec Pipeline

1. Create `masque/spec/properties.d/P<NNNN>-<name>.spec`
2. Add name to widget spec's `properties(...)` list
3. Run the pipeline (same 3 tools above)
4. Add handler + jump table entry in your facade

### Facade Implementation

**Veneer:** Add a handler function + jump table entry:
```c
static void ph_myprop(VeneerWidget *w, GtkWidget *gtk) {
    /* Check widget type, read value, apply */
}

/* In prop_handlers table: */
[PROP_MYPROP] = ph_myprop,
```

**Rapture:** Read the property inline in the render function:
```c
static void r_mywidget(RaptureWidget *w) {
    int32_t myprop = rapture_get_bool(w, PROP_MYPROP, 0);
    /* Use myprop in Clay layout config */
}
```

## Common Pitfalls

### Zombie Processes

If the facade crashes, masqued spawns a new one. The old process
becomes a zombie until masqued calls `wait()`. If you see zombies,
check your signal handlers and main loop exit conditions.

### Stale Shared Libraries

After rebuilding `libmasque-face.so` or `libipc.a`, copy to
`~/.masque/lib/`:

```bash
cp masque/lib/*.so ~/.masque/lib/
```

Otherwise the facade loads the old version and gets undefined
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

`libmasque-face` is now thread-safe. Current facades are single-threaded
and don't need changes. If you add worker threads, the library handles
concurrent access.

### Multiple Facades

Don't start veneer manually in test scripts AND let masqued spawn
one. Two facades fighting over the same socket path causes
`FACE_HELLO: unknown session` errors. Let masqued manage spawning.

### Hot Reload Re-Entrancy

Don't rebuild the widget tree inline during callback dispatch.
Schedule the rebuild via an idle callback (GTK) or equivalent.
Otherwise you'll hit re-entrancy issues when `on_done` fires
while you're still processing `on_widget` callbacks.

## Testing

### squiz (Preview Tool)

`squiz` renders a blueprint to a preview window without masqued:

```bash
masque/src/squiz/squiz -b my_blueprint.masque -f /path/to/veneer
```

Validates parsing, emits the tree, launches the facade, renders.
Use for quick iteration on widget/property implementation.

### Manual Testing

1. Start masqued: `MASQUE_HOME=tests/tmp/.masque masqued`
2. Start your facade (or let masqued spawn it)
3. Start an app: `MASQUE_HOME=tests/tmp/.masque app_binary`
4. Check logs: `tests/tmp/.masque/log/`

## Reference

- `face.md` — libface API reference
- `ipc_flow.md` — IPC protocol, message types
- `all_widgets.md` — Widget catalog, property tables
- `spec/plan.md` — Spec pipeline, adding widgets/properties
- `facades/veneer/` — GTK3 reference implementation (retained mode)
- `facades/rapture/` — Clay/Raylib implementation (immediate mode)
