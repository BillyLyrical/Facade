# libmasque-face.so — Facade Library

## Overview

Facade-facing shared library. All protocol complexity lives here —
3rd party facade devs get a clean, callback-driven API.

## Design Principles

- **Complexity inside, simplicity outside.** Facade devs never see raw messages.
- **Callback-driven.** on_widget, on_prop, on_done, on_close, on_var, on_signal.
- **Non-blocking.** poll/drain drives the event loop.
- **Surface multiplexer.** One connection, N surfaces, O(1) routing by surface_id.
- **All callbacks receive surface_id** — identifies which surface the event is from.

## Files

```
face/
├── face.h             # Public API (MASQUE_API visibility)
├── face_internal.h    # Struct internals, surface hash, binding table
├── face.c             # Core: connect, poll, drain, surface mgmt, send
├── face_cmd.c         # MASQUED channel: NEW_SURFACE, CLOSE_SURFACE, VAR_SET
├── face_data.c        # App channel: accept apps, dispatch signals/vars
├── face_tree.c        # Widget tree parser (bytecode → callbacks)
└── plan.md
```

## Public API

```c
/* Connection */
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void                masque_face_disconnect(masque_face_conn_t *f);

/* Lifecycle */
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_close(masque_face_conn_t *f, uint16_t surface_id);

/* Callbacks — ALL receive surface_id */
int masque_face_on_widget(masque_face_conn_t *f, face_widget_fn fn, void *ud);
int masque_face_on_prop(masque_face_conn_t *f, face_prop_fn fn, void *ud);
int masque_face_on_done(masque_face_conn_t *f, face_done_fn fn, void *ud);
int masque_face_on_close(masque_face_conn_t *f, face_close_fn fn, void *ud);
int masque_face_on_var(masque_face_conn_t *f, face_var_fn fn, void *ud);
int masque_face_on_signal(masque_face_conn_t *f, face_signal_fn fn, void *ud);
int masque_face_on_config(masque_face_conn_t *f, face_config_fn fn, void *ud);

/* Send to app */
int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id, ...);
int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id, ...);

/* Event loop */
int masque_face_poll(masque_face_conn_t *f, int timeout_ms);
int masque_face_drain(masque_face_conn_t *f);
```

## Close Callback (Hot Reload)

When masqued sends MSG_CLOSE_SURFACE, the face library calls
`on_close(surface_id)` before marking the surface inactive.

**Facade must only destroy widgets for that surface.**

```c
void on_close(uint16_t surface_id, void *ud) {
    /* Destroy windows for this surface_id only */
    /* Do NOT destroy other surfaces' windows */
}
```

## Message Handling

### From masqued (face_cmd.c)

| Message | Action |
|---------|--------|
| MSG_NEW_SURFACE | Create surface, parse tree, call on_widget/on_prop/on_done |
| MSG_CLOSE_SURFACE | Call on_close, mark surface inactive |
| MSG_FACE_VAR_SET | Lookup binding, fire on_var |
| MSG_FACE_SIGNAL | Fire on_signal |
| MSG_CONFIG | Fire on_config (stylesheet) |

### From apps (face_data.c)

| Message | Action |
|---------|--------|
| MSG_FACE_SIGNAL | Fire on_signal callback |
| MSG_FACE_VAR | Fire on_var callback |

## Thread Safety

Thread-safe. Uses two mutexes:
- `send_lock` — protects all IPC send operations
- `recv_lock` — protects poll/drain/callback registration

Callbacks fire under `recv_lock`. Safe to call send from callbacks.
Facades are currently single-threaded — no changes needed.

## Gotchas

- `msg_begin()` puts surface_id in the 3-byte header, not the payload.
- After handoff, app uses opcodes 22/23, NOT 33/34.
- MSG_RECONNECT is intercepted by the bind library — facade never sees it.
- Multiple rapid MSG_NEW_SURFACE → use idle callback to avoid re-entrancy.
