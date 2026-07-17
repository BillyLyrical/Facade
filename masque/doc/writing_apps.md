# Writing Apps for Masque

A practical guide for developers building apps on the Masque framework.

## What Masque Gives You

Masque separates your app's logic from its presentation. You write blueprints
(describing what the UI looks like) and logic (describing what it does). A
facade — GTK3, Clay, or something yet unwritten — renders the actual pixels.

You never touch a widget toolkit. You never lay out a button. You never
position a label. You describe structure and meaning; the facade handles
the rest.

This is not a restriction. It is a liberation from decades of GUI fiddling.

## Advantages

**Clean separation.** Logic, UI structure, and rendering live in separate
processes. Changes to one don't affect the others. You can swap GTK3 for
Clay without touching your app.

**No toolkit dependency.** Your app links against `libmasque-bind.so`, not
GTK or Qt. You don't pull in a widget library, an event loop, or a
rendering engine. The binary is small and self-contained.

**Declarative UI.** Blueprints describe *what* the UI contains, not *how*
to render it. No layout calculations, no draw calls, no platform-specific
code. The facade handles the rest.

**Built-in i18n.** Translation keys resolve at display time. Your app
receives the translated string — you never concatenate, format, or
locale-aware anything. The framework handles fallback chains and pluralisation.

**Renderer-agnostic.** One blueprint works with GTK3, Clay, or any future
facade. Your app doesn't know or care which renderer is active.

**Hot reload.** Stylesheets can be updated without restarting the app.
The facade receives the new stylesheet and re-renders. Users see changes
instantly.

**Secure by design.** Blueprints are declarative text. They can't execute
code, access the filesystem, or make network calls. The worst a blueprint
can do is create a large widget tree.

**Versionable.** Blueprints are plain text files. They work with git,
fossil, or any version control system. Diff, merge, blame — all work
as expected.

**Built-in accessibility.** Because blueprints describe structure and
meaning (not pixels), facades can provide accessibility features
automatically. Screen readers, keyboard navigation, high-contrast modes,
and focus management come from the renderer, not from app code. You
don't write accessibility code — the facade handles it.

## Disadvantages

**New mental model.** Masque introduces concepts (blueprints, signals,
vars, facades) that don't exist in traditional GUI programming. There's
a learning curve, even for experienced developers.

**Limited widget set.** You can only use widgets the facade implements.
If you need a widget that doesn't exist, you wait for the facade to
add it or write your own facade.

**No custom widgets.** You can't extend the widget catalog from app code.
The widget set is fixed at compile time by the facade.

**IPC overhead.** Every UI interaction crosses a process boundary.
For most apps this is negligible (sub-millisecond). For high-frequency
updates (60fps animation), it may matter.

**Debugging complexity.** UI issues span three processes (app, masqued,
facade). Tracing a button click from user input to app logic requires
following logs across multiple files.

**No fine-grained control.** You can't position widgets at exact pixel
coordinates. You describe structure; the facade determines layout.
This is intentional but limiting for some use cases.

**Single-threaded.** `libmasque-bind` is not thread-safe. Use from a
single thread. Multi-threaded apps need external synchronisation.

**New tooling.** No IDE support, no visual designers, no existing
ecosystem. You write blueprints in a text editor and run your app to
see the result.

**Masque-specific.** Apps only run inside masqued. They can't be
launched standalone. This is a deliberate trade — you gain renderer
independence but lose standalone execution.

**Compile-time logging.** Log levels are set at build time, not runtime.
Changing verbosity requires recompilation. This keeps the binary small
but makes debugging in production harder.

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   App       │────▶│   masqued   │────▶│   Facade    │
│  (logic)    │     │  (broker)   │     │  (render)   │
│  libbind    │     │             │     │  libface    │
└─────────────┘     └─────────────┘     └─────────────┘
```

The app connects to masqued, registers a blueprint, and receives a widget tree.
The facade renders it. Communication between app and facade is direct — masqued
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
no event loop plumbing. The facade handles rendering, layout, input, and
platform integration.

### Text Formatting

Labels and other text widgets support formatting properties:

```
Label[ text("Important") bold(true) heft("large") ]
Label[ text("Deleted") strikethrough(true) muted(true) ]
Button[ text("Submit") bold(true) ]
```

Available properties: `bold`, `italic`, `strikethrough`, `muted`, `heft`.
These map to Pango attributes in veneer. Other facades implement equivalent
rendering. `heft` accepts "small" (0.8x) or "large" (1.2x).

## Connecting to Masqued

```c
#include "bind.h"

masque_bind_t *b = masque_bind_connect("unix:///home/user/.masque/sock/broker.sock");
masque_bind_hello(b, "my-app", 0);
masque_bind_register(b, "main.masque", NULL);
```

The library manages two connections: one to masqued (for setup), one to the
facade (for data exchange). You see a single handle.

## Receiving the Widget Tree

After registration, the facade sends your widget tree as a series of
callbacks:

```c
masque_bind_on_signal(b, "increment", on_signal, NULL);

void on_signal(masque_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    if (strcmp(name, "increment") == 0) {
        count++;
        masque_bind_send_var_int_to(b, surface_id, "count", count);
    }
}
```

The tree arrives once during handshake. After that, you exchange signals
and variables with the facade. The tree is a description; signals and
vars are the runtime communication.

## Sending Data to the Facade

All send functions require an explicit surface_id. This prevents silent
data loss when an app has multiple windows:

```c
masque_bind_send_var_string_to(b, surface_id, "label", "Hello");
masque_bind_send_var_int_to(b, surface_id, "count", 42);
masque_bind_send_var_float_to(b, surface_id, "ratio", 3.14);
masque_bind_send_var_bool_to(b, surface_id, "enabled", 1);
```

**Why surface_id is required:** Old versions of the API had implicit
functions (`masque_bind_send_var_string`) that routed to a hidden
"active surface". This was a footgun — a single-window app that later
added a second window would silently lose var updates on the new window.
Always pass surface_id explicitly.

Variables update bound properties. When you push `var_int("count", 5)`,
every widget with `Var[ bind("count") ]` updates its display. You do not
know which widget, which renderer, which pixel. You do not need to.

## Bindings

Var is a non-rendering widget that declares a data connection between
a Logic variable and a facade property. It's a child of the widget
whose property it binds:

```
Label[ text("--") Var[ bind("count") ] ]
```

When Logic pushes `var_int("count", 5)`, the facade receives the update
and sets the Label's text to "5". The app never knows which renderer
or which pixel. It just pushes variables.

### How Binding Resolution Works

Var is a child widget in the tree (opcode 4), but it doesn't render.
The facade detects Var children and registers the binding on the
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
ComboBox[ options("") Var[ bind("languages") default("en,fr,de") ] ]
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
Facade enforces mutual exclusion — selecting one deselects the others:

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
masque_bind_send_var_string_to(b, surface_id, "languages", "en,fr,de,es");
```

The facade rebuilds the dropdown with the new options.

### Sending vs Receiving

**Sending** (Logic → Facade): push variables to update widget state.
**Receiving** (Facade → Logic): register callbacks for signals and vars.

```
# Sending: update a label
masque_bind_send_var_string_to(b, surface_id, "status", "Loading...");

# Receiving: user typed in search box
masque_bind_on_var(b, "query", on_query, NULL);
```

## Receiving Data from the Facade

```c
masque_bind_on_var(b, "query", on_query, NULL);

void on_query(masque_bind_t *b, uint16_t surface_id, const char *name,
              uint8_t type, const void *val,
              uint16_t val_len, void *ud) {
    /* val is a string — the user typed something */
    search((const char *)val);
}
```

The facade sends user input as signals or variable updates. You register
callbacks for the names you care about. Everything else is ignored.

## Event Loop

Two approaches:

**Poll-based** (simple):
```c
while (running) {
    int rc = masque_bind_poll(b, 100);
    if (rc < 0) break;
}
```

**Drain-based** (integration with existing event loops):
```c
int fd = masque_bind_fd(b);
while (running) {
    poll(&(struct pollfd){fd, POLLIN, 0}, 1, 100);
    masque_bind_drain(b);
}
```

## Window Close and Quit Lifecycle

When the user closes a window, the three-body protocol ensures clean
shutdown. The three participants — app, masqued, and face — must all
be in the conversation. No participant may exit unilaterally.

### How it works

1. The **face** (facade) detects the window close and sends `CLOSE` to
   masqued.
2. Masqued sets the surface to `SURFACE_CLOSING` and sends
   `LAST_SURFACE` to the app, asking: quit or create a new surface?
3. The **app** responds with `QUIT` (session ends) or `REGISTER` (new
   surface).
4. Masqued sends `CLOSE_ACK` to the face. The face can now exit or
   render the new surface.

### Why this matters

If the face exits before masqued processes the close, masqued sees a
disconnected face on a running surface and assumes a crash — it
respawns the face. This is the **respawn bug**. The three-body
protocol prevents it by ensuring every transition has a message, every
message has a handler, and no participant exits without permission.

### App responsibilities

When `LAST_SURFACE` arrives (via the `on_last_surface` callback or
equivalent), your app must decide:

- **QUIT**: Exit your event loop. Masqued detects the BIND disconnect and cleans up.
- **REGISTER**: Call `masque_bind_register()` with a new blueprint.
  The face stays alive and renders the new surface.

**You must register the callback.** Without `masque_bind_on_last_surface()`,
the message is silently dropped. Your app stays alive with no window:

```c
static void on_last_surface(masque_bind_t *b, uint16_t surface_id,
                            uint32_t running, void *ud) {
    (void)b; (void)running; (void)ud;
    log_info("app: LAST_SURFACE surface=%u running=%u", surface_id, running);
    g_running = 0;
}

/* In main, before the event loop: */
masque_bind_on_last_surface(bind, on_last_surface, NULL);
```

If `running > 0`, other surfaces are still open — your app can keep going.
If `running == 0`, this was the last surface — exit.

If you don't respond within 5 seconds, masqued sends `CLOSE_ACK`
anyway and the face exits. This prevents zombie processes when the app
hangs.

**Face reuse and kill deadlines.** When a surface closes and the face's
ref_count drops to 0, masqued starts a 3-second kill deadline for the
face process. If a new surface is registered before the deadline fires,
the face is reused — masqued clears the kill deadline. Apps that toggle
blueprints (close surface + register new) within 3 seconds rely on this
behaviour. The face must not be killed mid-transition.

### Reloading a blueprint

To switch your app's UI to a different blueprint at runtime, use
`masque_bind_reload()`. It closes all current surfaces, registers the
new blueprint, and suppresses `on_last_surface` / `on_face_crashed`
callbacks during the transition:

```c
char *bp_text = read_file("countdown2.blueprint");
masque_bind_reload(b, bp_text);
free(bp_text);
```

**Why not close + register manually?** Closing old surfaces sends
`LAST_SURFACE` callbacks before the new surface arrives. Without the
reload helper, apps must track a `g_reloading` flag and suppress these
callbacks. Getting this wrong causes the app to exit mid-transition —
a common and hard-to-debug crash.

### Face responsibilities

The face must wait for `CLOSE_ACK` before exiting. It must not call
`gtk_main_quit()` or `exit()` immediately on window destroy. Send
`CLOSE` and wait.

## What You No Longer Do

Masque eliminates several categories of GUI busywork:

| Old World | Masque World |
|-----------|--------------|
| Choose a widget toolkit | Write a blueprint |
| Layout widgets manually | Describe structure declaratively |
| Handle resize events | Facade handles it |
| Manage draw/paint cycles | Facade handles it |
| Platform-specific rendering | Facade handles it |
| Write accessibility code | Facade handles it |
| Theme your app | Apply a stylesheet |
| Localise string literals | Use translation keys |

You describe *what* the UI contains. The facade determines *how* it appears.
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
behaviour, facades handle presentation. Each concern stays in its lane.

## Installing an App

Masque discovers apps by name. Registration is coming soon.

For now, apps are installed manually:

1. Build your app binary
2. Place it in `~/bin/`
3. Place blueprints in `~/.masque/apps/{identity}/blueprints/`
4. Connect to masqued at startup

The identity is `{name}={hash}` where hash is derived from the binary.
This ensures app identity is tied to the executable, not user convention.

## Filesystem Layout

### Framework Data (masque-managed)

```
~/.masque/
  apps/{name}={hash}/
    blueprints/      # your .masque files
    i18n/            # translation source
    styles/          # per-app stylesheets
    cache/           # regenerable masque artifacts
```

This is masque's domain. Do not store app-specific data here.

### App Data (your domain)

```
~/.config/{app-name}/           # configuration
~/.local/share/{app-name}/      # persistent state
~/.cache/{app-name}/            # regenerable cache
```

Store your app's own data in XDG directories. Font lists, bookmark
databases, preview images, user preferences — all of this lives outside
masque's framework tree.

This separation is deliberate. Masque owns framework artifacts. You own
your app's state. Neither trespasses on the other.

## Stylesheets

Masque delivers stylesheets to facades as masque-kv text:

```
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

The facade applies these to the rendered widgets. You do not style your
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

## Building

```bash
cd masque/src/bind
make
cp libmasque-bind.so ~/.masque/lib/
```

Your app links against `libmasque-bind.so`. This library handles all IPC.
You never touch sockets, NNG, or raw message formatting.

## Language Bindings

Apps can be written in any language that can call C. Bindings wrap
`libmasque-bind.so` and handle the IPC protocol:

| Language | Status | Location |
|----------|--------|----------|
| C | Stable | `bindings/c/` |
| Go | Working | `bindings/go/` |
| Python | Working | `bindings/python/` |
| Perl | Broken | — |

All bindings share the same underlying protocol. See `bindings/plan.md`
for the bind API, wire format, and how to add new language bindings.

## Thread Safety

`libmasque-bind` is not thread-safe. Use from a single thread. For
multi-threaded apps, wrap the handle in a mutex or use separate handles
per thread.

## Debug Logs

Masque uses compile-time logging. Control verbosity with `-D` flags
in your Makefile:

```makefile
CFLAGS += -DMASQUE_LOG_LEVEL=5    # 0=off 1=error 2=warn 3=info 4=debug 5=trace
CFLAGS += -DMASQUE_LOG_FILE       # log to file only (no stderr)
CFLAGS += -DMASQUE_LOG_IPC=1      # enable IPC send/recv messages
CFLAGS += -DMASQUE_LOG_OPS=1      # enable opcode emit/parse messages
CFLAGS += -DMASQUE_LOG_TIME=1     # prepend microsecond timestamps
```

### Log Levels

| Level | Macro | Tag | What it logs |
|-------|-------|-----|--------------|
| 1 | `log_error(...)` | ERR | Fatal errors |
| 2 | `log_warn(...)` | WRN | Unexpected conditions |
| 3 | `log_info(...)` | INF | Lifecycle events |
| 4 | `log_debug(...)` | DBG | Diagnostic detail |
| 5 | `log_trace(...)` | TRC | Entry/exit, data dumps |

### Special Channels

| Flag | Tag | What it logs |
|------|-----|--------------|
| `MASQUE_LOG_IPC` | IPC | Every message send/recv/drain |
| `MASQUE_LOG_OPS` | OPS | Opcode emit/parse during tree building |
| `MASQUE_LOG_DB` | DB | Database queries |

### Where Logs Go

With `MASQUE_LOG_FILE` defined: `~/.masque/log/{app-name}.log`
Without: stderr (useful for test binaries, development).

```bash
tools/logs.sh              # show all logs
tools/logs.sh masqued      # tail -f masqued
tools/logs.sh --clear      # wipe all
```

### Enabling Debug in Production

To debug a running app without recompiling everything, rebuild just
your binary with higher log level:

```bash
# Temporary: rebuild with trace logging
make CFLAGS="-DMASQUE_LOG_LEVEL=5 -DMASQUE_LOG_IPC=1"
```

For masqued itself, logs are already at debug level (see
`masque/src/masqued/Makefile`). Check `~/.masque/log/masqued.log`.

## Minimal Example

```c
#include "bind.h"
#include <stdio.h>
#include <string.h>

static int count = 0;
static uint16_t g_surface_id = 0;

void on_signal(masque_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    if (strcmp(name, "increment") == 0) {
        count++;
        masque_bind_send_var_int_to(b, surface_id, "count", count);
    } else if (strcmp(name, "reset") == 0) {
        count = 0;
        masque_bind_send_var_int_to(b, surface_id, "count", count);
    }
}

int main(void) {
    masque_bind_t *b = masque_bind_connect("unix:///home/user/.masque/sock/broker.sock");
    if (!b) return 1;

    masque_bind_on_signal(b, "increment", on_signal, NULL);
    masque_bind_on_signal(b, "reset", on_signal, NULL);

    masque_bind_hello(b, "counter", 0);
    masque_bind_register(b, "counter.masque");

    while (1) {
        int rc = masque_bind_poll(b, 100);
        if (rc < 0) break;

        if (g_surface_id == 0) {
            g_surface_id = masque_bind_surface_id(b);
        }
    }

    masque_bind_disconnect(b);
    return 0;
}
```

This is a complete app. It connects, registers a blueprint, handles two
signals, and updates a bound variable. There are no draw calls, no event
loops, no platform code. The facade does the rest.

## Real App Patterns

The minimal example shows the core mechanics. Real apps need a few more
patterns that aren't obvious from the API alone.

### CLI Socket Discovery

Apps accept `--masqued-socket <uri>` and fall back to `MASQUE_HOME`:

```c
const char *uri = NULL;
for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--masqued-socket") == 0 && i + 1 < argc)
        uri = argv[++i];
    else if (!uri)
        uri = argv[i];
}
if (!uri) {
    const char *mh = getenv("MASQUE_HOME");
    if (!mh || !*mh) {
        const char *h = getenv("HOME");
        static char mbuf[512];
        snprintf(mbuf, sizeof(mbuf), "%s/.masque", h ? h : "/tmp");
        mh = mbuf;
    }
    static char buf[512];
    snprintf(buf, sizeof(buf), "unix://%s/sock/masqued.sock", mh);
    uri = buf;
}
```

### File Logging

Admin apps log to file, not stderr:

```c
#define MASQUE_LOG_FILE
#include "log.h"

char log_path[256];
const char *mh = getenv("MASQUE_HOME");
snprintf(log_path, sizeof(log_path), "%s/log/myapp.log", mh);
log_init(log_path);

// ... app runs ...

log_close();
```

### Surface ID Wait

The surface ID isn't available until the facade sends it. Wait in
the event loop:

```c
static uint16_t g_surface_id = 0;

while (running) {
    masque_bind_poll(b, 100);

    if (g_surface_id == 0) {
        g_surface_id = masque_bind_surface_id(b);
        if (g_surface_id) {
            // Facade is ready — send initial state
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

void on_signal(masque_bind_t *b, uint16_t surface_id, const char *name,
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

### ComboBox Options

ComboBoxes accept a comma-separated string of options:

```c
masque_bind_send_var_string_to(b, surface_id, "my_combo", "option1,option2,option3");
```

The facade renders these as a dropdown. When the user selects one,
the `onchange` signal fires with the selected value.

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

Masque apps are tested with plain C binaries. No framework, no assertions
library — just a `main()` that runs checks and exits 0 on success.

### Test Structure

```
masque/tests/
  my_app/
    my_app_test.c      # test source
    Makefile            # build + link
    fixtures/           # test data (.masque, .i18n files)
```

### Writing a Test

```c
#include "../../src/masqued/blueprint/blueprint.h"
#include "../../src/masqued/store/store.h"
#include "../../src/log.h"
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

static const char *TEST_DB = "/home/masque/dev/Masque/tests/tmp/.masque/log/my_test.db";

static void cleanup(void) { remove(TEST_DB); }

static void test_something(void) {
    log_debug("test_something...");
    cleanup();

    masque_store_t *s = store_open(TEST_DB);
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

The test harness provides a self-contained `MASQUE_HOME` at
`tests/tmp/.masque/` with clean directories:

```bash
tools/test_harness.sh setup   # create dirs, config, install libs
tools/test_harness.sh start   # start masqued + groucho
tools/test_harness.sh stop    # stop all
tools/test_harness.sh log     # tail masqued log
```

For unit tests, you don't need the harness — just link against the
store and blueprint modules directly.

### Makefile

```makefile
CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2 -I../../src -I../../src/masqued

STORE_OBJS = ../../src/masqued/store/store.o \
             ../../src/masqued/store/blueprint.o \
             ../../src/masqued/store/facade.o \
             ../../src/masqued/store/i18n.o \
             ../../src/masqued/store/cache.o

all: my_app_test

my_app_test: my_app_test.o ../../src/masqued/blueprint/blueprint.o $(STORE_OBJS) ../../src/log.o
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

test: my_app_test
	./my_app_test

clean:
	rm -f *.o my_app_test
	rm -rf /home/masque/dev/Masque/tests/tmp/.masque/apps

.PHONY: all test clean
```

### Running Tests

```bash
# All tests
tools/test.sh

# Specific suite
tools/test.sh parse
tools/test.sh i18n

# Your test directly
cd masque/tests/my_app && make test
```

### Test Data

Use `tests/tmp/.masque/` for temporary test files. Clean up after
yourself — the harness wipes this directory between runs.

Fixture files (`.masque`, `.i18n`) live in `fixtures/` subdirectories.
Write them with `write_file()` helpers, not hardcoded strings, so
you can inspect what went wrong.

## Common Error Patterns

These are real bugs that have been hit. If your app misbehaves, check
these first.

### EINTR kills the event loop

`poll()` returns `-1` with `errno=4` (EINTR) when a signal is delivered
during the wait. If `masque_bind_poll()` returns this raw, the app sees
it as a fatal connection error and exits.

**Symptom**: App connects, receives initial vars, then immediately exits
with "poll error: connection failed". The log shows
`poll returned -1 errno=4 (Interrupted system call)`.

**Cause**: `masque_bind_poll()` returns `poll()`'s raw `-1`, which
maps to `MASQUE_BIND_ERR_CONN`. The signal comes from `SIGTERM`/`SIGINT`
handlers, child process reaping, or even X11 events.

**Fix**: The bind library now retries on EINTR (returns 0). If you
implement your own event loop using `masque_bind_fd()` + `poll()`,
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

Test scripts that manually start veneer AND let masqued spawn one end up
with two veneer processes fighting over the same socket path
(`/tmp/veneer-{id}.sock`).

**Symptom**: First veneer gets `FACE_HELLO: unknown session`, second
veneer connects but the first one disrupts session state.

**Fix**: Don't start veneer manually in test scripts. Configure
`[facade] default = /path/to/veneer` in the config and let masqued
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
