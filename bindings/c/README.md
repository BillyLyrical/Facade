# Facade C SDK

C development kit for the Facade IPC framework. Build apps and faces that
communicate with facaded and each other over Unix domain sockets.

## Quick Start

```bash
# Install headers and pkg-config files
make install

# Build an app
export PKG_CONFIG_PATH=~/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)

# Build a face
cc -o myface myface.c $(pkg-config --cflags --libs facade-face)
```

## Requirements

- C99 compiler
- libnng (NNG library)
- facaded running (`~/.facade/sock/facaded.sock`)

## Install

```bash
make install          # installs to ~/.facade/
make install PREFIX=/usr/local  # or system-wide
```

This copies:
- `~/.facade/include/facade/facade-bind.h`
- `~/.facade/include/facade/facade-face.h`
- `~/.facade/lib/pkgconfig/facade-bind.pc`
- `~/.facade/lib/pkgconfig/facade-face.pc`

The shared libraries themselves (`libfacade-bind.so`, `libfacade-face.so`)
must be installed separately from the facade build:

```bash
make -C ../../facade/src/bind install
make -C ../../facade/src/face install
```

## Build Examples

```bash
make example
./example_app
```

## API Overview

### App (libfacade-bind)

```c
#include <facade/facade-bind.h>

/* Connect */
facade_bind_t *b = facade_bind_connect("unix:///path/to/facaded.sock");

/* Handshake */
facade_bind_hello(b, "myapp", 0);
facade_bind_register(b, blueprint_text);

/* Callbacks */
facade_bind_on_var(b, "counter", my_var_fn, NULL);
facade_bind_on_signal(b, "click", my_signal_fn, NULL);
facade_bind_on_surface_ready(b, my_ready_fn, NULL);
facade_bind_on_face_crashed(b, my_crashed_fn, NULL);

/* Event loop */
while (running) {
    facade_bind_poll(b, 100);  /* blocks up to 100ms */
    facade_bind_drain(b);      /* processes all pending */
}

/* Send */
facade_bind_send_var_string_to(b, surface_id, "counter", "42");
facade_bind_send_signal_string_to(b, surface_id, "click", "pressed");

/* Cleanup */
facade_bind_disconnect(b);
```

**Re-publish on surface ready.** Bind caches every `send_var` and
replays the cache on `OK_SURFACE` reconnect (`FACE_SWAP`, `HOT_RELOAD`,
`FACE_RESTARTED`). That covers values the app has already sent. A
freshly attached face has no history — if a var was never sent (or the
cache missed), the face paints its `default`. On every
`on_surface_ready`, push a snapshot of authoritative UI state
(option lists, labels, current selection). Do not treat
“value unchanged ⇒ skip send” as safe across a seat change.
Full contract: `facade/doc/writing_apps.md` → *Re-publish on surface ready*.

### Face (libfacade-face)

```c
#include <facade/facade-face.h>

/* Connect (session_id from facaded) */
facade_face_conn_t *f = facade_face_connect(facaded_uri, session_id);

/* Declare capabilities */
uint32_t widgets[] = {3, 5, 6, 18}; /* Window, Box, Label, Button */
facade_face_set_capabilities(f, widgets, 4, NULL, 0);

/* Register callbacks */
facade_face_on_widget(f, on_widget, NULL);
facade_face_on_prop(f, on_prop, NULL);
facade_face_on_done(f, on_done, NULL);
facade_face_on_var(f, on_var, NULL);
facade_face_on_signal(f, on_signal, f);

/* Start listening for apps */
facade_face_hello(f, "unix:///path/to/my-face.sock");

/* Event loop */
while (running) {
    facade_face_poll(f, 50);
    facade_face_drain(f);
}

facade_face_disconnect(f);
```

## Callback Signatures

Topology A: every callback carries `surface_id` (which window).

```c
/* Variable update from face */
void var_fn(facade_bind_t *b, uint16_t surface_id, const char *name,
            uint8_t type, const void *val, uint16_t val_len, void *ud);

/* Signal from face */
void signal_fn(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val, uint16_t val_len, void *ud);

/* Face process crashed */
void crashed_fn(facade_bind_t *b, void *ud);

/* Surface live (first connect or after swap/reload) — re-push snapshot */
void ready_fn(facade_bind_t *b, uint16_t surface_id, uint8_t reason, void *ud);

/* Widget tree parsed (face side) */
void widget_fn(uint16_t session_id, uint16_t surface_id, int32_t widget_type,
               uint32_t node_id, uint8_t child_count,
               const uint32_t *child_ids, void *ud);

/* Tree fully parsed (face side) */
void done_fn(uint16_t session_id, uint16_t surface_id, void *ud);
```

## Value Types

| Constant | Value | C type |
|----------|-------|--------|
| `TAG_STRING` | 1 | `const char *` |
| `TAG_INT` | 2 | `int32_t` |
| `TAG_FLOAT` | 3 | `double` |
| `TAG_BOOL` | 4 | `int` (0 or 1) |

## pkg-config

```bash
pkg-config --cflags facade-bind     # -I$PREFIX/include
pkg-config --libs facade-bind       # -L$PREFIX/lib -lfacade-bind -lipc -lnng -lpthread
pkg-config --cflags facade-face     # -I$PREFIX/include
pkg-config --libs facade-face       # -L$PREFIX/lib -lfacade-face -lipc -lnng -lpthread
```

## Project Structure

```
bindings/c/
├── facade-bind.pc        # pkg-config for apps (Version: 2025)
├── facade-face.pc        # pkg-config for faces
├── examples/
│   ├── example_app.c     # Minimal app
│   └── example_facade.c  # Minimal face
├── Makefile              # install SDK + build examples
└── README.md             # This file
```

Public headers live in the year-versioned SDK tree (not here):

```
facade/sdk/2025/include/facade/
├── facade-bind.h         # umbrella → bind.h
├── facade-face.h         # umbrella → face.h
├── bind.h                # symlink to live API
├── face.h
├── log.h
├── opcodes.h
└── wire.h
```

`make install` copies that tree (dereferenced) to `$PREFIX/include/facade/`
and writes the `.pc` files under `$PREFIX/lib/pkgconfig/`.

## License

Facade Framework License
