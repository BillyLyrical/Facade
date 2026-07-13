# Facade System Serendipities

A facade is a renderer. It receives a widget tree, builds native
widgets, forwards events. It doesn't execute logic, manage state,
or make decisions. It renders.

This minimal responsibility gives us things we didn't design for.

## Facades are interchangeable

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

## The callback model is streaming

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

## Facades don't parse the wire protocol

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

## Facades are the platform adapter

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

## Facades handle local presentation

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

## Facades crash independently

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

## Facades are independent processes

Each facade runs in its own process. No shared memory with the app.
No shared memory with masqued. Communication is via IPC (NNG pair
sockets or QUIC).

This means:
- **Facades can't corrupt app memory** — process isolation
- **Facades can be killed safely** — no cleanup needed in the app
- **Facades can be restarted** — new process, clean state
- **Facades can be on different machines** — QUIC transport

## Multiple surfaces per facade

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

## Facades report capabilities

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

## Style dialects are negotiated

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

## The facade is the final authority on rendering

The blueprint declares structure. The broker delivers it. The facade
renders it. But the facade has the final say:

- **It can ignore properties it doesn't support** — silent no-op
- **It can add properties the blueprint doesn't declare** — local defaults
- **It can rearrange the layout** — responsive design
- **It can substitute widgets** — "no Image widget, show text instead"

The blueprint is a suggestion. The facade is the renderer. The
renderer decides what pixels to put on screen.

## Facades are the plugin system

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

## The libmasque-face library is the contract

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

## Facade development is fast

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
