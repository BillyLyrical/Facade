# Facade Python Binding

CPython extension `_facade_bind` exposing class `Bind` (package `facade`).
Write Facade **apps** in Python: connect to facaded, register a blueprint,
receive signals/vars, push vars and signals.

> **Apps only.** Faces use the C `libfacade-face` API (`../c/README.md`).
> There is no Python face wrapper.

## Quick Start

```sh
# Build (needs facade/lib + SDK headers)
make -C bindings/python

# Run a script against a live facaded
export PYTHONPATH=bindings/python
export LD_LIBRARY_PATH=$HOME/.facade/lib:facade/lib
python3 myapp.py
```

```python
from facade import Bind

b = Bind("unix:///home/you/.facade/sock/facaded.sock")
b.hello("myapp", is_admin=False)
b.register(blueprint_text)
```

Real app: [`apps/demonstrator/demonstrator.py`](../../apps/demonstrator/demonstrator.py)

## Requirements

- Python 3 (built against 3.13 in-tree)
- C99 compiler
- `libfacade-bind.so` (`facade/lib`)
- libnng
- facaded running (`$HOME/.facade/sock/facaded.sock`)

## Install / Build

```sh
# In-place (what the Makefile does)
make -C bindings/python
# equivalent: python3 setup.py build_ext --inplace

# Install into the active site-packages
make -C bindings/python install
# copies _facade_bind*.so + the facade/ package
```

If you do not install, put the package on `PYTHONPATH` and the shared lib
on `LD_LIBRARY_PATH`:

```sh
export PYTHONPATH=/path/to/Facade/bindings/python
export LD_LIBRARY_PATH=$HOME/.facade/lib:/path/to/Facade/facade/lib
python3 -c "from facade import Bind; print(Bind)"
```

## API Overview

```python
from facade import Bind

# Connect
b = Bind("unix:///home/you/.facade/sock/facaded.sock")

# Handshake
b.hello("myapp", is_admin=False)
b.register(blueprint_text)

# Callbacks
def on_ready(surface_id, reason):
    # re-push authoritative UI state — see below
    b.send_var_string("title", cur_title)

def on_signal(surface_id, name, val):
    print(f"signal s{surface_id}: {name}={val!r}")

b.on_surface_ready(on_ready)
b.on_signal("click", on_signal)
b.on_var_all(lambda sid, name, val: print(name, val))
b.on_face_crashed(lambda: print("face crashed"))

# Event loop
while True:
    b.poll(100)   # blocks up to 100 ms, dispatches callbacks
    b.drain()     # process any remaining

# Send (targets b.surface_id)
b.send_var_string("title", "Hello")
b.send_var_int("count", 42)
b.send_var_float("ratio", 0.5)
b.send_var_bool("on", True)
b.send_signal_string("click", "pressed")

b.disconnect()
```

`send_*` helpers always target the connection’s current `surface_id`.
Failures raise `RuntimeError` (message from `facade_bind_error_string`).
`Bind(...)` raises `ConnectionError` if the socket is not reachable.

### Methods

| Method | Purpose |
|--------|---------|
| `Bind(uri)` | Connect to facaded bind socket |
| `hello(name, is_admin=False)` | HELLO handshake |
| `register(bp)` | Register blueprint text |
| `on_signal(name, cb)` | Per-name signal callback |
| `on_var(name, cb)` | Per-name var callback |
| `on_var_all(cb)` | Catch-all var callback |
| `on_surface_ready(cb)` | Surface live — **re-push snapshot** |
| `on_surface_closed(cb)` | Surface went away |
| `on_face_crashed(cb)` | Face process crashed |
| `on_disconnected(cb)` | Broker connection lost |
| `on_ack(cb)` | ACK / NACK |
| `on_state(cb)` | Raw STATE_* payload |
| `on_capture(cb)` | PNG capture result |
| `send_var_string/int/float/bool` | Push var to current surface |
| `send_signal_string/int/float/none` | Push signal to current surface |
| `send_shutdown()` | Ask facaded to shut down |
| `reopen_surface(id, text="")` | Countermand a close |
| `close_surface(id)` | Close a surface |
| `capture_surface(id)` | Request PNG capture |
| `reload(bp=None)` | Reload blueprint (admin) |
| `cmd_set_language(chain)` | Set user language pack chain (admin) |
| `cmd_import_i18n(identity)` | Import i18n catalog (admin) |
| `quit()` | Send QUIT |
| `poll(timeout_ms=16)` | Event loop step |
| `drain()` | Process all pending |
| `disconnect()` | Disconnect (also on GC) |

Properties: `b.fd` (socket fd), `b.surface_id` (current id — `0` until the
first `OK_SURFACE`).

### Admin extras

`hello(..., is_admin=True)` unlocks `reload`, `cmd_set_language`, and
`cmd_import_i18n`. Non-admin apps can ignore these. After `reload()`,
treat the seat as new: `on_surface_ready` fires and you must re-publish
(see below). There is a short no-surface gap where `send_var_*` raises.

## Re-publish on surface ready

Bind caches every `send_var` and replays the cache on `OK_SURFACE` reconnect
(`FACE_SWAP`, `HOT_RELOAD`, `FACE_RESTARTED`). That covers values the app
has already sent. A freshly attached face has no history — if a var was
never sent (or the cache missed), the face paints its `default`.

On every `on_surface_ready`, push a snapshot of authoritative UI state
(option lists, labels, current selection). Do not treat
“value unchanged ⇒ skip send” as safe across a seat change.

Pattern used by the demonstrator: keep a last-var map and repaint from it.

```python
self._last_vars = {}          # authoritative snapshot
self._pending_repaint = False

def safe_var(self, name, val):
    self._last_vars[name] = val
    if self.bind.surface_id:
        self.bind.send_var_string(name, val)
    else:
        self._var_queue.append((name, val))

def on_surface_ready(self, surface_id, reason):
    # Flag only — never poll() from a callback (ERR_REENTRANT).
    self._pending_repaint = True

def repaint(self):
    for name, val in self._last_vars.items():
        self.bind.send_var_string(name, val)
```

In the main loop, when `_pending_repaint` is set: call `repaint()` and
drain any queued vars.

`reason` is `REASON_NONE` (0) on first connect and
`REASON_FACE_SWAP` (6) / `REASON_HOT_RELOAD` (5) /
`REASON_FACE_RESTARTED` (7) after a cutover. Same snapshot contract in
all cases. Change-gating live updates is fine; skipping the ready-time
snapshot is not.

Full contract: [`facade/doc/writing_apps.md`](../../facade/doc/writing_apps.md)
→ *Re-publish on surface ready*.

## Callback Signatures

Topology A: every callback carries `surface_id` (which window).

```python
def on_var(surface_id: int, name: str, val: str | int | float | bool | None): ...
def on_signal(surface_id: int, name: str, val: str | int | float | bool | None): ...
def on_surface_ready(surface_id: int, reason: int): ...
def on_surface_closed(surface_id: int, reason: int, remaining: int, text: str): ...
def on_face_crashed(): ...
def on_disconnected(): ...
def on_ack(ok: bool, msg: str | None): ...
def on_state(msg_type: int, payload: bytes | None): ...
def on_capture(surface_id: int, png: bytes | None): ...
```

Values are already decoded (see table below). A NULL wire value becomes
`None`. Exceptions in a callback are printed and do not escape into the
poll loop; they do **not** stop the app.

## Value Types

| Tag | Constant | Python type |
|-----|----------|-------------|
| 1 | `TAG_STRING` | `str` |
| 2 | `TAG_INT` | `int` |
| 3 | `TAG_FLOAT` | `float` |
| 4 | `TAG_BOOL` | `bool` |

A missing/NULL value arrives as `None`. The package does not re-export the
tag constants; use the C names if you need them.

## Gotchas

- **Never call `poll()` or `drain()` from a callback.** The C bind layer is
  not re-entrant (`FACADE_BIND_ERR_REENTRANT`). Set a flag; drain in the
  main loop. The demonstrator’s `_pending_repaint` / `_var_queue` is the
  intended pattern.
- **Wait for a surface before the first push.** `surface_id` is 0 until
  `on_surface_ready`. Sending then raises `RuntimeError` / is useless.
- **`reload()` leaves a no-surface gap.** Queue vars; repaint on the next
  `on_surface_ready`.
- **GIL:** the extension releases the GIL around `poll`/`drain`, then
  re-acquires it to invoke your callback. Keep callbacks short.
- **Face-originated vars** (echo of face state) and app-set vars share the
  same `on_var` path. If you must re-push only app-owned values, tag them
  yourself (e.g. `from_app` flag) — the binding does not distinguish.

## Project Structure

```
bindings/python/
├── _facade_bind.c        # CPython extension
├── facade/
│   └── __init__.py       # from _facade_bind import Bind
├── setup.py              # setuptools build
├── Makefile              # build / install
├── plan.md               # design notes / wire rules
└── README.md             # This file
```

## See also

- Wire rules / trampolines: [`../plan.md`](../plan.md)
- C API (authoritative): [`../c/README.md`](../c/README.md)
- App authoring guide: [`facade/doc/writing_apps.md`](../../facade/doc/writing_apps.md)

## License

Facade Framework License
