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
