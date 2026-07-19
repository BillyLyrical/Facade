# State Machine Plan

Formal state transitions for face, bind, and facaded. Makes it easy for
3rd party devs to "do it right" without understanding state machines.

---

## Design

One generic SM module in `facade/src/com/sm.h`. Used internally by all three
components. 3rd party devs never see it — they just register callbacks.

```c
/* sm.h — generic state machine */
typedef int (*sm_handler_t)(void *ctx, uint8_t event);

typedef struct sm_transition {
    sm_handler_t handler;   /* NULL = invalid transition */
    uint8_t      next;
} sm_transition_t;

typedef struct sm {
    uint8_t                current;
    uint8_t                state_count;
    uint8_t                event_count;
    const sm_transition_t *table;   /* [state][event] */
    void                  *ctx;
} sm_t;

int     sm_run(sm_t *sm, uint8_t event);
uint8_t sm_state(const sm_t *sm);
```

`sm_run` logs every transition. NULL handler = rejected (logged as warning).
The table is `static const` — compiler catches uninitialized fields.

---

## Component: face library

### States (face_internal.h)

```c
enum {
    FACE_DEAD,          /* not connected or exited */
    FACE_WAITING,       /* FACE_HELLO sent, waiting for INIT */
    FACE_READY,         /* INIT received, sent FACE_READY */
    FACE_RENDERING,     /* NEW_SURFACE received, tree built, normal operation */
    FACE_CLOSING,       /* received CMD_CLOSE, waiting for CLOSE_ACK */
    FACE_STATE_COUNT
};
```

### Events

```c
enum {
    FACE_EV_INIT,           /* CMD_INIT from facaded */
    FACE_EV_NEW_SURFACE,    /* CMD_NEW_SURFACE from facaded */
    FACE_EV_READY,          /* sent FACE_READY (internal) */
    FACE_EV_CLOSE,          /* CMD_CLOSE from facaded */
    FACE_EV_CLOSE_ACK,      /* CMD_CLOSE_ACK from facaded */
    FACE_EV_CONFIG,         /* CMD_CONFIG from facaded (stylesheet hot-reload) */
    FACE_EV_DISCONNECT,     /* facaded disconnected */
    FACE_EV_COUNT
};
```

### Transition table

```c
static const sm_transition_t face_table[FACE_STATE_COUNT][FACE_EV_COUNT] = {
    [FACE_DEAD] = {
        [FACE_EV_INIT]     = { face_on_init,     FACE_WAITING },
    },
    [FACE_WAITING] = {
        [FACE_EV_READY]    = { face_on_ready,    FACE_READY },
    },
    [FACE_READY] = {
        [FACE_EV_NEW_SURFACE] = { face_on_new_surface, FACE_RENDERING },
    },
    [FACE_RENDERING] = {
        [FACE_EV_CLOSE]    = { face_on_close,    FACE_CLOSING },
        [FACE_EV_CONFIG]   = { face_on_config,   FACE_RENDERING },  /* no state change */
        [FACE_EV_DISCONNECT] = { face_on_disconnect, FACE_DEAD },
    },
    [FACE_CLOSING] = {
        [FACE_EV_CLOSE_ACK] = { face_on_ack,     FACE_DEAD },
        [FACE_EV_DISCONNECT] = { face_on_disconnect, FACE_DEAD },
    },
};
```

### What handlers do

- `face_on_init`: store session_id, nothing else
- `face_on_ready`: set tree_received=1 (startup helper)
- `face_on_new_surface`: parse tree, fire on_widget/on_prop/on_bind/on_done
- `face_on_close`: fire on_close callback (face dev cleans up windows)
- `face_on_ack`: fire on_close_ack callback (face dev calls gtk_main_quit)
- `face_on_config`: fire on_config callback (face dev re-applies stylesheet)
- `face_on_disconnect`: fire on_close callback, mark dead

### Hot-reload flows

**Blueprint hot-reload** — full surface replacement:
```
facaded → CMD_CLOSE → face: RENDERING → CLOSING, fire on_close
facaded → CMD_CLOSE_ACK → face: CLOSING → DEAD, fire on_close_ack
facaded → CMD_NEW_SURFACE → face: DEAD → WAITING → RENDERING (new tree)
```

**Stylesheet hot-reload** — no state change:
```
facaded → CMD_CONFIG → face: stays RENDERING, fire on_config
Face dev re-applies stylesheet in the callback.
```

**Face type switch** — facaded handles this, not the face:
```
facaded → decrements old face ref_count
facaded → if ref_count == 0: sets kill_deadline = now + 20 (not immediate SIGTERM)
           Old face may still have other surfaces, or may be reused soon.
           20s grace period for resource efficiency.
facaded → spawns/connects new face → FACE_HELLO → INIT → NEW_SURFACE
Old face just gets disconnected when deadline expires.
```

### Face lifecycle: ref_count and kill_deadline

Faces are ref-counted. A face stays alive as long as any surface uses it.
When ref_count hits 0, the face gets a 20s grace period before SIGKILL.

```
face spawns → ref_count = 1
surface adds to face → ref_count++
surface removes from face → ref_count--
ref_count == 0 → kill_deadline = now + 20
kill_deadline expires → SIGKILL + zero entry
ref_count > 0 before deadline → cancel kill (face reused)
```

This means:
- Switching face type: old face lingers 20s (may be reused if user switches back)
- App disconnect: face lingers 20s (may serve other surfaces)
- Face crash: no linger (immediate respawn)

### Public API (unchanged)

3rd party face devs just register callbacks. The SM runs internally:

```c
/* face.h — 3rd party devs see this */
facade_face_conn_t *facade_face_connect(const char *uri, uint32_t session_id);
void facade_face_on_widget(facade_face_conn_t *f, face_widget_fn fn, void *ud);
void facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud);
void facade_face_on_close_ack(facade_face_conn_t *f, void (*fn)(uint16_t, void*), void *ud);
```

Internally, `drain_cmd()` does `sm_run(&f->sm, FACE_EV_CLOSE)` when CMD_CLOSE
arrives. The handler fires the callback. No state management for the dev.

### Key property: CLOSING state is idempotent

If CMD_CLOSE arrives while already CLOSING, the table has no entry for
`[FACE_CLOSING][FACE_EV_CLOSE]` → NULL handler → rejected, logged, ignored.
No double-free, no double-callback.

---

## Component: bind library

### States (bind_internal.h)

```c
enum {
    BIND_DEAD,          /* not connected */
    BIND_WAITING_HELLO, /* connected, HELLO sent */
    BIND_WAITING_READY, /* OK_HELLO received */
    BIND_RUNNING,       /* OK_SURFACE received, connected to face */
    BIND_CRASHED,       /* FACE_CRASHED received */
    BIND_STATE_COUNT
};
```

### Events

```c
enum {
    BIND_EV_OK_HELLO,       /* CMD_OK_HELLO from facaded */
    BIND_EV_OK_SURFACE,     /* CMD_OK_SURFACE from facaded */
    BIND_EV_FACE_CRASHED,   /* CMD_FACE_CRASHED from facaded */
    BIND_EV_LAST_SURFACE,   /* CMD_LAST_SURFACE from facaded */
    BIND_EV_DISCONNECT,     /* facaded disconnected */
    BIND_EV_COUNT
};
```

### Transition table

```c
static const sm_transition_t bind_table[BIND_STATE_COUNT][BIND_EV_COUNT] = {
    [BIND_DEAD] = {
        [BIND_EV_OK_HELLO] = { bind_on_ok_hello, BIND_WAITING_READY },
    },
    [BIND_WAITING_READY] = {
        [BIND_EV_OK_SURFACE] = { bind_on_ok_surface, BIND_RUNNING },
    },
    [BIND_RUNNING] = {
        [BIND_EV_FACE_CRASHED] = { bind_on_crashed, BIND_CRASHED },
        [BIND_EV_LAST_SURFACE] = { bind_on_last_surface, BIND_RUNNING },
        [BIND_EV_OK_SURFACE]   = { bind_on_reconnect, BIND_RUNNING },
    },
};
```

### What handlers do

- `bind_on_ok_hello`: store session_id
- `bind_on_ok_surface`: connect to face URI, replay var_cache
- `bind_on_crashed`: fire on_face_crashed callback
- `bind_on_last_surface`: fire on_last_surface callback
- `bind_on_reconnect`: reconnect to new face URI, replay var_cache

### Public API (unchanged)

```c
/* bind.h — 3rd party app devs see this */
facade_bind_t *facade_bind_connect(const char *uri);
int facade_bind_hello(facade_bind_t *b, const char *name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp);
void facade_bind_on_last_surface(facade_bind_t *b, facade_last_surface_fn fn, void *ud);
void facade_bind_on_face_crashed(facade_bind_t *b, facade_face_crashed_fn fn, void *ud);
```

### Key property: reload guard is state-aware

`b->reloading` flag + state check. During reload, LAST_SURFACE and
FACE_CRASHED are suppressed. The SM makes this explicit — in RELOADING
state, those events map to NULL handlers (rejected).

---

## Component: facaded (broker)

### States (facaded.h — already exists)

```c
typedef enum {
    SURFACE_INIT,           /* allocated, no face assigned */
    SURFACE_WAITING_FACE,   /* spawning or waiting for face connect */
    SURFACE_WAITING_READY,  /* face connected, waiting for FACE_READY */
    SURFACE_RUNNING,        /* normal operation */
    SURFACE_CLOSING,        /* face sent CLOSE, waiting for app decision */
    SURFACE_DEAD            /* terminal, slot reusable */
} surface_state_t;
```

### Events

```c
enum {
    SURFACE_EV_REGISTER,        /* app sent REGISTER */
    SURFACE_EV_FACE_HELLO,      /* face connected */
    SURFACE_EV_FACE_READY,      /* face sent FACE_READY */
    SURFACE_EV_FACE_CLOSE,      /* face sent CMD_CLOSE */
    SURFACE_EV_APP_QUIT,        /* app sent QUIT or disconnected */
    SURFACE_EV_APP_REGISTER,    /* app sent new REGISTER (during CLOSING) */
    SURFACE_EV_TIMEOUT,         /* CLOSING timeout (5s) */
    SURFACE_EV_FACE_DISCONNECT, /* face process died */
    SURFACE_EV_COUNT
};
```

### Transition table

```c
static const sm_transition_t surface_table[SURFACE_STATE_COUNT][SURFACE_EV_COUNT] = {
    [SURFACE_INIT] = {
        [SURFACE_EV_REGISTER] = { surf_on_register, SURFACE_WAITING_FACE },
    },
    [SURFACE_WAITING_FACE] = {
        [SURFACE_EV_FACE_HELLO]    = { surf_on_face_hello, SURFACE_WAITING_READY },
        [SURFACE_EV_FACE_DISCONNECT] = { surf_on_face_disconnect, SURFACE_DEAD },
    },
    [SURFACE_WAITING_READY] = {
        [SURFACE_EV_FACE_READY] = { surf_on_face_ready, SURFACE_RUNNING },
        [SURFACE_EV_FACE_DISCONNECT] = { surf_on_face_disconnect, SURFACE_DEAD },
    },
    [SURFACE_RUNNING] = {
        [SURFACE_EV_FACE_CLOSE]     = { surf_on_face_close, SURFACE_CLOSING },
        [SURFACE_EV_APP_QUIT]       = { surf_on_app_quit, SURFACE_DEAD },
        [SURFACE_EV_FACE_DISCONNECT] = { surf_on_face_respawn, SURFACE_WAITING_FACE },
    },
    [SURFACE_CLOSING] = {
        [SURFACE_EV_APP_QUIT]       = { surf_on_app_quit_ack, SURFACE_DEAD },
        [SURFACE_EV_APP_REGISTER]   = { surf_on_new_blueprint, SURFACE_WAITING_READY },
        [SURFACE_EV_TIMEOUT]        = { surf_on_timeout, SURFACE_DEAD },
        [SURFACE_EV_FACE_DISCONNECT] = { surf_on_face_disconnect_closing, SURFACE_DEAD },
    },
};
```

### Key difference from current code

Current code has raw `surf->state = X` scattered across session.c,
face_handlers.c, and the poll loop. The SM centralizes all transitions
in one table. Each handler does the actual work (send messages, set
deadlines, allocate/free).

### Face kill policy

A face stays alive as long as it has surfaces (ref_count > 0).
When ref_count hits 0, start a 20s timer. If no new surface is assigned
within 20s, SIGTERM. If a new surface arrives before 20s, cancel the
timer (face reused — no kill/spawn cycle).

```
ref_count > 0    → face alive, no timer
ref_count == 0   → kill_deadline = now + 20
poll loop: if now >= kill_deadline → SIGKILL + zero entry
ref_count > 0    → cancel kill_deadline (face reused)
```

Exception: face crash (unexpected disconnect) → immediate respawn,
no grace period. The face is dead, not gracefully shutting down.

### Validation function

```c
/* Replace raw assignments */
static inline void surface_sm_run(facade_surface_t *surf, uint8_t event) {
    sm_run(&surf->sm, event);
}
```

Invalid transitions (NULL handler) are logged and ignored. No crash,
no state corruption.

---

## Implementation steps

### Step 1: sm.h/sm.c in com/

Create `facade/src/com/sm.h` and `facade/src/com/sm.c`:
- `sm_init(sm, table, state_count, event_count, ctx)`
- `sm_run(sm, event)` — lookup, validate, call handler, set next state, log
- `sm_state(sm)` — return current state

~50 lines. Add to com/Makefile.

### Step 2: face library

- Add `face_state_t` and `face_event_t` enums to `face_internal.h`
- Add `sm_t sm` field to `facade_face_client` struct
- Define `face_table[]` in `face_cmd.c`
- Replace `tree_received` flag with `sm_state(f->sm) == FACE_RENDERING`
- In `drain_cmd()`: route commands through `sm_run()` instead of switch
- `face_on_close` handler fires the user callback
- `face_on_ack` handler fires the user callback + marks dead

### Step 3: bind library

- Add `bind_state_t` and `bind_event_t` enums to `bind_internal.h`
- Add `sm_t sm` field to `facade_bind` struct
- Define `bind_table[]` in `bind_recv.c`
- In `bind_recv_one()`: route commands through `sm_run()` instead of switch
- Remove raw `b->state = X` assignments
- Keep `reloading` flag — but state machine makes suppression explicit

### Step 4: facaded

- Add `surface_event_t` enum to `facaded.h`
- Add `sm_t sm` field to `facade_surface` struct
- Define `surface_table[]` in `session.c`
- Replace all `surf->state = X` with `sm_run(&surf->sm, event)`
- Update face_handlers.c, session.c, facaded.c poll loop
- Add `SURFACE_CLOSING` timeout as `SURFACE_EV_TIMEOUT` event

### Step 5: veneer

- Add `veneer_state_t` enum to veneer/main.c (private, not in header)
- Replace `int closing` with state tracking
- Transitions: NORMAL → CLOSING (send CMD_CLOSE) → DEAD (on_close_ack)
- Add 5s timeout for CLOSE_ACK (check in ipc_poll)

### Step 6: tests

- Unit test for sm.h: create machine, run events, verify states
- Integration: countdown close → clean exit
- Integration: groucho close → clean exit
- Integration: hot-reload → old surface closes, new opens
- Stress: rapid blueprint toggle → no state corruption

---

## Files to create/modify

| File | Action |
|------|--------|
| `facade/src/com/sm.h` | **CREATE** — generic SM header |
| `facade/src/com/sm.c` | **CREATE** — generic SM implementation |
| `facade/src/com/Makefile` | MODIFY — add sm.o |
| `facade/src/face/face_internal.h` | MODIFY — add face_state_t, sm field |
| `facade/src/face/face_cmd.c` | MODIFY — define table, route through sm_run |
| `facade/src/bind/bind_internal.h` | MODIFY — add bind_state_t, sm field |
| `facade/src/bind/bind_recv.c` | MODIFY — define table, route through sm_run |
| `facade/src/facaded/facaded.h` | MODIFY — add surface_event_t, sm field |
| `facade/src/facaded/session/session.c` | MODIFY — define table, use sm_run |
| `facade/src/facaded/session/face_handlers.c` | MODIFY — use sm_run |
| `facade/src/facaded/facaded.c` | MODIFY — timeout as event |
| `faces/veneer/main.c` | MODIFY — veneer_state_t, replace closing flag |

---

## Verification

1. `tools/update.sh` — full rebuild, all binaries installed
2. Run countdown: `~/bin/squiz --facade test/tmp/.face -b countdown.face`
   - Click X → process exits cleanly, no zombies
   - Log shows: `SM: SURFACE_RUNNING + FACE_CLOSE → SURFACE_CLOSING`
   - Log shows: `SM: SURFACE_CLOSING + APP_QUIT → SURFACE_DEAD`
3. Run groucho: same test
4. Hot-reload: `facade_bind_reload()` → old surface closes, new opens
5. Check no raw `surf->state =` assignments remain: `grep -rn "\.state\s*=" facade/src/facaded/`
6. Check sm_run coverage: every state+event combo either has a handler or is NULL (logged)
