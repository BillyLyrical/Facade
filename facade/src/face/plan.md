# libfacade-face.so — Face Library

## Overview

Face-facing shared library. All protocol complexity lives here —
3rd party face devs get a clean, callback-driven API.

## Design Principles

- **Complexity inside, simplicity outside.** Face devs never see raw messages.
- **Callback-driven.** on_widget, on_prop, on_done, on_close, on_close_ack, on_var, on_signal.
- **Non-blocking.** poll/drain drives the event loop.
- **Surface multiplexer.** One connection, N surfaces, O(1) routing by surface_id.
- **All callbacks receive surface_id** — identifies which surface the event is from.
- **Session-scoped var bindings.** One var name can bind many nodes (multi-window
  blueprints). VAR_SET / FACE_VAR fan out to every match in the session — never
  return after the first. Surface close drops only that surface's rows.

## Files

```
face/
├── face.h             # Public API (FACADE_API visibility)
├── face_internal.h    # Struct internals, surface hash, binding table
├── face.c             # Core: connect, poll, drain, surface mgmt, send,
│                      #   attach API (query / attach / release)
├── face_cmd.c         # FACADED channel: NEW_SURFACE, CLOSE, CLOSE_ACK, VAR_SET,
│                      #   attach replies 0x28–0x2A
├── face_data.c        # App channel: accept apps, dispatch signals/vars
├── face_tree.c        # Widget tree parser (bytecode → callbacks)
└── plan.md
```

## Wire Format

4-byte small header:
```
[cmd:u8][session:u16][surface:u8]
```

Flat command dispatch. Each command is one unique byte. No family+sub hierarchy.
Expanded 16-byte header stubbed for future (negative cmd byte).

## Public API

```c
/* Connection */
facade_face_conn_t *facade_face_connect(const char *facaded_uri, uint32_t session_id);
void                facade_face_disconnect(facade_face_conn_t *f);

/* Lifecycle */
int facade_face_listen_uri(char *buf, size_t cap, const char *stem, uint32_t session_id);
int facade_face_hello(facade_face_conn_t *f, const char *listen_uri_or_stem);
/* stem or NULL → unix://$FACADE_HOME/sock/<stem>-<sid>-<nonce>.sock (policy P1-P6).
 * Full URI ("unix://…", "peer://…") used as-is. Unlinked on disconnect. */
int facade_face_ready(facade_face_conn_t *f, uint16_t surface_id);
int facade_face_close(facade_face_conn_t *f, uint16_t surface_id);

/* Callbacks — ALL receive surface_id */
int facade_face_on_widget(facade_face_conn_t *f, face_widget_fn fn, void *ud);
int facade_face_on_prop(facade_face_conn_t *f, face_prop_fn fn, void *ud);
int facade_face_on_done(facade_face_conn_t *f, face_done_fn fn, void *ud);
int facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud);
int facade_face_on_close_ack(facade_face_conn_t *f, void (*fn)(uint16_t, void*), void *ud);
int facade_face_on_var(facade_face_conn_t *f, face_var_fn fn, void *ud);
int facade_face_on_signal(facade_face_conn_t *f, face_signal_fn fn, void *ud);
int facade_face_on_config(facade_face_conn_t *f, face_config_fn fn, void *ud);

/* Send to app */
int facade_face_send_signal(facade_face_conn_t *f, uint16_t surface_id, ...);
int facade_face_send_var(facade_face_conn_t *f, uint16_t surface_id, ...);

/* Attach API (option B) — before / without FACE_HELLO */
int facade_face_query_sessions(facade_face_conn_t *f, facade_face_sessions_t *out);
int facade_face_attach(facade_face_conn_t *f, uint8_t mode,
                       uint32_t session_id, uint8_t surface_id,
                       const char *face_type,
                       uint8_t *out_surface_id, uint32_t *out_session_id);
int facade_face_release(facade_face_conn_t *f,
                        uint32_t session_id, uint8_t surface_id,
                        uint8_t *out_surface_id, uint32_t *out_session_id);
/* Return: >=0 FACE_ATTACH_* status (0=ok); <0 FACADE_FACE_ERR_*.
 * TAKE then facade_face_hello(); RELEASE then disconnect.
 * OBSERVE: multi-viewer read-only — no hello/ready; wait_for_tree after
 * attach; facade_face_ready is a no-op while observing. Release = detach. */

/* Event loop */
int facade_face_poll(facade_face_conn_t *f, int timeout_ms);
int facade_face_drain(facade_face_conn_t *f);
```

## Window Close Protocol (Three-Body)

### Close lifecycle

```
FACE                          FACADED                        APP
  │                               │                              │
  │ user closes window            │                              │
  │ → on_window_destroy fires     │                              │
  │ → facade_face_close(sid)      │                              │
  │                               │                              │
   │ ← CMD_CLOSE ──────────────│                              │
   │                               │── LAST_SURFACE ────────────→│
  │                               │                              │ decides:
  │                               │                              │   QUIT or
  │                               │                              │   REGISTER
  │                               │←── QUIT or REGISTER ────────│
  │                               │                              │
   │ ← CMD_CLOSE_ACK ───────────│  (or NEW_SURFACE)            │
  │                               │                              │
  │ on_close_ack fires            │                              │
  │ → gtk_main_quit()            │                              │
  │   (or continue if multi)     │                              │
```

### Key rules for faces

1. **on_window_destroy** must NOT call exit/quit immediately.
   Send CLOSE, set a flag, wait for CLOSE_ACK.

2. **on_close** means facaded is destroying the surface tree
   (hot reload, admin command). Destroy widgets for that surface only.
   The face stays alive — new tree may follow.

3. **on_close_ack** means the close request is confirmed.
   Face can exit. This fires after facaded gets the app's decision.

4. **Timeout**: If app doesn't respond in 5s, facaded sends CLOSE_ACK
   anyway. Face should also have its own timeout fallback.

### close_ack callback

```c
void (*on_close_ack)(uint16_t surface_id, void *ud);
```

Fires when facaded confirms the close. Face should clean up windows
and exit (or continue for multi-surface).

### Typical face close flow (veneer)

```c
static int closing = 0;

static void on_window_destroy(GtkWidget *w, gpointer data) {
    VeneerSurface *surf = data;
    (void)w;
    if (!gtk_running || closing) return;

    if (surf->face && surf->id) {
        facade_face_close(surf->face, surf->id);
        closing = 1;  /* wait for CLOSE_ACK, not exit immediately */
    }
}

static void on_close_ack(uint16_t sid, void *ud) {
    (void)ud;
    /* Clean up windows for this surface */
    /* ... */
    closing = 0;
    gtk_main_quit();
}

static gboolean ipc_poll(gpointer data) {
    (void)data;
    if (closing) {
        /* ACK timeout fallback — exit after 2s even without ACK */
        static int wait_count = 0;
        if (++wait_count > 200) {
            log_warn("veneer: close ACK timeout, forcing exit");
            gtk_main_quit();
        }
    }
    facade_face_drain(face);
    return TRUE;
}
```

## Hot Reload

Hot reload replaces a surface's widget tree without restarting:

1. facaded sends CMD_CLOSE (0x31) → face destroys widgets
2. facaded sends CMD_INIT (0x36) → face receives session config
3. facaded sends CMD_NEW_SURFACE (0x30) → face builds new tree
4. face sends CMD_FACE_READY (0x21) → done

The on_close callback fires in step 1. The face stays alive.
New tree arrives in step 3. No face restart needed.

For face-level hot reload (swap face type):
1. facaded spawns new face process
2. New face sends FACE_HELLO, receives INIT + NEW_SURFACE
3. Old face receives CLOSE_ACK, exits
4. App receives OK_SURFACE with new face URI, reconnects

## Message Handling

### From facaded (face_cmd.c)

| CMD byte | Command | Action |
|----------|---------|--------|
| 0x30 | NEW_SURFACE | Create surface, parse tree, call on_widget/on_prop/on_done |
| 0x31 | CLOSE | Call on_close, mark surface inactive (hot reload) |
| 0x32 | CLOSE_ACK | Call on_close_ack, face can exit |
| 0x40 | VAR_SET | Session lookup, fan out on_var to every matching binding |
| 0x59 | SIGNAL_SEND | Fire on_signal |
| 0x60 | CONFIG | Fire on_config (stylesheet) |
| 0x28 | FACE_SESSIONS | Stage sessions list for query wait helper (per-surface: face_type, sm_state, active, declared title, bp_name) |
| 0x29 | FACE_ATTACH | Stage status/surface/session for attach wait |
| 0x2A | FACE_RELEASE | Stage status/surface/session for release wait |

### From apps (face_data.c)

| CMD byte | Command | Action |
|----------|---------|--------|
| 0x22 | FACE_SIGNAL | Fire on_signal callback |
| 0x23 | FACE_VAR | Session lookup, fan out on_var to every matching binding |

## Thread Safety

Normative: [`../../doc/concurrency.md`](../../doc/concurrency.md) (C1–C3).

Uses two mutexes:
- `send_lock` — protects all IPC send operations
- `recv_lock` — protects poll/drain/callback registration

Send APIs: any thread. Poll/drain: owner thread only. Callbacks fire under
`recv_lock` and may send; nested drain → `FACADE_FACE_ERR_REENTRANT`.
Concrete faces stay single-threaded on the toolkit thread.

## Gotchas

- Surface IDs are uint8_t on wire (uint32_t internally in face lib).
- CMD_CLOSE is bidirectional — face sends request, facaded ACKs.
- on_close = tree being replaced (hot reload). on_close_ack = exit confirmed.
- Multiple rapid CMD_NEW_SURFACE → use idle callback to avoid re-entrancy.
- Don't exit in on_window_destroy — send CLOSE, wait for ACK.
