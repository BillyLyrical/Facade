# Masque C SDK

C development kit for the Masque IPC framework. Build apps and facades that
communicate with masqued and each other over Unix domain sockets.

## Quick Start

```bash
# Install headers and pkg-config files
make install

# Build an app
export PKG_CONFIG_PATH=~/.masque/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs masque-bind)

# Build a facade
cc -o myfacade myfacade.c $(pkg-config --cflags --libs masque-face)
```

## Requirements

- C99 compiler
- libnng (NNG library)
- masqued running (`~/.masque/sock/bind.sock`)

## Install

```bash
make install          # installs to ~/.masque/
make install PREFIX=/usr/local  # or system-wide
```

This copies:
- `~/.masque/include/masque/masque-bind.h`
- `~/.masque/include/masque/masque-face.h`
- `~/.masque/lib/pkgconfig/masque-bind.pc`
- `~/.masque/lib/pkgconfig/masque-face.pc`

The shared libraries themselves (`libmasque-bind.so`, `libmasque-face.so`)
must be installed separately from the masque build:

```bash
cd ~/dev/Masque/masque/src/bind && make install
cd ~/dev/Masque/masque/src/face && make install
```

## Build Examples

```bash
make example
./example_app
```

## API Overview

### App (libmasque-bind)

```c
#include <masque/masque-bind.h>

/* Connect */
masque_bind_t *b = masque_bind_connect("unix:///path/to/bind.sock");

/* Handshake */
masque_bind_hello(b, "myapp", 0);
masque_bind_register(b, blueprint_text);

/* Callbacks */
masque_bind_on_var(b, "counter", my_var_fn, NULL);
masque_bind_on_signal(b, "click", my_signal_fn, NULL);
masque_bind_on_face_crashed(b, my_crashed_fn, NULL);

/* Event loop */
while (running) {
    masque_bind_poll(b, 100);  /* blocks up to 100ms */
    masque_bind_drain(b);      /* processes all pending */
}

/* Send */
masque_bind_send_var_string_to(b, surface_id, "counter", "42");
masque_bind_send_signal_string_to(b, surface_id, "click", "pressed");

/* Cleanup */
masque_bind_disconnect(b);
```

### Facade (libmasque-face)

```c
#include <masque/masque-face.h>

/* Connect (session_id from masqued) */
masque_face_conn_t *f = masque_face_connect(masqued_uri, session_id);

/* Declare capabilities */
uint32_t widgets[] = {3, 5, 6, 18}; /* Window, Box, Label, Button */
masque_face_set_capabilities(f, widgets, 4, NULL, 0);

/* Register callbacks */
masque_face_on_widget(f, on_widget, NULL);
masque_face_on_prop(f, on_prop, NULL);
masque_face_on_done(f, on_done, NULL);
masque_face_on_var(f, on_var, NULL);
masque_face_on_signal(f, on_signal, f);

/* Start listening for apps */
masque_face_hello(f, "unix:///path/to/my-facade.sock");

/* Event loop */
while (running) {
    masque_face_poll(f, 50);
    masque_face_drain(f);
}

masque_face_disconnect(f);
```

## Callback Signatures

```c
/* Variable update from facade */
void var_fn(masque_bind_t *b, const char *name, uint8_t type,
            const void *val, uint16_t val_len, void *ud);

/* Signal from facade */
void signal_fn(masque_bind_t *b, const char *name, uint8_t type,
               const void *val, uint16_t val_len, void *ud);

/* Face process crashed */
void crashed_fn(masque_bind_t *b, void *ud);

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
pkg-config --cflags masque-bind     # -I~/.masque/include
pkg-config --libs masque-bind       # -L~/.masque/lib -lmasque-bind -lmasque-ipc
pkg-config --cflags masque-face     # -I~/.masque/include
pkg-config --libs masque-face       # -L~/.masque/lib -lmasque-face -lmasque-ipc
```

## Project Structure

```
bindings/c/
├── masque/
│   ├── masque-bind.h     # App-facing API (umbrella header)
│   └── masque-face.h     # Facade-facing API (umbrella header)
├── masque-bind.pc        # pkg-config for apps
├── masque-face.pc        # pkg-config for facades
├── examples/
│   ├── example_app.c     # Minimal app
│   └── example_facade.c  # Minimal facade
├── Makefile              # Install + build examples
└── README.md             # This file
```

## License

Masque Framework License
