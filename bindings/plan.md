# Bindings — How to Build

Language bindings wrap `libfacade-bind.so` for use from any language.
The bind library handles all IPC with facaded and faces.

## Architecture

```
Logic (your app) → libfacade-bind.so → facaded BIND socket
                                            ↓
                                      facaded spawns face
                                            ↓
                                      OK_SURFACE (face_uri)
                                            ↓
Logic ← libfacade-bind.so → face listen_uri (direct)
```

After handoff, `libfacade-bind.so` connects directly to the face's listener.
All signal/var traffic goes through this direct connection, NOT through facaded.

## Key Rules

1. **`ipc_client_connect()` expects bare paths**, not `unix://` URIs. The bind library strips `unix://` before connecting.

2. **`msg_begin()` puts surface_id in the 3-byte header**, not the payload. Consumers parsing payload must NOT re-read surface_id.

3. **dispatch_signal/dispatch_var compute val_len from remaining payload.** Wire format is `[name_len:2][name][type:1][value...]`. NO val_len field between type and value.

4. **NULL val in callbacks means no value.** Bindings should handle this gracefully (e.g. push undef, nil, None).

## Files

| File | Purpose |
|------|---------|
| `facade/src/bind/bind.h` | Public API: connect, hello, register, send, recv, poll, drain |
| `facade/src/bind/bind.c` | Core: protocol, auto-connect to face, dispatch |
| `facade/src/bind/bind_internal.h` | Struct internals |

## Bind API (bind.h)

```c
/* Connection */
facade_bind_t *facade_bind_connect(const char *facaded_uri);
void           facade_bind_disconnect(facade_bind_t *b);

/* Session setup */
int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp_or_text);

/* Callbacks — Topology A: surface_id identifies the window */
typedef void (*facade_signal_fn)(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, uint8_t type,
                                 const void *val, uint16_t val_len, void *ud);
typedef void (*facade_var_fn)(facade_bind_t *b, uint16_t surface_id,
                              const char *name, uint8_t type,
                              const void *val, uint16_t val_len, void *ud);

int facade_bind_on_signal(facade_bind_t *b, const char *name,
                          facade_signal_fn fn, void *ud);
int facade_bind_on_var(facade_bind_t *b, const char *name,
                       facade_var_fn fn, void *ud);

/* Send to face (direct, after handoff) — *_to takes surface_id */
int facade_bind_send_signal_string_to(facade_bind_t *b, uint16_t surface_id,
                                      const char *name, const char *val);
int facade_bind_send_var_string_to(facade_bind_t *b, uint16_t surface_id,
                                   const char *name, const char *val);

/* Event loop */
int facade_bind_fd(const facade_bind_t *b);
int facade_bind_poll(facade_bind_t *b, int timeout_ms);
int facade_bind_drain(facade_bind_t *b);
```

## Value Type Tags

| Tag | Name | Wire format |
|-----|------|-------------|
| 1 | TAG_STRING | null-terminated bytes |
| 2 | TAG_INT | int64 LE (8 bytes) |
| 3 | TAG_FLOAT | double LE (8 bytes) |
| 4 | TAG_BOOL | single byte (0 or 1) |

## Adding a New Language Binding

1. Create `bindings/<lang>/` directory
2. Link against `libfacade-bind.so` (in `~/.facade/lib/`)
3. Wrap the C API from `bind.h`
4. Implement callbacks as function pointers or closures
5. Implement event loop integration (poll/drain pattern)
6. Handle NULL values gracefully in trampolines

### Callback Trampoline Pattern

Most FFI systems need a trampoline to bridge C callbacks to the target language:

```c
// Example: generic trampoline for any language (Topology A)
void signal_trampoline(facade_bind_t *b, uint16_t surface_id,
                       const char *name, uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
    // ud = language-specific context (function pointer, closure, etc.)
    // Convert val based on type tag
    // Call into target language with surface_id
}
```

### Event Loop Integration

Two approaches:

1. **Poll/drain pattern** (simple): Call `facade_bind_poll()` and `facade_bind_drain()` in a loop
2. **fd-based** (toolkit integration): Use `facade_bind_fd()` with your toolkit's event loop (epoll, select, etc.)

## Existing Bindings

| Lang | Dir | Entry |
|------|-----|-------|
| C | `bindings/c/` | pkg-config `facade-bind` / `facade-face` |
| Go | `bindings/go/` | `github.com/facade/bindings/go` |
| Python | `bindings/python/` | `from facade import Bind` |
| Perl | `bindings/perl/` | `use Facade::Bind` |
