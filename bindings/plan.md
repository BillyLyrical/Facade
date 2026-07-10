# Bindings — How to Build

Language bindings wrap `libmasque-bind.so` for use from any language.
The bind library handles all IPC with masqued and facades.

## Architecture

```
Logic (your app) → libmasque-bind.so → masqued BIND socket
                                            ↓
                                      masqued spawns facade
                                            ↓
                                      OK_SURFACE (face_uri)
                                            ↓
Logic ← libmasque-bind.so → facade listen_uri (direct)
```

After handoff, `libmasque-bind.so` connects directly to the facade's listener.
All signal/var traffic goes through this direct connection, NOT through masqued.

## Key Rules

1. **`ipc_client_connect()` expects bare paths**, not `unix://` URIs. The bind library strips `unix://` before connecting.

2. **`msg_begin()` puts surface_id in the 3-byte header**, not the payload. Consumers parsing payload must NOT re-read surface_id.

3. **dispatch_signal/dispatch_var compute val_len from remaining payload.** Wire format is `[name_len:2][name][type:1][value...]`. NO val_len field between type and value.

4. **NULL val in callbacks means no value.** Bindings should handle this gracefully (e.g. push undef, nil, None).

## Files

| File | Purpose |
|------|---------|
| `masque/src/bind/bind.h` | Public API: connect, hello, register, send, recv, poll, drain |
| `masque/src/bind/bind.c` | Core: protocol, auto-connect to face, dispatch |
| `masque/src/bind/bind_internal.h` | Struct internals |

## Bind API (bind.h)

```c
/* Connection */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);

/* Session setup */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text,
                          const char *facade_pref);

/* Callbacks */
typedef void (*masque_signal_fn)(masque_bind_t *b, const char *name,
                                 uint8_t type, const void *val,
                                 uint16_t val_len, void *ud);
typedef void (*masque_var_fn)(masque_bind_t *b, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);

int masque_bind_on_signal(masque_bind_t *b, const char *name,
                           masque_signal_fn fn, void *ud);
int masque_bind_on_var(masque_bind_t *b, const char *name,
                        masque_var_fn fn, void *ud);

/* Send to face (direct, after handoff) */
int masque_bind_send_signal(masque_bind_t *b, const char *name,
                             uint8_t type, const void *val);
int masque_bind_send_var(masque_bind_t *b, const char *name,
                          uint8_t type, const void *val);

/* Typed convenience wrappers */
int masque_bind_send_signal_string(masque_bind_t *b, const char *name, const char *val);
int masque_bind_send_var_string(masque_bind_t *b, const char *name, const char *val);

/* Event loop */
int masque_bind_fd(const masque_bind_t *b);
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
int masque_bind_drain(masque_bind_t *b);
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
2. Link against `libmasque-bind.so` (in `~/.masque/lib/`)
3. Wrap the C API from `bind.h`
4. Implement callbacks as function pointers or closures
5. Implement event loop integration (poll/drain pattern)
6. Handle NULL values gracefully in trampolines

### Callback Trampoline Pattern

Most FFI systems need a trampoline to bridge C callbacks to the target language:

```c
// Example: generic trampoline for any language
void signal_trampoline(masque_bind_t *b, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
    // ud = language-specific context (function pointer, closure, etc.)
    // Convert val based on type tag
    // Call into target language
}
```

### Event Loop Integration

Two approaches:

1. **Poll/drain pattern** (simple): Call `masque_bind_poll()` and `masque_bind_drain()` in a loop
2. **fd-based** (toolkit integration): Use `masque_bind_fd()` with your toolkit's event loop (epoll, select, etc.)

## Existing Bindings

None currently. See `bindings/plan.md` for how to create one.
