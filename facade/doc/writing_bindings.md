# libfacade-bind — App-Facing Library

## Overview

`libfacade-bind.so` is the app-facing library that handles all communication
with facaded and faces. Apps never touch raw sockets — they use this
library's C API (or Go/Python/Perl bindings).

Build against the **installed C SDK** (see `ai_intro.md` — The C SDK):

```bash
make -C bindings/c install
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)
```

```c
#include <facade/facade-bind.h>
```

## Language Bindings

The C API below is the contract. Language bindings wrap it (apps only —
faces use `libfacade-face` and remain C):

| Language | Package | Usage guide |
|----------|---------|-------------|
| C | `facade-bind.h` | this file + [`bindings/c/README.md`](../../bindings/c/README.md) |
| Go | `github.com/facade/bindings/go` | [`bindings/go/README.md`](../../bindings/go/README.md) |
| Python | `from facade import Bind` | [`bindings/python/README.md`](../../bindings/python/README.md) |
| Perl | `Facade::Bind` | [`bindings/perl/README.md`](../../bindings/perl/README.md) |

Method names and value marshalling differ per language; the wire
semantics (surface_id in the header, var cache, ready-time snapshot)
are identical. Wire rules / trampolines: [`bindings/plan.md`](../../bindings/plan.md).

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   App A     │     │   facaded   │     │   FACE 1    │
│             │────▶│  (broker)   │────▶│  (veneer)   │
│  libbind    │     │             │     │  libface    │
└─────────────┘     └─────────────┘     └─────────────┘
       │                                      ▲
       │         ┌─────────────┐              │
       └────────▶│   FACE 1    │──────────────┘
                 │  (direct)   │
                 └─────────────┘
```

### Connection Phases

1. **BIND phase**: App connects to facaded via the BIND socket
   (`unix://$FACADE_HOME/sock/facaded.sock`). Exchanges HELLO, REGISTER,
   receives `OK_SURFACE` with the FACE URI.
2. **FACE phase**: App connects directly to the FACE via that URI. All
   signal/var traffic flows directly between app and FACE.

The library manages both connections internally. The app sees a single
`facade_bind_t` handle.

## Lifecycle

```
1. facade_bind_connect(uri)       # Connect to facaded
2. facade_bind_hello(name, 0)     # Identify app
3. facade_bind_register(bp)       # Register blueprint
4. on_surface_ready(...)          # Surface live — re-push snapshot
5. [send/receive signals/vars]    # Direct communication with FACE
6. facade_bind_disconnect()       # Clean up
```

Register callbacks before `register()`. There is no widget-tree callback
on the bind side — the face owns the tree. Bind sees vars, signals, and
surface lifecycle.

## Re-publish on surface ready

Bind caches every `send_var` and, on `OK_SURFACE` reconnect
(`FACE_SWAP`, `HOT_RELOAD`, `FACE_RESTARTED`), replays that cache to the
new face. That half is free.

The cache only holds what you have already sent. A freshly attached face
has no history — if a var was never sent (or the cache missed), the face
paints its `default`. **On every `on_surface_ready`, re-push a snapshot
of authoritative UI state**: option lists, labels, current selection.
Do not treat “value unchanged ⇒ skip send” as safe across a seat change.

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
`REASON_HOT_RELOAD` / `REASON_FACE_RESTARTED` after a cutover (see
`wire.h`). Same snapshot contract in all cases. Change-gating live
updates is fine; skipping the ready-time snapshot is not.

Fire order (from `bind.h`): list add → reloading clear → this callback
→ existing var replay. Push your snapshot in the callback.

Normative contract: [`writing_apps.md`](writing_apps.md) →
*Re-publish on surface ready*. Language examples live in each binding
README.

## API Reference

### Connection

```c
facade_bind_t *facade_bind_connect(const char *facaded_uri);
void           facade_bind_disconnect(facade_bind_t *b);
int            facade_bind_fd(const facade_bind_t *b);
```

- `facaded_uri`: URI of facaded's BIND socket
  (default `unix://$FACADE_HOME/sock/facaded.sock`)
- Returns `NULL` on failure
- `facade_bind_fd()` returns the file descriptor for poll/epoll integration

### Session Setup

```c
int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text);
int facade_bind_reload(facade_bind_t *b, const char *bp_text);   /* admin */
int facade_bind_quit(facade_bind_t *b);
```

- `facade_bind_hello()`: Identify the app. Must be called first.
  `is_admin=1` unlocks `reload` and the `facade_bind_cmd_*` family.
- `facade_bind_register()`: Register a blueprint (text or DB name).
  After register, the library waits for facaded to spawn a FACE and
  deliver `OK_SURFACE`.

### Surfaces

```c
uint16_t facade_bind_surface_id(const facade_bind_t *b);   /* 0 = none yet */
int      facade_bind_set_surface(facade_bind_t *b, uint16_t surface_id);
uint32_t facade_bind_surface_count(const facade_bind_t *b);
uint16_t facade_bind_surface_at(const facade_bind_t *b, int index);

int facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id);
int facade_bind_reopen_surface(facade_bind_t *b, uint16_t surface_id,
                               const char *because_text);
```

`surface_id` is **per connection** (1, 2, 3, …), not system-wide. The
broker routes by your session plus this local index. Typed `send_*_to`
helpers take an explicit `surface_id` for multi-window apps.

### Callbacks

Register callbacks before calling `register()`:

```c
/* Traffic */
facade_bind_on_signal(b, "clicked", on_signal_fn, ud);
facade_bind_on_var(b, "count", on_var_fn, ud);
facade_bind_on_var_all(b, on_var_catchall_fn, ud);

/* Lifecycle */
facade_bind_on_surface_ready(b, on_ready_fn, ud);
facade_bind_on_surface_closed(b, on_closed_fn, ud);
facade_bind_on_face_crashed(b, on_crash_fn, ud);
facade_bind_on_disconnected(b, on_disconnect_fn, ud);

/* Admin / toolkit */
facade_bind_on_ack(b, on_ack_fn, ud);
facade_bind_on_state(b, on_state_fn, ud);
facade_bind_on_capture(b, on_capture_fn, ud);
```

#### Signal / Var Callbacks

```c
void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud);

void on_var(facade_bind_t *b, uint16_t surface_id, const char *name,
            uint8_t type, const void *val,
            uint16_t val_len, void *ud);
```

`name` is the signal/var name. `val`/`val_len` carry the typed payload
(see Value Types). `val == NULL` means no value. Use `on_var_all` to
catch every variable.

#### Surface Ready / Closed

```c
/* Surface live (first connect or after swap/reload) — re-push snapshot */
void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                      uint8_t reason, void *ud);

/* Surface went away (reason REASON_*, remaining siblings, Because text) */
void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                       uint8_t reason, uint32_t remaining,
                       const char *text, void *ud);
```

`on_surface_closed` fires only for sids that were in the live list, and
never while `facade_bind_reload()` is in progress.

#### Lifecycle Callbacks

```c
void on_face_crashed(facade_bind_t *b, void *ud);
void on_disconnected(facade_bind_t *b, void *ud);
void on_ack(facade_bind_t *b, int ok, const char *msg, void *ud);
void on_state(facade_bind_t *b, uint8_t cmd,
              const uint8_t *payload, uint16_t len, void *ud);
```

Called when the FACE process crashes, facaded disconnects, an admin
command is ACKed/NACKed, or a raw `STATE_*` payload arrives.

### Sending

After the handoff (when the surface is ready), send signals and vars
directly to the FACE:

```c
/* Typed convenience wrappers — explicit surface */
facade_bind_send_signal_string_to(b, surface_id, "clicked", "ok");
facade_bind_send_signal_int_to(b, surface_id, "count", 42);
facade_bind_send_signal_float_to(b, surface_id, "ratio", 3.14);
facade_bind_send_signal_none_to(b, surface_id, "refresh");

facade_bind_send_var_string_to(b, surface_id, "label", "Hello");
facade_bind_send_var_int_to(b, surface_id, "count", 42);
facade_bind_send_var_float_to(b, surface_id, "ratio", 3.14);
facade_bind_send_var_bool_to(b, surface_id, "enabled", 1);
```

Generic `facade_bind_send_signal_to` / `facade_bind_send_var_to` take an
explicit tag + value pointer. Bind **caches every `send_var`** and
replays the cache on surface reconnect — see *Re-publish on surface
ready* above.

### Event Loop

Two options for event processing:

#### Option 1: Poll-based (for main loops)

```c
while (running) {
    int rc = facade_bind_poll(b, 100);  /* 100ms timeout */
    if (rc < 0) break;  /* error or disconnect */
    facade_bind_drain(b);
}
```

#### Option 2: Drain-based (for integration with other event loops)

```c
int fd = facade_bind_fd(b);
while (running) {
    poll(&(struct pollfd){fd, POLLIN, 0}, 1, 100);
    facade_bind_drain(b);  /* process all pending events */
}
```

#### Option 3: Manual fd (for epoll/kqueue)

```c
int fd = facade_bind_fd(b);
/* Add fd to your epoll/kqueue set */
/* When fd becomes readable, call: */
facade_bind_drain(b);
```

### Shutdown

```c
/* Send shutdown request to facaded (for testing) */
facade_bind_send_shutdown(b);

/* Disconnect (sends QUIT to facaded) */
facade_bind_disconnect(b);
```

### Capture

```c
typedef void (*facade_capture_fn)(facade_bind_t *b, uint16_t surface_id,
                                  const uint8_t *png, uint32_t png_len, void *ud);

int facade_bind_on_capture(facade_bind_t *b, facade_capture_fn fn, void *ud);
int facade_bind_capture_surface(facade_bind_t *b, uint16_t surface_id);
```

Request a PNG image of a rendered surface. The callback fires once
with the image data, or `png_len = 0` if the face does not support
capture or the request failed.

```c
static void on_capture(facade_bind_t *b, uint16_t surface_id,
                       const uint8_t *png, uint32_t png_len, void *ud) {
    if (png_len == 0) return;
    FILE *f = fopen("screenshot.png", "wb");
    fwrite(png, 1, png_len, f);
    fclose(f);
}

facade_bind_on_capture(b, on_capture, NULL);
facade_bind_capture_surface(b, surface_id);
```

See [`capture.md`](capture.md) for wire protocol details.

### Admin Commands

`is_admin=1` unlocks `facade_bind_cmd_*` (blueprints, faces, prefs,
i18n, fonts, styles, queries). These are the same verbs `facade-ctl`
sends on the face socket; see [`facade_ctl.md`](facade_ctl.md) and
`bind.h` for the full list (`cmd_set_language`, `cmd_import_i18n`,
`cmd_switch_face`, …). Responses arrive via `on_state` / `on_ack`.

## Error Handling

All functions return 0 on success, negative error code on failure:

| Error | Meaning |
|-------|---------|
| `FACADE_BIND_ERR_CONN` | Connection failed |
| `FACADE_BIND_ERR_SEND` | Send failed |
| `FACADE_BIND_ERR_RECV` | Receive failed (disconnect) |
| `FACADE_BIND_ERR_PROTO` | Protocol error |
| `FACADE_BIND_ERR_NOMEM` | Out of memory |
| `FACADE_BIND_ERR_REENTRANT` | Nested `poll`/`drain` from a callback |

```c
const char *err = facade_bind_error_string(rc);
fprintf(stderr, "Error: %s\n", err);
```

## Value Types

| Type | Tag | Value Format |
|------|-----|--------------|
| String | `TAG_STRING` (1) | `const char *` (`val_len` = length) |
| Int | `TAG_INT` (2) | `int32_t` (4 bytes) |
| Float | `TAG_FLOAT` (3) | `double` (8 bytes) |
| Bool | `TAG_BOOL` (4) | `uint8_t` (1 byte, 0 or 1) |

In callbacks, `type` is the tag and `val` points at the payload
(`val_len` bytes). `val == NULL` means no value.

## Example: Minimal App

```c
#include <facade/facade-bind.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static uint16_t g_sid;

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
    (void)surface_id; (void)type; (void)val; (void)val_len; (void)ud;
    printf("Signal: %s\n", name);
    if (strcmp(name, "quit") == 0)
        facade_bind_send_shutdown(b);
}

/* Snapshot re-published on every surface-ready (face swap / reload). */
static void push_state(facade_bind_t *b) {
    facade_bind_send_var_string_to(b, g_sid, "title", "Hello");
}

static void on_ready(facade_bind_t *b, uint16_t surface_id,
                     uint8_t reason, void *ud) {
    (void)reason; (void)ud;
    g_sid = surface_id;
    push_state(b);
}

int main(void) {
    facade_bind_t *b = facade_bind_connect(
        "unix:///home/user/.facade/sock/facaded.sock");
    if (!b) return 1;

    facade_bind_on_signal(b, "quit", on_signal, NULL);
    facade_bind_on_surface_ready(b, on_ready, NULL);

    facade_bind_hello(b, "my-app", 0);
    facade_bind_register(b, "main.face");

    while (1) {
        int rc = facade_bind_poll(b, 100);
        if (rc < 0) break;
        facade_bind_drain(b);
    }

    facade_bind_disconnect(b);
    return 0;
}
```

## Thread Safety

See [`concurrency.md`](concurrency.md) (C1–C3). Short form:

- **Send**: any thread.
- **Poll / drain / registration**: one owner thread; callbacks fire from
  `facade_bind_poll()` / `facade_bind_drain()` on that thread.
- **From callbacks:** send allowed; nested poll/drain →
  `FACADE_BIND_ERR_REENTRANT`.

## Building

```bash
# SDK install (once) — headers + .pc into $FACADE_HOME
make -C bindings/c install

# Then from anywhere
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)
```

Links against: `libfacade-bind.so`, `libipc.a` (static), NNG (`libnng`).
pkg-config supplies all of these plus the rpath.

## See also

- App authoring (blueprint + vars): [`writing_apps.md`](writing_apps.md)
- Hot reload / face swap: [`hot_reload.md`](hot_reload.md)
- Capture wire: [`capture.md`](capture.md)
- Concurrency rules: [`concurrency.md`](concurrency.md)
- Bind header (authoritative API): `facade/src/bind/bind.h`
