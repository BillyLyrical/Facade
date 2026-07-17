# libmasque-bind — App-Facing Library

## Overview

`libmasque-bind.so` is the app-facing library that handles all communication with masqued and facades. Apps never touch raw sockets — they use this library's C API (or Perl bindings).

## Architecture

```
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│   App A     │     │   masqued   │     │   FACE 1    │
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

1. **BIND phase**: App connects to masqued via BIND socket. Exchanges HELLO, REGISTER, receives OK_SURFACE with FACE URI.
2. **FACE phase**: App connects directly to FACE via the URI received in OK_SURFACE. All signal/var traffic flows directly between app and FACE.

The library manages both connections internally. The app sees a single `masque_bind_t` handle.

## Lifecycle

```
1. masque_bind_connect(uri)     # Connect to masqued
2. masque_bind_hello(name)      # Identify app
3. masque_bind_register(bp)     # Register blueprint
4. [wait for callbacks]         # Tree arrives via on_widget/on_prop/on_done
5. [send/receive signals/vars]  # Direct communication with FACE
6. masque_bind_disconnect()     # Clean up
```

## API Reference

### Connection

```c
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);
int            masque_bind_fd(const masque_bind_t *b);
```

- `masqued_uri`: URI of masqued's BIND socket (e.g., `unix:///home/user/.masque/sock/broker.sock`)
- Returns `NULL` on failure
- `masque_bind_fd()` returns the file descriptor for poll/epoll integration

### Session Setup

```c
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text,
                         const char *facade_pref);
```

- `masque_bind_hello()`: Identify the app. Must be called first.
- `masque_bind_register()`: Register a blueprint (text or DB name) and optional facade preference.
- After register, the library waits for masqued to spawn a FACE and send the tree.

### Callbacks

Register callbacks before calling `register()`:

```c
/* Widget tree callbacks (called during handshake) */
masque_bind_on_signal(b, "clicked", on_signal_fn, ud);
masque_bind_on_var(b, "count", on_var_fn, ud);
masque_bind_on_var_all(b, on_var_catchall_fn, ud);

/* Lifecycle callbacks */
masque_bind_on_face_crashed(b, on_crash_fn, ud);
masque_bind_on_disconnected(b, on_disconnect_fn, ud);
```

#### Signal Callback

```c
void on_signal(masque_bind_t *b, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud);
```

Called when the FACE sends a signal (e.g., button click). The `name` is the signal name (e.g., "ok"). The `val` is the signal payload.

#### Var Callback

```c
void on_var(masque_bind_t *b, const char *name,
            uint8_t type, const void *val,
            uint16_t val_len, void *ud);
```

Called when the FACE updates a bound variable. Use `on_var_all` to catch all variables.

#### Lifecycle Callbacks

```c
void on_face_crashed(masque_bind_t *b, void *ud);
void on_disconnected(masque_bind_t *b, void *ud);
```

Called when the FACE process crashes or masqued disconnects. Use these to clean up or retry.

### Sending

After the handoff (when `on_done` fires), send signals and vars directly to the FACE:

```c
/* Typed convenience wrappers */
masque_bind_send_signal_string_to(b, surface_id, "clicked", "ok");
masque_bind_send_signal_int_to(b, surface_id, "count", 42);
masque_bind_send_signal_none_to(b, surface_id, "refresh");

masque_bind_send_var_string_to(b, surface_id, "label", "Hello");
masque_bind_send_var_int_to(b, surface_id, "count", 42);
masque_bind_send_var_float_to(b, surface_id, "ratio", 3.14);
masque_bind_send_var_bool_to(b, surface_id, "enabled", 1);
```

### Event Loop

Two options for event processing:

#### Option 1: Poll-based (for main loops)

```c
while (running) {
    int rc = masque_bind_poll(b, 100);  /* 100ms timeout */
    if (rc < 0) break;  /* error or disconnect */
}
```

#### Option 2: Drain-based (for integration with other event loops)

```c
int fd = masque_bind_fd(b);
while (running) {
    poll(&(struct pollfd){fd, POLLIN, 0}, 1, 100);
    masque_bind_drain(b);  /* process all pending events */
}
```

#### Option 3: Manual fd (for epoll/kqueue)

```c
int fd = masque_bind_fd(b);
/* Add fd to your epoll/kqueue set */
/* When fd becomes readable, call: */
masque_bind_drain(b);
```

### Shutdown

```c
/* Send shutdown request to masqued (for testing) */
masque_bind_send_shutdown(b);

/* Disconnect (sends QUIT to masqued) */
masque_bind_disconnect(b);
```

### Capture

```c
typedef void (*masque_capture_fn)(masque_bind_t *b, uint16_t surface_id,
                                  const uint8_t *png, uint32_t png_len, void *ud);

int masque_bind_capture_surface(masque_bind_t *b, uint16_t surface_id);
```

Request a PNG image of a rendered surface. The callback fires once
with the image data, or `png_len = 0` if the facade does not support
capture or the request failed.

```c
static void on_capture(masque_bind_t *b, uint16_t surface_id,
                       const uint8_t *png, uint32_t png_len, void *ud) {
    if (png_len == 0) return;
    FILE *f = fopen("screenshot.png", "wb");
    fwrite(png, 1, png_len, f);
    fclose(f);
}

masque_bind_on_capture(b, on_capture, NULL);
masque_bind_capture_surface(b, surface_id);
```

See `capture.md` for wire protocol details.

## Error Handling

All functions return 0 on success, negative error code on failure:

| Error | Meaning |
|-------|---------|
| `MASQUE_BIND_ERR_CONN` | Connection failed |
| `MASQUE_BIND_ERR_SEND` | Send failed |
| `MASQUE_BIND_ERR_RECV` | Receive failed (disconnect) |
| `MASQUE_BIND_ERR_PROTO` | Protocol error |
| `MASQUE_BIND_ERR_NOMEM` | Out of memory |

```c
const char *err = masque_bind_error_string(rc);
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
#include "bind.h"
#include <stdio.h>
#include <unistd.h>

void on_signal(masque_bind_t *b, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    printf("Signal: %s\n", name);
    if (strcmp(name, "quit") == 0)
        masque_bind_send_shutdown(b);
}

int main(void) {
    masque_bind_t *b = masque_bind_connect("unix:///home/user/.masque/sock/broker.sock");
    if (!b) return 1;

    masque_bind_on_signal(b, "quit", on_signal, NULL);

    masque_bind_hello(b, "my-app", 0);
    masque_bind_register(b, "main.masque", "rapture");

    while (1) {
        int rc = masque_bind_poll(b, 100);
        if (rc < 0) break;
    }

    masque_bind_disconnect(b);
    return 0;
}
```

## Thread Safety

`libmasque-bind` is **not** thread-safe. Use from a single thread only. For multi-threaded apps, use a mutex around the `masque_bind_t` handle, or use separate handles per thread.

## Building

```bash
cd masque/src/bind
make
cp libmasque-bind.so ~/.masque/lib/
```

Links against: `libipc.a` (com/), NNG (`libnng`).
