# Facade Developer Guide

Practical guide for building Masque facades. Read `face.md` for the
`libmasque-face` API reference. This document covers architecture,
patterns, and lessons learned from building veneer (GTK3).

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
6. masque_face_on_var(f, on_var, ud)
7. masque_face_on_signal(f, on_signal, ud)
8. masque_face_on_config(f, on_config, ud)
9. [event loop: masque_face_drain()]
10. masque_face_disconnect()
```

Key: register callbacks **before** calling `hello()`. The tree arrives
as a stream of `on_widget` + `on_prop` callbacks, then `on_done`.

## Building the Widget Tree

The tree arrives as callbacks, not a data structure. Build your
native widget tree as callbacks fire.

### Callback Order

```
on_widget(surface, WIDGET_WINDOW, node=1, children=[2,3])
on_prop(surface, node=1, PROP_TITLE, "My App")
on_prop(surface, node=1, PROP_WIDTH, 800)
on_widget(surface, WIDGET_BOX, node=2, children=[4,5])
on_prop(surface, node=2, PROP_ORIENTATION, "vertical")
on_widget(surface, WIDGET_LABEL, node=3, children=[])
on_prop(surface, node=3, PROP_TEXT, "Hello")
on_done(surface)
```

Widgets arrive top-down. Properties arrive interleaved with widgets.
Use `on_done` to finalize (send `FACE_READY`).

### Dispatch Tables

Don't use switch statements for widget dispatch. Use an
opcode-indexed jump table:

```c
typedef GtkWidget* (*WidgetFn)(VeneerWidget *w, VeneerCtx *ctx);

static WidgetFn dispatch[WIDGET_DIALOG + 1] = {
    [WIDGET_WINDOW]  = w_window,
    [WIDGET_BOX]     = w_box,
    [WIDGET_LABEL]   = w_label,
    [WIDGET_BUTTON]  = w_button,
    /* ... */
};

GtkWidget *widget_build(VeneerWidget *w, VeneerCtx *ctx) {
    if (w->type >= 0 && w->type <= WIDGET_DIALOG && dispatch[w->type])
        return dispatch[w->type](w, ctx);
    return NULL;
}
```

Adding a new widget: write the function, add one table entry. No
scanning, no string comparison.

## Property Handling

### Opcode-Indexed Jump Table

With many properties, if/else chains are unwieldy. Use a
property handler jump table:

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

### Example: Text Formatting Handler

```c
static void ph_bold(VeneerWidget *w, GtkWidget *gtk) {
    if (!GTK_IS_LABEL(gtk) || !veneer_get_bool(w, PROP_BOLD, 0))
        return;
    PangoAttrList *attrs = gtk_label_get_attributes(GTK_LABEL(gtk));
    if (!attrs) attrs = pango_attr_list_new();
    pango_attr_list_insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
    gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
    pango_attr_list_unref(attrs);
}
```

Each handler checks: is this widget type relevant? Is the property
set? Apply if both true. Silent no-op otherwise.

## Handling Stylesheets

Masque delivers stylesheets via the `on_config` callback. Format
depends on dialect:

| Dialect | Value | Format |
|---------|-------|--------|
| NONE | 0 | No stylesheet |
| MASQUE_KV | 1 | `key = value` lines |
| CSS | 2 | Standard CSS |
| QSS | 3 | Qt StyleSheet |

### masque-kv Format

```
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

Use `masque_parse_stylesheet()` from libface to parse, then
query with `masque_stylesheet_font()`, `masque_stylesheet_font_size()`.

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

```c
void on_var(uint16_t sid, const char *name, uint8_t type,
            const void *val, uint16_t val_len, void *ud) {
    /* Update widget: find by name, set property */
    VeneerWidget *w = veneer_find_by_name(tree, name);
    if (w && w->gtk) {
        if (type == TAG_STRING)
            gtk_label_set_text(GTK_LABEL(w->gtk), (const char *)val);
    }
}
```

### Binding Introspection

After the tree arrives, inspect bindings:

```c
uint32_t count = face_binding_count(f, sid);
for (uint32_t i = 0; i < count; i++) {
    face_binding_t *b = face_binding_at(f, sid, i);
    const char *var = face_binding_var_name(b);
    uint32_t node = face_binding_node_id(b);
    /* Store mapping: var_name → widget */
}
```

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

```c
static GtkWidget *w_mywidget(VeneerWidget *w, VeneerCtx *ctx) {
    const char *text = veneer_get_str(w, PROP_TEXT, "");
    GtkWidget *widget = /* create native widget */;
    /* Apply properties */
    apply_properties(w, widget);
    return widget;
}

/* In dispatch table: */
[MYWIDGET] = w_mywidget,
```

## Adding New Properties

### Spec Pipeline

1. Create `masque/spec/properties.d/P<NNNN>-<name>.spec`
2. Add name to widget spec's `properties(...)` list
3. Run the pipeline (same 3 tools above)
4. Add handler + jump table entry in your facade

### Facade Implementation

```c
static void ph_myprop(VeneerWidget *w, GtkWidget *gtk) {
    /* Check widget type, read value, apply */
}

/* In prop_handlers table: */
[PROP_MYPROP] = ph_myprop,
```

## Batch Updates

When adding multiple widgets or properties at once:

1. **Create all spec files first** — batch the pipeline run
2. **Update widget specs** — add properties to `properties(...)` lists
3. **Run pipeline once** — regenerates all generated files
4. **Implement in facade** — one handler per property, one function per widget
5. **Test with squiz** — verify parsing before full integration
6. **Update docs** — `all_widgets.md`, `writing_apps.md`

The pipeline handles the mechanical work. Your job is facade
implementation and testing.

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

`libmasque-face` is not thread-safe yet. Use from a single thread.
For multi-threaded facades, wrap the handle in a mutex.

### Multiple Facades

Don't start veneer manually in test scripts AND let masqued spawn
one. Two facades fighting over the same socket path causes
`FACE_HELLO: unknown session` errors. Let masqued manage spawning.

## Testing

### squiz (Preview Tool)

`squiz` renders a blueprint to a preview window without masqued:

```bash
masque/src/squiz/squiz -b my_blueprint.masque -f /path/to/veneer
```

Validates parsing, emits the tree, launches the facade, renders.
Use for quick iteration on widget/property implementation.

### Test Harness

```bash
tools/test_harness.sh setup   # create MASQUE_HOME, config, install libs
tools/test_harness.sh start   # start masqued + facade
tools/test_harness.sh stop    # stop all
tools/test_harness.sh log     # tail masqued log
```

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
- `facades/veneer/` — GTK3 reference implementation

## Hot Reload (added 2026-07-14)

When masqued re-sends a tree (CMD_RELOAD_BLUEPRINT), the facade receives:
1. `MSG_CLOSE_SURFACE` → `on_close` callback (new)
2. `MSG_NEW_SURFACE` → `on_widget`/`on_prop`/`on_done` (existing)

**Facade must handle close + rebuild cycle:**
- Destroy all existing windows in `on_close`
- Reset widget tree state
- Rebuild from scratch on next `MSG_NEW_SURFACE`
- Use GTK idle callback to avoid re-entrancy issues during tree parse

**Veneer implementation:**
- `on_close`: destroy windows, reset tree, set `g_rebuilding` flag
- `on_done`: if rebuilding, schedule `rebuild_tree` via `g_idle_add`
- `rebuild_tree`: build new windows, apply stylesheet, show all
- `on_window_destroy`: skip exit signal during rebuild

**Face library change:**
- `masque_face_on_close(f, fn, ud)` — register close callback
- `MSG_CLOSE_SURFACE` handler calls `on_close` before marking surface inactive

## Session/Surface Split (Phase 1, 2026-07-14)

See `todo/session_model.md` for full proposal.

**Current state:** Phase 1 complete. `masque_surface_t` extracted from `masque_session_t`.
- Session owns: app connection, identity, admin flag, surface array
- Surface owns: face, blueprint, lifecycle state, switch state

**What this means for facades:**
- Each surface gets its own `MSG_NEW_SURFACE` with its own stylesheet
- Close callback receives `surface_id` — tear down only that surface's windows
- Multiple surfaces = multiple windows, each with independent lifecycle
- Veneer currently handles one surface at a time (single global `VeneerSurface`)

**Future phases:**
- Phase 2: Multiple surfaces per session (app opens/closes windows)
- Phase 3: Static mode (broker serves blueprints directly)
- Phase 4: Light mode (one app serves N surfaces)

## Thread Safety (from threadsafe.md)

**Status:** Proposal, needed by Phase 4 (light mode).

**Current:** libmasque-face is NOT thread-safe. Use from single thread only.
libmasque-bind is NOT thread-safe. Concurrent sends/receives crash.

**Proposed solution:** Separate send/recv locks in libmasque-bind:
- `send_lock`: protects all `masque_bind_send_*()` and `masque_bind_cmd_*()`
- `recv_lock`: protects `poll()`, dispatch, callback registration
- Lock order: `recv_lock` → `send_lock` (never reversed)
- Callbacks can send safely (recv held → callback → send acquires send_lock)

**When to implement:** Before Phase 4 (light mode). Can be done incrementally now:
1. Add `pthread_mutex_t send_lock, recv_lock` to `masque_bind` struct
2. Init in `connect()`, destroy in `disconnect()`
3. Wrap send operations with `send_lock`
4. Wrap receive/dispatch with `recv_lock`

**Performance:** ~20ns per lock/unlock. Contention unlikely in typical use (one event loop + occasional sends).

## Facade system serendipities

A facade is a renderer. It receives a widget tree, builds native
widgets, forwards events. It doesn't execute logic, manage state,
or make decisions. It renders.

This minimal responsibility gives us things we didn't design for.

### Facades are interchangeable

Any facade can render any blueprint. Switch veneer for rapture —
same app, same blueprint, same vars, same signals. Different
rendering.

```
App → masqued → veneer (GTK3)     same blueprint
App → masqued → rapture (Clay)    different rendering
App → masqued → waxeye (terminal) different rendering
```

The app doesn't know which facade it's talking to. The facade
doesn't know which app it's serving. The blueprint connects them.

This means:
- **User picks the facade** — not the app developer, not the server
- **A/B test renderers** — same app, switch facades, compare
- **Platform-specific facades** — GTK on Linux, native on macOS, terminal on SSH
- **Debug facades** — a facade that logs all widget ops, highlights bindings

### The callback model is streaming

The tree arrives as callbacks, not a data structure. The facade
builds native widgets as callbacks fire.

```
on_widget(WINDOW, node=1)  → create window
on_prop(node=1, TITLE, "X") → set title
on_widget(BOX, node=2)     → create box, add to window
on_prop(node=2, ORIENT, "v") → set orientation
on_widget(LABEL, node=3)   → create label, add to box
on_prop(node=3, TEXT, "Hi") → set text
on_done()                  → finalize, send FACE_READY
```

No intermediate representation. No full tree in memory. The facade
builds directly from the stream. Large trees don't need to fit in
memory at once. The first widget is rendered before the last one
arrives.

### Facades don't parse the wire protocol

The libmasque-face library handles all wire protocol parsing. The
facade receives structured callbacks, not raw bytes.

```c
// Facade code — no wire protocol knowledge
void on_widget(uint16_t sid, int32_t type, uint32_t node,
               uint8_t nchildren, const uint32_t *children, void *ud) {
    // type is WIDGET_LABEL, not a raw byte
    // node is an index, not a wire offset
    // children is an array, not a length-prefixed blob
}
```

The library decodes the binary stream, parses the opcodes, extracts
values, and calls the callbacks. The facade works with typed data.
This means:
- **Facades are simple** — implement callbacks, build widgets
- **Protocol changes don't break facades** — the library adapts
- **Any language can implement a facade** — the callback API is simple

### Facades are the platform adapter

The same blueprint renders differently on every platform:

```
Blueprint: Box[ orientation("vertical") Label[ text("Hello") ] Button[ text("OK") ] ]

GTK3:      GtkBox (vertical) + GtkLabel + GtkButton
Clay:      Clay box + text element + button element
Terminal:  ANSI box + text + button outline
Web:       <div> + <span> + <button>
```

The blueprint says what. The facade says how. The how depends on the
platform, the toolkit, the user's preferences, the device's
capabilities.

This is the same insight as local i18n and local stylesheets. The
server provides structure. The facade provides interpretation.
Interpretation is local.

### Facades handle local presentation

Everything that can be derived from the tree happens on the facade:

- **i18n** — translate @keys using user's language
- **Stylesheets** — apply user's theme, dark mode, high contrast
- **Accessibility** — screen reader hints, keyboard nav, focus order
- **Device adaptation** — phone layout, desktop layout, TV layout
- **Validation** — reject invalid input before it hits the wire
- **Loading states** — show spinners while vars load
- **Debug overlays** — widget boundaries, signal flow, var values
- **Optimistic updates** — instant feedback, eventual consistency

The facade is the user's interface. The user controls the presentation.
The server doesn't need to know.

### Facades crash independently

If a facade crashes, the app keeps running. masqued detects the
disconnect, spawns a new facade, sends MSG_RECONNECT. The app's
var cache replays. The user sees a brief flicker.

```
App running → facade crashes → masqued spawns new facade
  → MSG_RECONNECT → var cache replay → UI restored
  → app never stopped, never knew
```

The facade is a renderer. Renderers are replaceable. If one dies,
get another. The app's state is the constant.

### Facades are independent processes

Each facade runs in its own process. No shared memory with the app.
No shared memory with masqued. Communication is via IPC (NNG pair
sockets or QUIC).

This means:
- **Facades can't corrupt app memory** — process isolation
- **Facades can be killed safely** — no cleanup needed in the app
- **Facades can be restarted** — new process, clean state
- **Facades can be on different machines** — QUIC transport

### Multiple surfaces per facade

A facade can render surfaces from multiple apps simultaneously.
The surface_id routes messages to the right widget tree.

```
Facade renders:
  Surface 1 (app A): Dashboard window
  Surface 2 (app B): Settings window
  Surface 3 (app C): Monitor window
```

One process, three windows, three apps. The facade multiplexes by
surface_id. Same as the broker multiplexes by surface_id.

### Facades report capabilities

Facades can tell the broker which widgets and properties they
support:

```c
uint32_t widgets[] = {WIDGET_WINDOW, WIDGET_BOX, WIDGET_LABEL, ...};
uint32_t props[] = {PROP_TEXT, PROP_TITLE, PROP_BOLD, ...};
masque_face_set_capabilities(f, widgets, nwidgets, props, nprops);
```

The broker can use this to:
- **Route to the best facade** — "this facade supports TreeView, use it"
- **Degrade gracefully** — "this facade doesn't support Image, skip it"
- **Optimize delivery** — "this facade supports batching, use it"

### Style dialects are negotiated

Facades declare their preferred style dialects in priority order:

```c
uint8_t dialects[] = {STYLE_DIALECT_CSS, STYLE_DIALECT_MASQUE_KV};
masque_face_set_style_dialects(f, dialects, 2);
```

The broker picks the best available dialect. If the config has CSS,
send CSS. If not, send masque-kv. The facade doesn't need to know
what the broker has — it just declares preferences.

This is capability negotiation at the style level. The facade says
what it prefers. The broker provides the best match.

### The facade is the final authority on rendering

The blueprint declares structure. The broker delivers it. The facade
renders it. But the facade has the final say:

- **It can ignore properties it doesn't support** — silent no-op
- **It can add properties the blueprint doesn't declare** — local defaults
- **It can rearrange the layout** — responsive design
- **It can substitute widgets** — "no Image widget, show text instead"

The blueprint is a suggestion. The facade is the renderer. The
renderer decides what pixels to put on screen.

### Facades are the plugin system

Adding a new rendering toolkit means writing a new facade. Nothing
else changes:

- Same wire protocol
- Same blueprint format
- Same app API
- Same broker
- Same var system
- Same signal system

The facade is the only thing that changes. It's the plugin point
for the entire system. Everything else is transport, protocol, and
data.

### The libmasque-face library is the contract

The library handles:
- Wire protocol parsing
- Connection management
- Surface lifecycle
- Binding introspection
- Stylesheet parsing
- Event loop (poll + drain)

The facade implements:
- on_widget → create native widget
- on_prop → apply property to native widget
- on_done → finalize, send FACE_READY
- on_var → update widget from var
- on_signal → forward event to app
- on_config → apply stylesheet

That's the contract. The library handles everything else. The facade
is pure rendering logic.

### Facade development is fast

Adding a new widget:
1. Write `w_mywidget()` — 20-50 lines
2. Add to dispatch table — 1 line
3. Test with squiz — instant feedback

Adding a new property:
1. Write `ph_myprop()` — 10-20 lines
2. Add to jump table — 1 line
3. Test with squiz — instant feedback

No parser changes. No protocol changes. No broker changes. Just
the facade. The spec pipeline generates opcodes and lookups. The
library handles the rest.

A new facade for a new toolkit can be built in a day. The hard part
is mapping widgets to native equivalents. The plumbing is done.

## Multi-Surface (Phase 2, 2026-07-14)

One app can register multiple surfaces, each rendered by its own
facade process. Each surface gets its own `MSG_NEW_SURFACE` with
its own widget tree and stylesheet.

**App flow:**
```
HELLO → session_id
REGISTER("main.bp")    → OK_SURFACE(surface_id=1, uri1)
REGISTER("info.bp")    → OK_SURFACE(surface_id=2, uri2)
```

Each surface has its own face_conn. Vars/signals are routed by
surface_id in the wire header.

**Bind library API:**
```c
/* Register multiple blueprints */
masque_bind_register(b, main_bp);
masque_bind_register(b, info_bp);

/* Send to specific surface */
masque_bind_send_var_to(b, info_surface_id, "name", "value");

/* Enumerate surfaces */
uint32_t n = masque_bind_surface_count(b);
for (int i = 0; i < n; i++) {
    uint16_t sid = masque_bind_surface_at(b, i);
    /* ... */
}

/* Close one surface (session survives) */
masque_bind_close_surface(b, surface_id);
```

**Facade considerations:**
- Each surface gets its own `MSG_NEW_SURFACE` → build new widget tree
- Each surface gets its own `MSG_CLOSE_SURFACE` → destroy that tree
- `on_close` receives surface_id — only destroy that surface's widgets
- One facade process per surface (current model)
- Multiple windows = multiple facade processes

**Veneer:** single-surface currently. One process renders one window.
To render two windows, masqued spawns two veneer processes.

**Var cache:** per-surface. Replay on reconnect only sends that
surface's cached vars to the new face_conn.
