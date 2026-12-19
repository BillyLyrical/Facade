# Bindings System Serendipities

> Extracted from `src/bind/bind.h` and `src/face/face.h`

Two libraries. Same wire protocol. Different interfaces.

```
libfacade-bind.so  — app-facing (connect, register, send_var, send_signal, poll)
libfacade-face.so  — face-facing (connect, hello, on_widget, on_prop, on_var, on_signal, poll)
```

Both compile with `-fvisibility=hidden`. Public functions use `FACADE_API`.
Both link against `libipc.a` (NNG). Both carry the same wire protocol over
the same IPC layer. The libraries are different views of the same system.

## The API surface is small

~70 public functions in bind.h, ~60 in face.h. Flat C functions —
no object hierarchies, no framework classes, no inheritance. That's
the entire API surface.

```
bind: connect, disconnect, fd, hello, register, quit, reload,
      close_surface, reopen_surface, set_surface, surface_count/at,
      on_signal, on_var, on_var_all, on_face_crashed, on_disconnected,
      on_ack, on_state, on_surface_closed, on_surface_ready, on_capture,
      capture_surface,
      send_signal_to, send_var_to, send_signal_*, send_var_*,
      crossapp_connect, crossapp_var_get/set, crossapp_signal, on_crossapp,
      declare_exposed, declare_accepted, query_targets,
      cmd_* (admin commands), send_shutdown,
      poll, drain, error_string

face: connect, disconnect, fd, hello, ready, close,
      set_capabilities, set_style_dialects,
      on_widget, on_prop, on_bind, on_done, on_var, on_signal, on_config,
      on_close, on_prompt_reopen, on_hide, on_close_ack, on_capture,
      send_var, send_signal, send_var_*, send_signal_*,
      accept_app, app_fd, poll, drain,
      binding_count, binding_at, binding_*,
      error_string
```

No complex object hierarchies. No framework classes. No inheritance.
Just functions that take a handle and return results.

This means:
- **Easy to learn** — read one header file, know the entire API
- **Easy to implement** — no complex abstractions to maintain
- **Easy to bind** — FFI from any language is straightforward
- **Easy to debug** — every function does one thing

## Callbacks drive the model

The libraries are callback-driven. Register callbacks, then poll.

```c
// App
facade_bind_on_signal(b, "click", on_click, NULL);
facade_bind_on_var(b, "count", on_count, NULL);
while (facade_bind_poll(b, 100) >= 0) {}

// Face
facade_face_on_widget(f, on_widget, NULL);
facade_face_on_prop(f, on_prop, NULL);
facade_face_on_done(f, on_done, NULL);
facade_face_on_var(f, on_var, NULL);
while (facade_face_poll(f, 100) >= 0) {}
```

No threads. No blocking. No async/await. Single-threaded event loop
with callbacks. The app registers what it cares about, the library
delivers events.

This means:
- **No threading complexity** — single thread, no locks needed (for simple cases)
- **Deterministic execution** — events processed in order
- **Easy to test** — mock the callbacks, check the results
- **Easy to integrate** — poll() returns, app does its thing, poll() again

## The handle is opaque

`facade_bind_t` and `facade_face_conn_t` are opaque structs. The app
never sees the internals. Just pass the handle to every function.

```c
facade_bind_t *b = facade_bind_connect(uri);
facade_bind_hello(b, "myapp", 0);
facade_bind_register(b, "main");
// ... use b everywhere ...
facade_bind_disconnect(b);
```

No public fields. No struct layout to worry about. No ABI stability
concerns for internal changes. The handle is a pointer to opaque data.

This means:
- **ABI stability** — internal changes don't break compiled apps
- **Encapsulation** — app can't corrupt internal state
- **Simplicity** — one type, one handle, one lifetime

## FACADE_API is the visibility contract

```c
#define FACADE_API __attribute__((visibility("default")))
```

With `-fvisibility=hidden`, all symbols are hidden by default.
`FACADE_API` exports the public ones. Remove it from a function
and the linker strips it — apps get "undefined symbol" at runtime.

This means:
- **Clean ABI** — only public functions are exported
- **No symbol pollution** — internal functions don't leak
- **Enforced contract** — the header IS the API, nothing more
- **Safe to refactor** — rename internals without breaking apps

## Typed wrappers are convenience, not protocol

```c
facade_bind_send_var_int_to(b, surface_id, "count", 42);
```

The typed wrappers (`send_var_string_to`, `send_var_int_to`, `send_var_float_to`,
`send_var_bool_to`) set the type tag and marshal the value. No special
protocol handling. No different message types. Just convenience.

This means:
- **Type safety at the API level** — compiler catches type mismatches
- **No protocol overhead** — same wire format for all types
- **Easy to add new types** — add a wrapper, same underlying send
- **Easy to extend** — app can use the generic send for custom types

## The var cache is transparent

The bind library caches every `send_var()` call. The app doesn't know.
On OK_SURFACE reconnect, the library replays the cache. The app doesn't know.

```c
facade_bind_send_var_int_to(b, surface_id, "count", 42);  // cached internally
facade_bind_send_var_string_to(b, surface_id, "name", "Alice");  // cached internally
// ... face crash, OK_SURFACE(new_uri, FACE_RESTARTED) ...
// library replays both vars to new face automatically
```

The app just sends vars. The library handles caching, replay, and
recovery. No explicit "save state" or "restore state" API.

This means:
- **Zero app code for crash recovery** — it just works
- **Zero app code for device migration** — it just works
- **Zero app code for hot reload** — it just works
- **State is always current** — cache updated on every send

## Signals and vars are independent channels

Signals flow face → app. Vars flow app → face. Different message
types. Different callbacks. Different directions.

```c
// App receives signals
facade_bind_on_signal(b, "click", on_click, NULL);

// App sends vars
facade_bind_send_var_int_to(b, surface_id, "count", 42);

// Face receives vars
facade_face_on_var(f, on_var, NULL);

// Face sends signals
facade_face_send_signal_string(f, sid, "clicked", "ok");
```

No bidirectional messages. No request/response. No correlation IDs.
Signals and vars are independent streams. The app connects them
in its logic.

This means:
- **Simple mental model** — signals are events, vars are state
- **No coupling** — signal handler doesn't know about var updates
- **Testable** — send signal, check var, no UI needed
- **Replaceable** — swap face, same signals, same vars

## Both libraries share the IPC layer

`libfacade-bind` and `libfacade-face` both link against `libipc.a`.
Same NNG pair sockets. Same wire protocol. Same message framing.
Same event model.

The only difference is the API:
- Bind: connect to facaded, register, send vars/signals to face
- Face: connect to facaded, receive tree, send vars/signals to app

The IPC layer doesn't know which library is using it. It just carries
bytes.

This means:
- **One set of bugs** — fix IPC once, both libraries benefit
- **One set of transports** — UDS, QUIC, SSH work for both
- **One set of tests** — test IPC independently of bind/face
- **Consistent behavior** — same timing, same reliability, same error handling

## The fd is the integration point

Both libraries expose a file descriptor:

```c
int fd = facade_bind_fd(b);
int fd = facade_face_fd(f);
```

The fd is pollable. The app/face integrates it into any event loop:
poll(), epoll, libuv, GLib, Qt, anything.

```c
struct pollfd pfd = { .fd = facade_bind_fd(b), .events = POLLIN };
poll(&pfd, 1, timeout_ms);
if (pfd.revents & POLLIN)
    facade_bind_drain(b);
```

This means:
- **No event loop lock-in** — works with any event loop
- **No threading requirement** — single-threaded apps work fine
- **Composable** — multiple fds in one poll() call
- **Low overhead** — kernel does the waiting, not a busy loop

## The libraries are pure C

No C++. No dependencies beyond NNG (and libc). No exceptions. No
templates. No RAII. No STL. Just C structs and functions.

This means:
- **Portable** — any platform with a C compiler works
- **FFI-friendly** — Python ctypes, Go cffi, Rust FFI, all trivial
- **Stable ABI** — C ABI doesn't change between compiler versions
- **No runtime dependencies** — no libstdc++, no exceptions runtime
- **Predictable** — no hidden allocations, no exceptions, no destructors

## Admin commands are just functions

The admin API (`cmd_add_blueprint`, `cmd_remove_face`, etc.) is
a set of functions in the same library. No separate admin protocol.
No separate admin connection. Same socket, same wire protocol.

```c
facade_bind_cmd_add_blueprint(b, "myapp", "main", "/path/to/main.face");
facade_bind_cmd_switch_face(b, "veneer");
```

Admin commands go through the same BIND connection as app commands.
The broker checks the `is_admin` flag. If admin, process the command.
If not, reject.

This means:
- **No separate admin infrastructure** — same library, same connection
- **Groucho is just an app** — connects as admin, sends commands
- **Easy to script** — write a C program that sends admin commands
- **Easy to extend** — add new CMD_* functions, same pattern

## The face library does the heavy lifting

The face library handles:
- Wire protocol parsing (binary tree → callbacks)
- Surface lifecycle (connect, hello, ready, close)
- Binding introspection (which vars bind to which widgets)
- Stylesheet parsing (facade-kv format)
- Event loop (poll + drain)

The face implements:
- on_widget → create native widget
- on_prop → apply property
- on_done → finalize
- on_var → update widget
- on_signal → forward event
- on_config → apply stylesheet

The library does the plumbing. The face does the rendering. This
separation means:
- **Faces are simple** — implement callbacks, build widgets
- **Protocol changes don't break faces** — the library adapts
- **New faces are fast** — the hard part is native widget mapping, not IPC

## Binding introspection is built in

The face library exposes the binding table after tree delivery:

```c
uint32_t count = face_binding_count(f, sid);
for (uint32_t i = 0; i < count; i++) {
    face_binding_t *b = face_binding_at(f, sid, i);
    const char *var = face_binding_var_name(b);
    uint32_t node = face_binding_node_id(b);
}
```

The face can inspect which vars bind to which widgets. This enables:
- **Var → widget lookup** — when a var arrives, find the widget
- **Default values** — check `face_binding_has_default()` before rendering
- **Debug overlays** — show binding info on widgets

The library parses the tree and extracts bindings. The face uses
them. No manual mapping needed.

## Error codes are negative integers

```c
#define FACADE_BIND_ERR_CONN      -1
#define FACADE_BIND_ERR_SEND      -2
#define FACADE_BIND_ERR_RECV      -3
#define FACADE_BIND_ERR_PROTO     -4
#define FACADE_BIND_ERR_NOMEM     -5
#define FACADE_BIND_ERR_REENTRANT -6   /* poll/drain re-entered from a callback */
```

Positive return values are success (or count). Negative values are
errors. No errno dependency. No exception mechanism. No error strings
in the return value.

```c
int rc = facade_bind_send_var_int_to(b, surface_id, "count", 42);
if (rc < 0)
    fprintf(stderr, "error: %s\n", facade_bind_error_string(rc));
```

This means:
- **No errno races** — error is in the return value
- **No exceptions** — C-compatible, no unwinding
- **No error string allocation** — static strings, no malloc
- **Checkable** — `rc < 0` is the universal error check

## The bindings are the contract

Everything above the bindings (app logic, face rendering) is
user code. Everything below (IPC, transport, wire protocol) is
infrastructure.

The bindings are the single point of agreement. Apps use bind.h.
Faces use face.h. That's the contract.

If a function is in the header, it's available. If it's not, it
doesn't exist. No hidden functions, no undocumented behavior, no
implementation-specific details. The header is the truth.
