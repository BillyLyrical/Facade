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
- facaded running (`~/.facade/sock/bind.sock`)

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
cd ~/dev/Facade/facade/src/bind && make install
cd ~/dev/Facade/facade/src/face && make install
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
facade_bind_t *b = facade_bind_connect("unix:///path/to/bind.sock");

/* Handshake */
facade_bind_hello(b, "myapp", 0);
facade_bind_register(b, blueprint_text);

/* Callbacks */
facade_bind_on_var(b, "counter", my_var_fn, NULL);
facade_bind_on_signal(b, "click", my_signal_fn, NULL);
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

```c
/* Variable update from face */
void var_fn(facade_bind_t *b, const char *name, uint8_t type,
            const void *val, uint16_t val_len, void *ud);

/* Signal from face */
void signal_fn(facade_bind_t *b, const char *name, uint8_t type,
               const void *val, uint16_t val_len, void *ud);

/* Face process crashed */
void crashed_fn(facade_bind_t *b, void *ud);

/* Widget tree parsed (face side) */
void widget_fn(uint16_t surface_id, int32_t widget_type,
               uint32_t node_id, void *ud);

/* Tree fully parsed (face side) */
void done_fn(uint16_t surface_id, void *ud);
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
pkg-config --cflags facade-bind     # -I~/.facade/include
pkg-config --libs facade-bind       # -L~/.facade/lib -lfacade-bind -lfacade-ipc
pkg-config --cflags facade-face     # -I~/.facade/include
pkg-config --libs facade-face       # -L~/.facade/lib -lfacade-face -lfacade-ipc
```

## Project Structure

```
bindings/c/
├── facade/
│   ├── facade-bind.h     # App-facing API (umbrella header)
│   └── facade-face.h     # Face-facing API (umbrella header)
├── facade-bind.pc        # pkg-config for apps
├── facade-face.pc        # pkg-config for faces
├── examples/
│   ├── example_app.c     # Minimal app
│   └── example_face.c  # Minimal face
├── Makefile              # Install + build examples
└── README.md             # This file
```

## License

Facade Framework License
