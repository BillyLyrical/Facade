# libfacade-bind — App-Facing Library

## Overview

`libfacade-bind.so` is the app-facing library that handles all communication with facaded and faces. Apps never touch raw sockets — they use this library's C API (or Go/Python/Perl bindings).

Build against the **installed C SDK** (see `ai_intro.md` — The C SDK):

```bash
make -C bindings/c install
export PKG_CONFIG_PATH=$HOME/.facade/lib/pkgconfig
cc -o myapp myapp.c $(pkg-config --cflags --libs facade-bind)
```

```c
#include <facade/facade-bind.h>
```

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

1. **BIND phase**: App connects to facaded via BIND socket. Exchanges HELLO, REGISTER, receives OK_SURFACE with FACE URI.
2. **FACE phase**: App connects directly to FACE via the URI received in OK_SURFACE. All signal/var traffic flows directly between app and FACE.

The library manages both connections internally. The app sees a single `facade_bind_t` handle.

## Lifecycle

```
1. facade_bind_connect(uri)     # Connect to facaded
2. facade_bind_hello(name)      # Identify app
3. facade_bind_register(bp)     # Register blueprint
4. [wait for callbacks]         # Tree arrives via on_widget/on_prop/on_done
5. [send/receive signals/vars]  # Direct communication with FACE
6. facade_bind_disconnect()     # Clean up
```

## API Reference

### Connection

```c
facade_bind_t *facade_bind_connect(const char *facaded_uri);
void           facade_bind_disconnect(facade_bind_t *b);
int            facade_bind_fd(const facade_bind_t *b);
```

- `facaded_uri`: URI of facaded's BIND socket (e.g., `unix:///home/user/.facade/sock/facaded.sock`)
- Returns `NULL` on failure
- `facade_bind_fd()` returns the file descriptor for poll/epoll integration

### Session Setup

```c
int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text);
```

- `facade_bind_hello()`: Identify the app. Must be called first.
- `facade_bind_register()`: Register a blueprint (text or DB name).
- After register, the library waits for facaded to spawn a FACE and send the tree.

### Callbacks

Register callbacks before calling `register()`:

```c
/* Widget tree callbacks (called during handshake) */
facade_bind_on_signal(b, "clicked", on_signal_fn, ud);
facade_bind_on_var(b, "count", on_var_fn, ud);
facade_bind_on_var_all(b, on_var_catchall_fn, ud);

/* Lifecycle callbacks */
facade_bind_on_face_crashed(b, on_crash_fn, ud);
facade_bind_on_disconnected(b, on_disconnect_fn, ud);
```

#### Signal Callback

```c
void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud);
```

Called when the FACE sends a signal (e.g., button click). The `name` is the signal name (e.g., "ok"). The `val` is the signal payload.

#### Var Callback

```c
void on_var(facade_bind_t *b, uint16_t surface_id, const char *name,
            uint8_t type, const void *val,
            uint16_t val_len, void *ud);
```

Called when the FACE updates a bound variable. Use `on_var_all` to catch all variables.

#### Lifecycle Callbacks

```c
void on_face_crashed(facade_bind_t *b, void *ud);
void on_disconnected(facade_bind_t *b, void *ud);
```

Called when the FACE process crashes or facaded disconnects. Use these to clean up or retry.

### Sending

After the handoff (when `on_done` fires), send signals and vars directly to the FACE:

```c
/* Typed convenience wrappers */
facade_bind_send_signal_string_to(b, surface_id, "clicked", "ok");
facade_bind_send_signal_int_to(b, surface_id, "count", 42);
facade_bind_send_signal_none_to(b, surface_id, "refresh");

facade_bind_send_var_string_to(b, surface_id, "label", "Hello");
facade_bind_send_var_int_to(b, surface_id, "count", 42);
facade_bind_send_var_float_to(b, surface_id, "ratio", 3.14);
facade_bind_send_var_bool_to(b, surface_id, "enabled", 1);
```

### Event Loop

Two options for event processing:

#### Option 1: Poll-based (for main loops)

```c
while (running) {
    int rc = facade_bind_poll(b, 100);  /* 100ms timeout */
    if (rc < 0) break;  /* error or disconnect */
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

See `capture.md` for wire protocol details.

## Error Handling

All functions return 0 on success, negative error code on failure:

| Error | Meaning |
|-------|---------|
| `FACADE_BIND_ERR_CONN` | Connection failed |
| `FACADE_BIND_ERR_SEND` | Send failed |
| `FACADE_BIND_ERR_RECV` | Receive failed (disconnect) |
| `FACADE_BIND_ERR_PROTO` | Protocol error |
| `FACADE_BIND_ERR_NOMEM` | Out of memory |

```c
const char *err = facade_bind_error_string(rc);
fprintf(stderr, "Error: %s\n", err);
```

## Value Types

| Type | Tag | Value Format |
|------|-----|--------------|
| String | `TAG_STRING` (1) | `const char *` |
| Int | `TAG_INT` (2) | `int32_t *` (8 bytes) |
| Float | `TAG_FLOAT` (3) | `double *` (8 bytes) |
| Bool | `TAG_BOOL` (4) | `uint8_t *` (1 byte) |

## Example: Minimal App

```c
#include <facade/facade-bind.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    printf("Signal: %s\n", name);
    if (strcmp(name, "quit") == 0)
        facade_bind_send_shutdown(b);
}

int main(void) {
    facade_bind_t *b = facade_bind_connect("unix:///home/user/.facade/sock/facaded.sock");
    if (!b) return 1;

    facade_bind_on_signal(b, "quit", on_signal, NULL);

    facade_bind_hello(b, "my-app", 0);
    facade_bind_register(b, "main.face");

    while (1) {
        int rc = facade_bind_poll(b, 100);
        if (rc < 0) break;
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
