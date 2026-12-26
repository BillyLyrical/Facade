# veneer — GTK3 Face for Facade

## Overview

veneer is a Facade face that renders widget trees using native GTK3.
It links against libfacade-face.so and gtk+-3.0.
One process per session, serves multiple surfaces.

## Architecture

```
facaded ──FACE──▶ veneer ──GTK3──▶ GTK window(s)
                    ▲
                    │ app connects directly
                    │ (after handoff)
App A ────────────▶│
App B ────────────▶│
```

veneer receives widget trees from facaded, creates GTK3 widgets,
and forwards app signals/vars through the face library.

## Files

```
faces/veneer/
├── plan.md           # This file
├── Makefile          # Compile C against face + gtk+-3.0
├── veneer.h          # Internal types: VeneerWidget, VeneerTree, dispatch table
├── veneer.c          # Tree storage: add/find/set/get (flat array)
├── main.c            # Entry: parse args, connect face, GTK main loop
├── widget.c          # Opcode → GtkWidget creation, prop application
├── widget.h          # Widget function declarations
├── stylesheet.c      # GTK CSS provider + facade-kv fallback via Pango
└── styles/           # Selectable skins: gtk-*.css for CMD_SET_STYLE / hot-reload
```

## Widget Mapping

| Opcode | Facade Widget | GTK3 Widget | Notes |
|--------|--------------|-------------|-------|
| 2 | App | passthrough | No visual. Renders children only. |
| 3 | Window | GtkWindow | title, width, height, resizable props |
| 4 | Var | skip | Parser-only, not emitted |
| 5 | Box | GtkBox | ORIENTATION → horizontal/vertical |
| 6 | Label | GtkLabel | text prop |
| 7 | ScrolledViewport | GtkScrolledWindow | Wraps single child |
| 8 | Notebook | GtkNotebook | Children become tabs |
| 9 | HSpacer | GtkBox | hexpand=true, min width |
| 10 | VSpacer | GtkBox | vexpand=true, min height |
| 11 | Image | GtkImage | URI/file prop |
| 12 | Separator | GtkSeparator | ORIENTATION → horizontal/vertical |
| 13 | Link | GtkLinkButton | target_url, text props |
| 14 | Entry | GtkEntry | text, placeholder, password, numeric |
| 15 | TextArea | GtkTextView | wrap mode |
| 16 | Stepper | GtkSpinButton | min, max, step, value |
| 17 | Slider | GtkScale | min, max, value |
| 18 | Button | GtkButton | text, ONCLICK → signal |
| 19 | CheckBox | GtkCheckButton | CHECKED prop, toggled → signal |
| 20 | Radio | GtkRadioButton | Grouped by parent box |
| 21 | ComboBox | GtkComboBoxText | OPTIONS prop → items |
| 22 | ProgressBar | GtkProgressBar | VALUE (0.0–1.0) |
| 23 | MenuBar | GtkMenuBar | Horizontal container |
| 24 | Menu | GtkMenu | Dropdown submenu |
| 25 | MenuItem | GtkMenuItem | text, submenu children |
| 26 | Toolbar | GtkToolbar | Horizontal container |
| 27 | ToolItem | GtkToolButton | icon, text |
| 28 | StatusBar | GtkStatusbar | text via push |
| 29 | Grid | GtkGrid | ROW/COL_SPACING, ROW/COL/ROWSPAN/COLSPAN on children |
| 30 | FilePicker | GtkFileChooserDialog | Native file open/save dialog |
| 31 | Dialog | GtkDialog | Modal popup window |
| 32 | Emoji | GtkLabel | Single emoji character display |
| 33 | Title | GtkLabel | Window title label |
| 34 | Expander | GtkExpander | Collapsible child container |
| 35 | Markdown | GtkOverlay→GtkStack | CommonMark render + optional edit, requires libcmark-dev |

## Key Design Decisions

### GTK owns the event loop

GTK3 uses `gtk_main()`. IPC polling integrates via `g_timeout_add()`:

```c
static gboolean ipc_poll(gpointer data) {
    facade_face_drain((facade_face_conn_t *)data);
    return TRUE;  /* keep timer alive */
}

// In main, after tree arrives and window is built:
g_timeout_add(10, ipc_poll, face);
gtk_widget_show_all(window);
gtk_main();
```

This is simpler than flintlock's manual loop and avoids blocking GTK.

### Packing policy (`pack_child`)

`expandable` defaults true for H/VSpacer (spec) and for content panes
(ScrolledViewport, Markdown). Box is a layout row/column: always `fill`
so the row spans its parent — otherwise a top-bar `HSpacer` cannot push
trailing widgets to the right edge. `fill` follows expand unless margin
or Box forces it (the old margin-only heuristic left Markdown tiny).

### Two-phase tree build

1. **Populate phase** (during callbacks): `on_widget` and `on_prop` fill the flat `VeneerTree` array — same pattern as flintlock. No GTK widgets created yet.

2. **Build phase** (`on_done`): Walk tree top-down from `root_id`, create `GtkWindow` → children recursively. Each `VeneerWidget` gets a `GtkWidget *gtk` pointer for later var/signal updates.

This avoids partial widget creation and matches how GTK needs its hierarchy built.

### Signal forwarding

- Button clicked → `g_signal_connect(button, "clicked", ...)` → `facade_face_send_signal_string(face, sid, prop_onclick, NULL)`
- Entry changed → `g_signal_connect(entry, "changed", ...)` → `facade_face_send_signal_string(face, sid, prop_onchange, entry_text)`
- CheckBox toggled → `g_signal_connect(toggle, "toggled", ...)` → `facade_face_send_signal_string(face, sid, prop_onchange, active ? "true" : "false")`
- Slider value-changed → `g_signal_connect(scale, "value-changed", ...)` → `facade_face_send_signal_string(face, sid, prop_onchange, value_str)`

All signal forwarding goes through `facade_face_send_signal_string()`. The `prop_onclick`/`prop_onchange` string values are read from `PROP_ONCLICK`/`PROP_ONCHANGE` properties on the widget.

### Var updates from app

`on_var` fires → lookup `VeneerWidget` by node_id → get `GtkWidget *gtk` → dispatch by widget type:

| Widget | Update |
|--------|--------|
| Label | `gtk_label_set_text()` |
| Button | `gtk_button_set_label()` |
| Entry | `gtk_entry_set_text()` |
| StatusBar | `gtk_statusbar_pop()` + `gtk_statusbar_push()` |
| ProgressBar | `gtk_progress_bar_set_fraction()` |
| CheckBox | `gtk_toggle_button_set_active()` |
| Window | `gtk_window_set_title()` |
| Image | `gtk_image_set_from_file()` |

### Stylesheet handling

Two dialects supported via `on_config` callback:

**`STYLE_DIALECT_CSS` (2)** — Native GTK CSS:
```c
GtkCssProvider *provider = gtk_css_provider_new();
gtk_css_provider_load_from_data(provider, content, len, NULL);
gtk_style_context_add_provider(
    gtk_widget_get_style_context(window),
    GTK_STYLE_PROVIDER(provider),
    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
```
Direct pass-through. GTK has full CSS support.

**Skin rule: `notebook > stack`.** GTK's Adwaita paints the notebook page
opaque white and `background-color` does not inherit. A skin that only sets
`window, .background { color: … }` therefore draws light text on a white
page (bakelite/blacklight/neuromance were unreadable). Every shipped skin
sets `notebook > stack { background-color: transparent; background-image:
none; }` so the window background shows through. Keep skins small — NEW_SURFACE
bundles style + tree and `face_msg.payload_len` is `uint16_t` (64K).

**`STYLE_DIALECT_FACADE_KV` (1)** — Font fallback:
Parse with `facade_parse_stylesheet()`, apply font via PangoFontDescription:
```c
PangoFontDescription *pfd = pango_font_description_from_string(
    g_style->font);
pango_font_description_set_size(pfd, g_style->font_size * PANGO_SCALE);
gtk_widget_override_font(window, pfd);
pango_font_description_free(pfd);
```

Hot-reload: remove old provider, add new one.

### Surface management

Each surface maps to a `GtkWindow*`. The `VeneerTree` stores the surface_id.
For multi-surface support, `VeneerSurface` struct holds:

```c
typedef struct {
    uint16_t id;
    GtkWidget *window;
    VeneerTree tree;
    GtkCssProvider *css_provider;
} VeneerSurface;
```

Surface ID → VeneerSurface mapping via a small fixed array (max 16 surfaces).

### Menu/Toolbar hierarchy

Menu and toolbar widgets are special because GTK attaches menus to menu bars
and tool items to toolbars differently than regular container packing:

- `WIDGET_MENUBAR` → `GtkMenuBar`, horizontal `GtkBox`-like
- `WIDGET_MENU` → `GtkMenu`, attached to parent MenuItem via `gtk_menu_item_set_submenu()`
- `WIDGET_MENUITEM` → `GtkMenuItem`, packed into MenuBar or Menu
- `WIDGET_TOOLBAR` → `GtkToolbar`
- `WIDGET_TOOLITEM` → `GtkToolButton`, added via `gtk_toolbar_insert()`

### Grid layout

`GtkGrid` uses `PROP_ROW`, `PROP_COL`, `PROP_ROWSPAN`, `PROP_COLSPAN` on each child widget to determine placement. During the build phase, each child of a Grid node reads these props and calls:

```c
gtk_grid_attach(grid, child->gtk, col, row, colspan, rowspan);
```

If ROW/COL not specified, auto-place left-to-right, top-to-bottom.

## Properties Supported

| PROP | GTK3 | Notes |
|------|------|-------|
| NAME | stored only | Not visual |
| TEXT | gtk_label_set_text / gtk_button_set_label | Widget-dependent |
| TITLE | gtk_window_set_title | Window only |
| WIDTH | gtk_widget_set_size_request | In pixels |
| HEIGHT | gtk_widget_set_size_request | In pixels |
| RESIZABLE | gtk_window_set_resizable | Window only |
| ORIENTATION | gtk_orientable_set_orientation | Box, Separator |
| ALIGNMENT | halign/valign on widget | Via GtkAlign enum |
| TOOLTIP | gtk_widget_set_tooltip_text | Universal |
| ONCLICK | g_signal_connect("clicked") | Button |
| ONCHANGE | g_signal_connect("changed"/"value-changed") | Entry, Slider, etc. |
| PLACEHOLDER | gtk_entry_set_placeholder_text | Entry only |
| PASSWORD | gtk_entry_set_visibility(false) | Entry only |
| NUMERIC | GtkSpinButton in entry | Entry |
| CHECKED | gtk_toggle_button_set_active | CheckBox, Radio |
| MIN | gtk_spin_button_set_range / gtk_scale_set_range | Stepper, Slider |
| MAX | gtk_spin_button_set_range / gtk_scale_set_range | Stepper, Slider |
| VALUE | gtk_spin_button_set_value / gtk_scale_set_value | Stepper, Slider |
| STEP | gtk_spin_button_set_increments | Stepper |
| OPTIONS | gtk_combo_box_text_append_text | ComboBox (preserve index; suppress onchange) |
| SELECTED | gtk_combo_box_set_active | ComboBox (index) / Notebook (page) |
| MARGIN | gtk_widget_set_margin_* | Universal |
| EXPANDABLE | hexpand/vexpand on widget | Universal |
| H_SCROLL | GtkScrolledWindow hscrollbar policy | ScrolledViewport |
| V_SCROLL | GtkScrolledWindow vscrollbar policy | ScrolledViewport |
| TAB_POSITION | gtk_notebook_set_tab_pos | Notebook |
| ICON | gtk_image_set_from_file | Image, ToolItem |
| WRAP | gtk_text_view_set_wrap_mode | TextArea |
| ROW_SPACING | gtk_grid_set_row_spacing | Grid |
| COL_SPACING | gtk_grid_set_column_spacing | Grid |
| ROW | gtk_grid attach row | Grid child |
| COL | gtk_grid attach col | Grid child |
| ROWSPAN | gtk_grid attach rowspan | Grid child |
| COLSPAN | gtk_grid attach colspan | Grid child |
| URI | gtk_link_button_set_uri | Link |
| TARGET_URL | gtk_link_button_set_uri | Link |
| SCALING | gtk_image_set_from_file (scaled) | Image |
| MODE | widget-specific mode flags | Various |

## Makefile

```makefile
CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
NNG_DIR ?= $(HOME)/dev/nng

CFLAGS  += $(shell pkg-config --cflags gtk+-3.0 libcmark) \
           -I../../facade/src -I../../facade/src/face -I$(NNG_DIR)/include \
           -D_POSIX_C_SOURCE=199309L
LDFLAGS += -L../../facade/src/face -lfacade-face -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread \
           $(shell pkg-config --libs gtk+-3.0 libcmark)

.PHONY: all clean

all: veneer

veneer: main.o veneer.o widget.o stylesheet.o
	$(CC) -o $@ $^ $(LDFLAGS)

main.o: main.c veneer.h widget.h
	$(CC) $(CFLAGS) -c $< -o $@

veneer.o: veneer.c veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

widget.o: widget.c widget.h veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

stylesheet.o: stylesheet.c veneer.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o veneer
```

## Implementation Steps

### Phase 1: Scaffold
1. Write `veneer.h` — VeneerWidget (id, type, props, children, GtkWidget *gtk), VeneerTree, VeneerSurface, forward decls
2. Write `veneer.c` — tree storage: veneer_tree_init, veneer_add, veneer_find, veneer_set/get helpers
3. Write `widget.h` — WidgetFn typedef, dispatch table declaration
4. Write `Makefile`

### Phase 2: Core
5. Write `main.c` — arg parsing, face connect, register callbacks, on_done triggers widget_build, g_timeout_add IPC poll, gtk_main
6. Write `widget.c` — dispatch table with all 30 opcodes, widget_build_tree recursive from root_id

### Phase 3: Properties & Signals
7. Wire prop application into widget creation — read props during build
8. Wire signal forwarding — g_signal_connect for buttons, entries, checkboxes, sliders
9. Write on_var handler — update live GtkWidget properties

### Phase 4: Stylesheet
10. Write `stylesheet.c` — GtkCssProvider for CSS dialect, PangoFontDescription for facade-kv

### Phase 5: Polish
11. Menu/toolbar hierarchy
12. Grid child placement
13. Multi-surface management
14. Test with flintlock's test_blueprint

## Build Dependencies

- GTK3 dev headers: `libgtk-3-dev` (Ubuntu/Debian) — **already installed**
- cmark dev headers: `libcmark-dev` (Ubuntu/Debian) — **required for Markdown widget**
- libfacade-face.so (build from `facade/src/face/`)
- libipc.a (build from `facade/src/com/`)
- libnng (build from `~/dev/nng/build/`)

## Testing

Test with existing blueprint test:
```bash
cd ~/dev/Facade
export FACADE_HOME=/home/clam/dev/Facade/tmp/.face
bin/test_blueprint  # verify parser → tree round-trip
```

Manual test with a simple App[Window[Box[Label Button]]] blueprint
via facaded → veneer spawn.

## REPLACE geometry (language flip / SET_I18N)

`on_hide` / `on_close` save `gtk_window_get_position`/`size` into
`VeneerSurface.geom_*`. `w_window` restores the rect after
`gtk_window_new` so a HOT_RELOAD rebuild does not recenter.

Broker contract (replace.c): same-face HOT_RELOAD sends
HIDE_SURFACE + SURFACE_GONE + NEW_SURFACE. SURFACE_GONE retires the
live pair so `surface_alloc` re-allocs and the tree re-parses.
Without the GONE, `surface_alloc` rejected the re-emit and the old
tree stuck (language flip never reached the widgets).

## User Zoom (Ctrl+Wheel)

`gdk_event_handler_set` intercepts Ctrl+wheel before GtkScrolledWindow
can swallow it. `veneer_zoom_step` → `veneer_zoom_apply` injects
`* { font-size: base*zoom pt }` at APPLICATION+1. Base comes from
facade-kv `font_size` (default 14). Hot-reload re-applies at current
zoom. Surface tags windows with `veneer-surface` so the event finds
the right surface. In-process only.

## Live `muted` (Var push)

`muted` is a style prop, so a Var push has to *re-render* rather than set a
value. Labels are the tricky case: bold/italic/heft/muted all insert into
one `PangoAttrList` that only ever grows, so a mute→unmute cycle would stack
grey on grey — and a naive clear would wipe the other styles.
`widget_apply_muted` drops the list and replays the attr handlers from
current props. Keep that replay list in step with the attr handlers.

Non-labels (combo/button) dim the widget itself via opacity. The older
inner-label trick never worked for `GtkComboBoxText` — its bin child is a
`GtkCellView`, not a label. Opacity is two-way so an unmute restores it.

`on_var` also accepts `TAG_BOOL` now, not just `TAG_STRING`: a binding's
`default(false)` is delivered typed, and string pushes carry "true"/"false".
Both normalize to one string form the handlers compare against.

### Slider: orientation, discrete, var write-back

`w_slider` now honours `orientation("vertical")` and `hint("discrete")`
(integer steps). A vertical scale `vexpand`s to fill its grid cell — it is a
track, not a fixed-height thumb.

Slider has no `onchange` in the spec, so user edits cannot be a signal.
`on_scale_changed` writes the **bound value var** back to Logic
(`face_binding_*` lookup of (node, PROP_VALUE) → var name) — the documented
"variable updates" receive path, same as dandy's Slider. `on_var` grew a
numeric reader (`val_as_double`, all four tags) and `PROP_VALUE`/`PROP_MIN`/
`PROP_MAX` on `GtkRange`, gated by `veneer-suppress-onchange` so a paint
never echoes back as a write.
