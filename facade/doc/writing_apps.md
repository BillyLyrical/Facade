# Writing Apps for Facade

A practical guide for developers building apps on the Facade framework.

## What Facade Gives You

Facade separates your app's logic from its presentation. You write blueprints
(describing what the UI looks like) and logic (describing what it does). A
face — veneer (GTK3), flintlock (FLTK), dandy (WebKitGTK), or something yet unwritten — renders the actual pixels.

You never touch a widget toolkit. You never lay out a button. You never
position a label. You describe structure and meaning; the face handles
the rest.

This is not a restriction. It is a liberation from decades of GUI fiddling.

## Advantages

**Clean separation.** Logic, UI structure, and rendering live in separate
processes. Changes to one don't affect the others. You can swap veneer for
flintlock without touching your app.

**No toolkit dependency.** Your app links against `libfacade-bind.so`, not
GTK or Qt. You don't pull in a widget library, an event loop, or a
rendering engine. The binary is small and self-contained.

**Declarative UI.** Blueprints describe *what* the UI contains, not *how*
to render it. No layout calculations, no draw calls, no platform-specific
code. The face handles the rest.

**Built-in i18n.** Translation keys resolve at display time. Your app
receives the translated string — you never concatenate, format, or
locale-aware anything. The framework handles fallback chains and pluralisation.

**Renderer-agnostic.** One blueprint works with veneer, flintlock, dandy, or any future
face. Your app doesn't know or care which renderer is active.

**Hot reload.** Stylesheets can be updated without restarting the app.
The face receives the new stylesheet and re-renders. Users see changes
instantly.

**Secure by design.** Blueprints are declarative text. They can't execute
code, access the filesystem, or make network calls. The worst a blueprint
can do is create a large widget tree.

**Versionable.** Blueprints are plain text files. They work with git,
fossil, or any version control system. Diff, merge, blame — all work
as expected.

**Built-in accessibility.** Because blueprints describe structure and
meaning (not pixels), faces can provide accessibility features
automatically. Screen readers, keyboard navigation, high-contrast modes,
and focus management come from the renderer, not from app code. You
don't write accessibility code — the face handles it.

## Disadvantages

**New mental model.** Facade introduces concepts (blueprints, signals,
vars, faces) that don't exist in traditional GUI programming. There's
a learning curve, even for experienced developers.

**Limited widget set.** You can only use widgets the face implements.
If you need a widget that doesn't exist, you wait for the face to
add it or write your own face.

**No custom widgets.** You can't extend the widget catalog from app code.
The widget set is fixed at compile time by the face.

**IPC overhead.** Every UI interaction crosses a process boundary.
For most apps this is negligible (sub-millisecond). For high-frequency
updates (60fps animation), it may matter.

**Debugging complexity.** UI issues span three processes (app, facaded,
face). Tracing a button click from user input to app logic requires
following logs across multiple files.

**No fine-grained control.** You can't position widgets at exact pixel
coordinates. You describe structure; the face determines layout.
This is intentional but limiting for some use cases.

**Send-safe, not fully multi-thread.** `libfacade-bind` allows send APIs
from any thread; poll/drain and callbacks stay on one owner thread
([`concurrency.md`](concurrency.md)).

**New tooling.** No IDE support, no visual designers, no existing
ecosystem. You write blueprints in a text editor and run your app to
see the result.

**Facade-specific.** Apps only run inside facaded. They can't be
launched standalone. This is a deliberate trade — you gain renderer
independence but lose standalone execution.

**Compile-time logging.** Log levels are set at build time, not runtime.
Changing verbosity requires recompilation. This keeps the binary small
but makes debugging in production harder.

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   App       │────▶│   facaded   │────▶│   Face      │
│  (logic)    │     │  (broker)   │     │  (render)   │
│  libbind    │     │             │     │  libface    │
└─────────────┘     └─────────────┘     └─────────────┘
```

The app connects to facaded, registers a blueprint, and receives a widget tree.
The face renders it. Communication between app and face is direct — facaded
steps aside after setup.

## The Blueprint

A blueprint is a text file describing your UI. It contains widgets, properties,
and data bindings. No code, no logic, no executable content.

```
Window[
  title("Counter")
  width(300)
  height(150)

  Box[
    orientation("vertical")
    Label[
      text("0")
      Var[ bind("count") ]
    ]
    Box[
      orientation("horizontal")
      Button[ text("+1") onclick("increment") ]
      Button[ text("Reset") onclick("reset") ]
    ]
  ]
]
```

Widgets are PascalCase. Properties are lowercase with parenthesised values.
The `Var` widget binds a property to a logic variable. `onclick` names a
signal your logic handles.

That is the entire UI definition. No layout calculations, no draw calls,
no event loop plumbing. The face handles rendering, layout, input, and
platform integration.

### Text Formatting

Labels and other text widgets support formatting properties:

```
Label[ text("Important") bold(true) heft("large") ]
Label[ text("Deleted") strikethrough(true) muted(true) ]
Button[ text("Submit") bold(true) ]
```

Available properties: `bold`, `italic`, `strikethrough`, `muted`, `heft`.
These map to Pango attributes in veneer. Other faces implement equivalent
rendering. `heft` accepts "small" (0.8x) or "large" (1.2x).

## Connecting to Facaded

Build against the installed C SDK (see `ai_intro.md` — The C SDK):

```bash
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)
```

```c
#include <facade/facade-bind.h>

facade_bind_t *b = facade_bind_connect("unix:///home/user/.facade/sock/facaded.sock");
facade_bind_hello(b, "my-app", 0);
facade_bind_register(b, "main.face");
```

The library manages two connections: one to facaded (for setup), one to the
face (for data exchange). You see a single handle.

## Receiving the Widget Tree

After registration, the face sends your widget tree as a series of
callbacks:

```c
facade_bind_on_signal(b, "increment", on_signal, NULL);

void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    if (strcmp(name, "increment") == 0) {
        count++;
        facade_bind_send_var_int_to(b, surface_id, "count", count);
    }
}
```

The tree arrives once during handshake. After that, you exchange signals
and variables with the face. The tree is a description; signals and
vars are the runtime communication.

## Sending Data to the Face

All send functions require an explicit surface_id. This prevents silent
data loss when an app has multiple windows:

```c
facade_bind_send_var_string_to(b, surface_id, "label", "Hello");
facade_bind_send_var_int_to(b, surface_id, "count", 42);
facade_bind_send_var_float_to(b, surface_id, "ratio", 3.14);
facade_bind_send_var_bool_to(b, surface_id, "enabled", 1);
```

**Why surface_id is required:** Old versions of the API had implicit
functions (`facade_bind_send_var_string`) that routed to a hidden
"active surface". This was a footgun — a single-window app that later
added a second window would silently lose var updates on the new window.
Always pass surface_id explicitly.

**surface_id is local to your app/session.** It is the window index
(1, 2, 3, …) from `OK_SURFACE` / `on_surface_ready`. It is **not** a
system-wide id — another app’s “surface 1” is a different window. The
broker routes by your connection (session) plus this local index.

Variables update bound properties. When you push `var_int("count", 5)`,
every widget with `Var[ bind("count") ]` updates its display. You do not
know which widget, which renderer, which pixel. You do not need to.

### Re-publish on surface ready

Bind caches every `send_var` and, on `OK_SURFACE` reconnect
(`FACE_SWAP`, `HOT_RELOAD`, `FACE_RESTARTED`), replays that cache to
the new face. That half is free.

The cache only holds what you have already sent. A freshly attached
face has no history — if a var was never sent (or the cache missed),
the face paints its `default`. **On every `on_surface_ready`, re-push
a snapshot of authoritative UI state**: option lists, labels, current
selection. Do not treat “value unchanged ⇒ skip send” as safe across
a seat change.

```c
static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
    (void)b; (void)reason; (void)ud;
    g_surface_id = surface_id;
    push_current_state();  /* your snapshot — not bind's cache */
}
facade_bind_on_surface_ready(bind, on_surface_ready, NULL);
```

`reason` is `REASON_NONE` on first connect and `REASON_FACE_SWAP` /
`REASON_HOT_RELOAD` / `REASON_FACE_RESTARTED` after a cutover. Same
snapshot contract in all cases. Change-gating live updates is fine;
skipping the ready-time snapshot is not.

## Bindings

Var is a non-rendering widget that declares a data connection between
a Logic variable and a face property. It's a child of the widget
whose property it binds:

```
Label[ text("--") Var[ bind("count") ] ]
```

When Logic pushes `var_int("count", 5)`, the face receives the update
and sets the Label's text to "5". The app never knows which renderer
or which pixel. It just pushes variables.

### How Binding Resolution Works

Var is a child widget in the tree (opcode 4), but it doesn't render.
The face detects Var children and registers the binding on the
**parent** widget's node. The bound property is the parent's primary
update property:

| Parent Widget | Bound Property | What Updates |
|---------------|---------------|--------------|
| Label | text | Display text |
| Button | text | Button label |
| Entry | text | Input value |
| TextArea | text | Input content |
| ComboBox | options | Dropdown choices |
| Checkbox | checked | Toggle state |
| Slider | value | Slider position |
| ProgressBar | value | Progress amount |
| StatusBar | text | Status message |
| Image | uri | Image source |

### Var Properties

- `bind`: Variable name in Logic (string, required)
- `default`: Fallback value when Logic has no initial value (optional)

```
Label[ text("Ready") Var[ bind("status") default("Ready") ] ]
ComboBox[
  options("") Var[ bind("languages") default("en,fr,de") ]
  onchange("lang_pick")
]
```

### Multiple Bindings to the Same Variable

Multiple widgets can bind to the same variable. When Logic pushes
an update, all bound widgets update:

```
Label[ text("--") Var[ bind("count") ] ]
StatusBar[ text("0") Var[ bind("count") ] ]
```

Pushing `var_int("count", 42)` updates both the label and the status bar.

### Radio Group Binding

Multiple Radio widgets sharing the same Var binding form a group.
Face enforces mutual exclusion — selecting one deselects the others:

```
Radio[ text("Small") value("small") Var[ bind("size") default("medium") ] ]
Radio[ text("Medium") value("medium") Var[ bind("size") default("medium") ] ]
Radio[ text("Large") value("large") Var[ bind("size") default("medium") ] ]
```

Pushing `var_string("size", "large")` selects the Large radio and
deselects the others.

### Notebook Tab Binding

Notebook binds `selected` to control which tab is active:

```
Notebook[ Var[ bind("current_tab") ] ]
```

Pushing `var_string("current_tab", "1")` switches to the second tab.

### ComboBox Options Binding

ComboBox options are updated by pushing a comma-separated string:

```c
facade_bind_send_var_string_to(b, surface_id, "languages", "en,fr,de,es");
```

The face rebuilds the dropdown with the new options.

Selection is a **separate** signal. Set `onchange` in the blueprint or the
user's pick never reaches Logic:

```
ComboBox[
  options(Var[ bind("languages") default("en,fr,de") ])
  onchange("lang_pick")
]
```

- `options` / bind name → app → face (the list)
- `onchange("…")` → face → app (the pick)

They must be different names. Keep a **parallel array** of the list you
pushed; the pick carries an **index** (see Receiving → ComboBox below).
Working examples: `apps/brochure` (`docs` / `pick`), `apps/visage`
(`app_options` / `app_pick`).

### Sending vs Receiving

**Sending** (Logic → Face): push variables to update widget state.
**Receiving** (Face → Logic): register callbacks for signals and vars.

```
# Sending: update a label
facade_bind_send_var_string_to(b, surface_id, "status", "Loading...");

# Receiving: user typed in search box
facade_bind_on_var(b, "query", on_query, NULL);
```

## Receiving Data from the Face

```c
facade_bind_on_var(b, "query", on_query, NULL);

void on_query(facade_bind_t *b, uint16_t surface_id, const char *name,
              uint8_t type, const void *val,
              uint16_t val_len, void *ud) {
    /* val is a string — the user typed something */
    search((const char *)val);
}
```

The face sends user input as signals or variable updates. You register
callbacks for the names you care about. Everything else is ignored.

## Event Loop

Two approaches:

**Poll-based** (simple):
```c
while (running) {
    int rc = facade_bind_poll(b, 100);
    if (rc < 0) break;
}
```

**Drain-based** (integration with existing event loops):
```c
int fd = facade_bind_fd(b);
while (running) {
    poll(&(struct pollfd){fd, POLLIN, 0}, 1, 100);
    facade_bind_drain(b);
}
```

## Window Close and Quit Lifecycle

When the user closes a window, the three-body protocol ensures clean
shutdown. The three participants — app, facaded, and face — must all
be in the conversation. No participant may exit unilaterally.

### How it works (V4 surface lifecycle)

1. The **face** detects the window close, **hides** the window, and sends
   `CMD_CLOSE(reason=USER_CLOSED)` to facaded.
2. Facaded enters `CLOSING` and sends `CMD_SURFACE_CLOSED(reason, remaining)`
   to the app (grace timer: `close_grace_ms`, default 5s).
3. The **app** may accept (do nothing) or countermand with
   `facade_bind_reopen_surface(id, "Because…")` → Reopen Prompt on the viewer.
4. Timeout or Force Close → `CLOSE_ACK` → face destroys the window.

**Silence = accept.** If you ignore the notice, facaded tears the window
down after grace and your app keeps running (other windows unaffected).

### App responsibilities

Register `on_surface_closed` if you want to intercept close (save state,
reopen, etc.):

```c
static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
    (void)b; (void)text; (void)ud;
    log_info("app: surface %u closed reason=%s remaining=%u",
             surface_id, reason_name(reason), remaining);
    /* Optional: facade_bind_reopen_surface(b, surface_id, "Unsaved changes"); */
    if (remaining == 0)
        g_remaining = 0; /* last window — app may exit */
}

facade_bind_on_surface_closed(bind, on_surface_closed, NULL);
```

`reason` values (`wire.h`): `USER_CLOSED`, `APP_QUIT`, `APP_CRASHED`,
`TIMEOUT`, `ADMIN_CLOSE`, `APP_CLOSE`, `HOT_RELOAD`, `FACE_SWAP`,
`FACE_RESTARTED`, `USER_FORCE_CLOSED`.

If `remaining == 0`, this was the last window. Other windows stay open
otherwise.

If you don't respond within `close_grace_ms` (config), facaded finalizes
teardown. This prevents zombie windows when the app hangs.

**Face reuse and kill deadlines.** When a surface closes and the face's
ref_count drops to 0, facaded arms `face_kill_ms` (default 20s). A new
REGISTER before that deadline reuses the face.

### Reloading a blueprint

`facade_bind_reload()` uses the REPLACING cutover (hide → rebuild →
`OK_SURFACE(HOT_RELOAD)`). Prefer it over close+register:

```c
char *bp_text = read_file("countdown2.face");
facade_bind_reload(b, bp_text);
free(bp_text);
```

### Face responsibilities

The face must wait for `CLOSE_ACK` / `SURFACE_GONE` before destroying.
On user X: hide first (`facade_face_close`). On `on_hide`: hide widgets,
do not send `CMD_CLOSE`. On `on_prompt_reopen`: show Because dialog;
answer with `facade_face_reopen_ok` / `facade_face_force_close`.

## What You No Longer Do

Facade eliminates several categories of GUI busywork:

| Old World | Facade World |
|-----------|--------------|
| Choose a widget toolkit | Write a blueprint |
| Layout widgets manually | Describe structure declaratively |
| Handle resize events | Face handles it |
| Manage draw/paint cycles | Face handles it |
| Platform-specific rendering | Face handles it |
| Write accessibility code | Face handles it |
| Theme your app | Apply a stylesheet |
| Localise string literals | Use translation keys |

You describe *what* the UI contains. The face determines *how* it appears.
This is not a loss of control. It is a redistribution of labour toward
where it produces value.

## What You Still Do

| Responsibility | Why |
|----------------|-----|
| App logic | Only you know what your app does |
| State management | Your data, your rules |
| Blueprint design | You describe the UI structure |
| Signal/variable naming | You design the API surface |
| Error handling | Your app, your failures |

The separation is clean: blueprints describe structure, logic handles
behaviour, faces handle presentation. Each concern stays in its lane.

## Installing an App

Facade discovers apps by name. Registration is coming soon.

For now, apps are installed manually:

1. Build your app binary
2. Place it in `~/bin/`
3. Place blueprints in `~/.facade/apps/{identity}/blueprints/`
4. Connect to facaded at startup

The identity is `{name}={hash}` where hash is derived from the binary.
This ensures app identity is tied to the executable, not user convention.

## Filesystem Layout

### Framework Data (facade-managed)

```
~/.facade/
  apps/{name}={hash}/
    blueprints/      # your .face files
    i18n/            # translation source
    styles/          # per-app stylesheets
    cache/           # regenerable facade artifacts
```

This is facade's domain. Do not store app-specific data here.

### App Data (your domain)

```
~/.config/{app-name}/           # configuration
~/.local/share/{app-name}/      # persistent state
~/.cache/{app-name}/            # regenerable cache
```

Store your app's own data in XDG directories. Font lists, bookmark
databases, preview images, user preferences — all of this lives outside
facade's framework tree.

This separation is deliberate. Facade owns framework artifacts. You own
your app's state. Neither trespasses on the other.

## Stylesheets

Facade delivers stylesheets to faces as facade-kv text:

```
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

The face applies these to the rendered widgets. You do not style your
app. You describe what you want; the stylesheet determines how it looks.

Users can override styles per-app or globally. Your app does not need to
handle this. The framework resolves precedence.

## Internationalisation

Use translation keys in blueprints:

```
Button[ text(@cancel) ]
Label[ text(@welcome_message) ]
```

Define translations in `.i18n` files. The framework resolves the user's
locale and provides the correct string. Your app receives the translated
text — you never see the original.

Variable interpolation uses `@UPPERCASE` placeholders:

```
@welcome_message = Hello, @USERNAME
```

The framework replaces `@USERNAME` with the runtime value. Your app does
not concatenate strings. It does not format locale-aware messages. It
pushes variables; the framework handles display.

## Tooltips

Every interactive widget should carry a `tooltip(...)`. Faces use hover
text for accessibility (screen readers map `tooltip` / `alt_text` to the
widget description), and `squiz --lint` flags interactive controls that
are missing one (L3).

```c
Button[ text(@save) onclick("save") tooltip(@save_tip) ]
Entry[ placeholder("en-GB") onchange("lang") tooltip(@lang_tip) ]
ComboBox[ options(Var[ bind("levels") default("") ]) onchange("pick")
          tooltip(@level_tip) ]
```

Tooltips are ordinary string properties. They go through the same
Translate pass as `text(...)`, so **yes — tooltips can do i18n**. Prefer
a translation key over a hard-coded English string whenever the control
is user-facing:

```text
Translate[
  language("fr")
  save_tip("Enregistrer les préférences")
  lang_tip("Code de langue principal, par exemple fr ou en-GB")
]
```

Literal tooltips (`tooltip("Reload face list")`) are fine for
developer-facing admin UIs, but they will not switch with the user's
locale. Mixed form works too: `tooltip("Reload — @reload_hint")` where
only `@reload_hint` is translated.

Field labels next to a control can stay short; put the explanation on
the control's tooltip (or on the label itself if the label is the only
hit target).

## Help Windows (Markdown)

Tooltips are one line. For longer help — setup guides, key bindings,
schema notes — open a **second Window** whose body is a `Markdown`
widget. Markdown renders CommonMark (headings, lists, code, bold/italic)
via Pango; no HTML, no browser.

```
App[
  Window[ title("MyApp") width(720) height(520) Box[ orientation("vertical")
    Box[ orientation("horizontal")
      Button[ text("Help") onclick("help_open") tooltip("Open the help window") ]
    ]
    Label[ text(Var[ bind("body") default("Main UI") ]) ]
  ] ]

  Window[ title("MyApp — Help") width(640) height(560) Box[ orientation("vertical")
    Markdown[ text(Var[ bind("help_md") default("# Help\n\n…") ]) ]
    Box[ orientation("horizontal")
      HSpacer[ expandable(true) ]
      Button[ text("Close") onclick("help_close") tooltip("Close only this help window") ]
    ]
  ] ]
]
```

Logic pattern (same as groucho's font picker surface):

1. First `on_surface_ready` → main window; later different id → help window.
2. `help_open` → `facade_bind_register` the same blueprint (or a help-only
   one) if the help surface is not up; push `help_md` once it is ready.
3. `help_close` → `facade_bind_close_surface(bind, help_sid)` and clear
   only the help surface id — do not quit the app when `remaining` still
   includes the main window.

Static help text can live in the blueprint as a literal `Markdown[ text("…") ]`
(or a macro). Dynamic help (context-sensitive, from the DB) should be
pushed as a var: `facade_bind_send_var_string_to(bind, help_sid, "help_md", md)`.

See `apps/brochure/brochure.face` for a single-window Markdown body
driven by a catalog var, and `apps/groucho` for multi-surface
open/close without exiting.

## Building

```bash
# Install the SDK once (headers + pkg-config)
make -C bindings/c install

# Then build your app from anywhere
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)
```

Your app links against `libfacade-bind.so`. This library handles all IPC.
You never touch sockets, NNG, or raw message formatting.

In-tree tests/apps can skip pkg-config and use `config.mk`:

```makefile
include ../../config.mk
CFLAGS += -I$(FACADE_SDK_INC)    # after your own CFLAGS ?=
```

## Language Bindings

Apps can be written in any language that can call C. Bindings wrap
`libfacade-bind.so` and handle the IPC protocol:

| Language | Status | Location | Import |
|----------|--------|----------|--------|
| C | Stable | `bindings/c/` | `#include <facade/facade-bind.h>` |
| Go | Working | `bindings/go/` | `github.com/facade/bindings/go` |
| Python | Working | `bindings/python/` | `from facade import Bind` |
| Perl | Working | `bindings/perl/` | `use Facade::Bind` |

All bindings share the same underlying protocol. See `bindings/plan.md`
for the bind API, wire format, and how to add new language bindings.

## Thread Safety

See [`concurrency.md`](concurrency.md) (C1–C3). Short form for apps:

- **Send** (`facade_bind_send_*`): any thread.
- **Poll / drain / registration**: one owner thread; callbacks fire from
  `facade_bind_poll()` / `facade_bind_drain()` on that thread.
- **From callbacks:** send is allowed; nested poll/drain returns
  `FACADE_BIND_ERR_REENTRANT` (do not re-enter the receive pump).

## Debug Logs

Logging is **runtime**, not compile-time. See [`logging.md`](logging.md)
for policy and [`debug_logs.md`](debug_logs.md) for the how-to.

```c
log_init(NULL);   /* opens $FACADE_HOME/log/<app>.log */
log_info("app started");
```

`log_init(NULL)` derives the path. Never build a log path yourself and
never log to stderr — that is reserved for CLI tools.

### Log Levels

| Level | Macro | Tag | What it logs |
|-------|-------|-----|--------------|
| 1 | `log_error(...)` | ERR | Fatal errors |
| 2 | `log_warn(...)` | WRN | Unexpected conditions (default) |
| 3 | `log_info(...)` | INF | Lifecycle events |
| 4 | `log_debug(...)` | DBG | Diagnostic detail |
| 5 | `log_trace(...)` | TRC | Entry/exit, data dumps |

Channels `log_ipc` / `log_ops` / `log_db` tag lines `IPC`/`OPS`/`DB`
and only emit at level ≥ 4.

### Level control

The level lives in `broker.db` and is pushed to you on HELLO. The
built-in default is **2 (warn)** — a demo app is quiet with zero
configuration. To debug, raise the `global` row in `log_policy` (see
[`debug_logs.md`](debug_logs.md)) and reconnect.

### Where Logs Go

`$FACADE_HOME/log/<app>.log` — one file per process name.

```bash
tools/logs.sh              # show all logs
tools/logs.sh facaded      # tail -f facaded
tools/logs.sh --clear      # wipe all
```

## Minimal Example

```c
#include <facade/facade-bind.h>
#include <stdio.h>
#include <string.h>

static int count = 0;
static uint16_t g_surface_id = 0;

void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    if (strcmp(name, "increment") == 0) {
        count++;
        facade_bind_send_var_int_to(b, surface_id, "count", count);
    } else if (strcmp(name, "reset") == 0) {
        count = 0;
        facade_bind_send_var_int_to(b, surface_id, "count", count);
    }
}

int main(void) {
    facade_bind_t *b = facade_bind_connect("unix:///home/user/.facade/sock/facaded.sock");
    if (!b) return 1;

    facade_bind_on_signal(b, "increment", on_signal, NULL);
    facade_bind_on_signal(b, "reset", on_signal, NULL);

    facade_bind_hello(b, "counter", 0);
    facade_bind_register(b, "counter.face");

    while (1) {
        int rc = facade_bind_poll(b, 100);
        if (rc < 0) break;

        if (g_surface_id == 0) {
            g_surface_id = facade_bind_surface_id(b);
        }
    }

    facade_bind_disconnect(b);
    return 0;
}
```

This is a complete app. It connects, registers a blueprint, handles two
signals, and updates a bound variable. There are no draw calls, no event
loops, no platform code. The face does the rest.

## Real App Patterns

The minimal example shows the core mechanics. Real apps need a few more
patterns that aren't obvious from the API alone.

### CLI Socket Discovery

Apps accept `--facaded-socket <uri>` and fall back to `FACADE_HOME`:

```c
const char *uri = NULL;
for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
        uri = argv[++i];
    else if (!uri)
        uri = argv[i];
}
if (!uri) {
    const char *mh = getenv("FACADE_HOME");
    if (!mh || !*mh) {
        const char *h = getenv("HOME");
        static char mbuf[512];
        snprintf(mbuf, sizeof(mbuf), "%s/.face", h ? h : "/tmp");
        mh = mbuf;
    }
    static char buf[512];
    snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
    uri = buf;
}
```

### File Logging

Apps log to file, not stderr (logging.md):

```c
#include <facade/log.h>

log_init(NULL);   /* $FACADE_HOME/log/<argv0-basename>.log */

// ... app runs ...

log_close();
```

### Surface ID Wait

The surface ID isn't available until the face sends it. Wait in
the event loop:

```c
static uint16_t g_surface_id = 0;

while (running) {
    facade_bind_poll(b, 100);

    if (g_surface_id == 0) {
        g_surface_id = facade_bind_surface_id(b);
        if (g_surface_id) {
            // Face is ready — send initial state
            refresh_all();
        }
    }
}
```

### Entry Values

Entry widgets fire `onchange` signals on every keystroke. Capture the
value in your signal handler:

```c
static char g_search[256] = "";

void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    if (strcmp(name, "search") == 0 && val && type == TAG_STRING) {
        int n = val_len < (int)sizeof(g_search) - 1 ? val_len : (int)sizeof(g_search) - 1;
        memcpy(g_search, val, n);
        g_search[n] = '\0';
        return;
    }
    // ... handle button clicks ...
}
```

A macro simplifies this:

```c
#define CAPTURE(n, buf) do { \
    if (strcmp(name, n) == 0 && val && type == TAG_STRING) { \
        int _n = val_len < (int)sizeof(buf) - 1 ? val_len : (int)sizeof(buf) - 1; \
        memcpy(buf, val, _n); buf[_n] = '\0'; return; \
    } \
} while(0)

// Usage:
CAPTURE("search", g_search);
CAPTURE("email", g_email);
```

### ComboBox Selection (onchange)

ComboBox options are a comma-separated string:

```c
facade_bind_send_var_string_to(b, surface_id, "my_combo", "option1,option2,option3");
```

The face renders these as a dropdown. When the user selects an item and
the widget has `onchange("slot")`, the face sends signal `slot` with the
selected **index as a decimal string** (`"0"`, `"1"`, …) — not the option
text. Some faces may also accept a bare option key; resolve either:

```c
/* Parallel array matching the options string you pushed. */
static const char *g_faces[] = {"veneer", "flintlock", "dandy"};
static int g_face_count = 3;
static char g_face_selected[128] = "";

/* In on_signal, for name == "fac_pick": */
if (strcmp(name, "fac_pick") == 0 && val && type == TAG_STRING) {
    char pick[32];
    int n = val_len < (int)sizeof(pick) - 1 ? val_len : (int)sizeof(pick) - 1;
    memcpy(pick, val, n); pick[n] = '\0';
    char *end = NULL;
    long idx = strtol(pick, &end, 10);
    if (end != pick && idx >= 0 && idx < g_face_count)
        snprintf(g_face_selected, sizeof(g_face_selected), "%s", g_faces[idx]);
    else
        snprintf(g_face_selected, sizeof(g_face_selected), "%s", pick); /* key fallback */
    return;
}
```

If `onchange` is omitted, selection stays in the face — Logic never sees it.

### Admin Apps

Admin apps pass `is_admin=1` in HELLO. They must be listed in the
config's `[prefs] admin` field (comma-separated):

```ini
[prefs]
admin = groucho, fonzie
```

Admin apps can send `CMD_*` messages to modify database state.
Regular apps are rejected.

## Testing

Facade apps are tested with plain C binaries under `test/`. No framework,
no assertions library — just a `main()` that runs checks and exits 0 on
success.

### Test Structure

```
test/
  my_app/
    my_app_test.c      # test source (binary: test_* or *_test)
    Makefile            # build + link
    fixtures/           # test data (.face, .i18n files)
    tmp/                # runtime scratch (gitignored)
    log/                # logs (gitignored)
```

Permanent suites (Makefile + `test_*` binary) must also be wired into
`tools/test.sh`. See `test/readme.md`.

### Writing a Test

```c
#include "../../facade/src/broker/blueprint/blueprint.h"
#include "../../facade/src/broker/store/store.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg) do { \
    tests_run++; \
    if (!(expr)) { \
        log_error("FAIL: %s (line %d)", msg, __LINE__); \
    } else { \
        tests_passed++; \
    } \
} while(0)

static const char *TEST_DB = "tmp/my_test.db";

static void cleanup(void) { remove(TEST_DB); }

static void test_something(void) {
    log_debug("test_something...");
    cleanup();

    facade_store_t *s = store_open(TEST_DB);
    ASSERT(s != NULL, "store_open");

    /* ... your test logic ... */

    store_close(s);
}

int main(void) {
    log_info("my_app tests...");

    test_something();

    log_info("results: %d/%d passed", tests_passed, tests_run);
    cleanup();
    return (tests_passed == tests_run) ? 0 : 1;
}
```

### Test Harness

Shared isolated facade home for integration runs:

```bash
tools/test_harness.sh setup   # create dirs, config, install libs
tools/test_harness.sh start   # start facaded + groucho
tools/test_harness.sh stop    # stop all
tools/test_harness.sh log     # tail facaded log
```

For unit tests, you don't need the harness — just link against the
store and blueprint modules directly.

### Makefile

```makefile
CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../facade/src -I../../facade/src/broker

STORE_OBJS = ../../facade/src/broker/store/store.o \
             ../../facade/src/broker/store/blueprint.o \
             ../../facade/src/broker/store/face.o \
             ../../facade/src/broker/store/i18n.o \
             ../../facade/src/broker/store/cache.o

all: my_app_test

my_app_test: my_app_test.o ../../facade/src/broker/blueprint/blueprint.o $(STORE_OBJS) ../../facade/src/com/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

test: my_app_test
	./my_app_test

clean:
	rm -f *.o my_app_test
	rm -rf tmp/* log/*

.PHONY: all test clean
```

### Running Tests

```bash
# All tests
tools/test.sh

# Specific suite
tools/test.sh parse
tools/test.sh lifecycle

# Your test directly (must run from its own directory — relative paths)
cd test/my_app && make test
```

### Test Data

Use `test/<name>/tmp/` for temporary files and `test/<name>/log/` for
logs (both gitignored). Fixture files (`.face`, `.i18n`) live in
`fixtures/` subdirectories.

## Common Error Patterns

These are real bugs that have been hit. If your app misbehaves, check
these first.

### EINTR kills the event loop

`poll()` returns `-1` with `errno=4` (EINTR) when a signal is delivered
during the wait. If `facade_bind_poll()` returns this raw, the app sees
it as a fatal connection error and exits.

**Symptom**: App connects, receives initial vars, then immediately exits
with "poll error: connection failed". The log shows
`poll returned -1 errno=4 (Interrupted system call)`.

**Cause**: `facade_bind_poll()` returns `poll()`'s raw `-1`, which
maps to `FACADE_BIND_ERR_CONN`. The signal comes from `SIGTERM`/`SIGINT`
handlers, child process reaping, or even X11 events.

**Fix**: The bind library now retries on EINTR (returns 0). If you
implement your own event loop using `facade_bind_fd()` + `poll()`,
always check for EINTR:

```c
int n = poll(&pfd, 1, timeout_ms);
if (n < 0) {
    if (errno == EINTR) continue;
    /* real error */
    break;
}
```

### Veneer starts twice (test scripts)

Test scripts that manually start veneer AND let facaded spawn one end up
with two veneer processes fighting over the same app-channel socket
(`$FACADE_HOME/sock/veneer-<sid>-<nonce>.sock`).

**Symptom**: First veneer gets `FACE_HELLO: unknown session`, second
veneer connects but the first one disrupts session state.

**Fix**: Don't start veneer manually in test scripts. Configure
`[face] default = /path/to/veneer` in the config and let facaded
spawn it after the app registers.

### Brace expansion doesn't work in test scripts

`#!/bin/sh` (dash) doesn't support `{a,b,c}` brace expansion. Test
scripts using `mkdir -p $DIR/{sub1,sub2,sub3}` silently create a
single directory literally named `{sub1,sub2,sub3}`.

**Symptom**: Subdirectories not created, file copies fail with
"Not a directory".

**Fix**: List directories explicitly:
```sh
mkdir -p "$DIR/sub1" "$DIR/sub2" "$DIR/sub3"
```

Or use `#!/bin/bash` if brace expansion is needed.
