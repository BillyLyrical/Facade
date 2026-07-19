# State Machines

Table-driven state machines for face, bind, and facaded. Each component
has a `sm_t` field. Transitions go through `sm_run()` — NULL handler =
invalid transition, logged and rejected.

3rd party devs never see the SM. They register callbacks and call
functions. The SM runs internally.

---

## Generic SM Module (`facade/src/com/sm.h`)

```c
typedef int (*sm_handler_t)(void *ctx, uint8_t event);

typedef struct sm_transition {
    sm_handler_t handler;   /* NULL = invalid transition */
    uint8_t      next;      /* next state (ignored if handler is NULL) */
} sm_transition_t;

typedef struct sm {
    uint8_t                current;
    uint8_t                state_count;
    uint8_t                event_count;
    const sm_transition_t *table;   /* [state_count][event_count] */
    void                  *ctx;     /* passed to handler */
} sm_t;

void sm_init(sm_t *sm, const sm_transition_t *table,
             uint8_t state_count, uint8_t event_count, void *ctx);
int  sm_run(sm_t *sm, uint8_t event);    /* 0 = ok, -1 = invalid */
uint8_t sm_state(const sm_t *sm);
```

The table is `static const` — compiler catches uninitialized fields.
Every transition is logged: `SM: STATE_A + EVENT_X → STATE_B`.

---

## Face State Machine

### States (`face_internal.h`)

```
FACE_SM_DEAD        Not connected or exited
FACE_SM_WAITING     FACE_HELLO sent, waiting for INIT
FACE_SM_READY       INIT received, sent FACE_READY
FACE_SM_RENDERING   NEW_SURFACE received, tree built, normal operation
FACE_SM_CLOSING     Received CMD_CLOSE, waiting for CLOSE_ACK
```

### Events

```
FACE_SM_EV_INIT         CMD_INIT from facaded
FACE_SM_EV_NEW_SURFACE  CMD_NEW_SURFACE from facaded
FACE_SM_EV_READY        Sent FACE_READY (internal)
FACE_SM_EV_CLOSE        CMD_CLOSE from facaded
FACE_SM_EV_CLOSE_ACK    CMD_CLOSE_ACK from facaded
FACE_SM_EV_CONFIG       CMD_CONFIG from facaded (stylesheet hot-reload)
FACE_SM_EV_DISCONNECT   facaded disconnected
```

### Transition Table

```
                    INIT         NEW_SURFACE   READY         CLOSE         CLOSE_ACK    CONFIG       DISCONNECT
─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
DEAD            →  WAITING      .             .             .             .             .            .
WAITING         →  .            .             → READY       .             .             .            → DEAD
READY           →  .            → RENDERING   .             .             .             .            .
RENDERING       →  .            .             .             → CLOSING     .             (no change)  → DEAD
CLOSING         →  .            .             .             . (rejected)  → DEAD        .            → DEAD
```

### What Handlers Do

- `face_on_init` — store session_id
- `face_on_ready` — set tree_received=1 (startup helper)
- `face_on_new_surface` — parse tree, fire on_widget/on_prop/on_bind/on_done
- `face_on_close` — fire on_close callback (face dev cleans up windows)
- `face_on_ack` — fire on_close_ack callback (face dev calls gtk_main_quit)
- `face_on_config` — fire on_config callback (face dev re-applies stylesheet)
- `face_on_disconnect` — fire on_close callback, mark dead

### Key Property: CLOSING is Idempotent

If CMD_CLOSE arrives while already CLOSING, the table has NULL for
`[CLOSING][CLOSE]` → rejected, logged, ignored. No double-free,
no double-callback.

---

## Bind State Machine

### States (`bind_internal.h`)

```
BIND_SM_DEAD           Not connected
BIND_SM_WAITING_HELLO  Connected, HELLO sent
BIND_SM_WAITING_READY  OK_HELLO received (session_id stored)
BIND_SM_RUNNING        OK_SURFACE received, connected to face
BIND_SM_CRASHED        FACE_CRASHED received
```

### Events

```
BIND_SM_EV_OK_HELLO       CMD_OK_HELLO from facaded
BIND_SM_EV_OK_SURFACE     CMD_OK_SURFACE from facaded
BIND_SM_EV_FACE_CRASHED   CMD_FACE_CRASHED from facaded
BIND_SM_EV_LAST_SURFACE   CMD_LAST_SURFACE from facaded
BIND_SM_EV_DISCONNECT     facaded disconnected
```

### Transition Table

```
                    OK_HELLO      OK_SURFACE    FACE_CRASHED  LAST_SURFACE  DISCONNECT
──────────────────────────────────────────────────────────────────────────────────────
DEAD            →  .             .             .             .             .
WAITING_HELLO   →  WAITING_READY .             .             .             .
WAITING_READY   →  .             → RUNNING     .             .             .
RUNNING         →  .             (no change)   → CRASHED     (no change)   .
CRASHED         →  .             .             .             .             .
```

### What Handlers Do

- `bind_on_ok_hello` — store session_id
- `bind_on_ok_surface` — connect to face URI, replay var_cache
- `bind_on_crashed` — fire on_face_crashed callback
- `bind_on_last_surface` — fire on_last_surface callback
- `bind_on_reconnect` — reconnect to new face URI, replay var_cache

### Reload Guard

`b->reloading` flag + state check. During reload, LAST_SURFACE and
FACE_CRASHED are suppressed. The SM makes this explicit — in RELOADING
state, those events map to NULL handlers (rejected).

---

## Facaded Surface State Machine

### States (`facaded.h`)

```
SURFACE_INIT            Allocated, no face assigned yet
SURFACE_WAITING_FACE    Face process not yet connected (spawned or spawning)
SURFACE_WAITING_READY   Face connected, waiting for FACE_READY after tree render
SURFACE_RUNNING         Face rendered tree, app connected — normal operation
SURFACE_CLOSING         Face sent CMD_CLOSE, waiting for app decision (5s deadline)
SURFACE_DEAD            Terminal — slot reusable
```

### Events

```
SURFACE_EV_REGISTER          App sent REGISTER
SURFACE_EV_FACE_HELLO        Face connected
SURFACE_EV_FACE_READY        Face sent FACE_READY
SURFACE_EV_FACE_CLOSE        Face sent CMD_CLOSE
SURFACE_EV_APP_QUIT          App sent QUIT or disconnected
SURFACE_EV_APP_REGISTER      App sent new REGISTER (during CLOSING)
SURFACE_EV_TIMEOUT           CLOSING timeout (5s)
SURFACE_EV_FACE_DISCONNECT   Face process died
```

### Transition Table

```
                     REGISTER    FACE_HELLO  FACE_READY  FACE_CLOSE  APP_QUIT     APP_REGISTER TIMEOUT    FACE_DISCONNECT
──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
INIT             →  WAITING_FACE .           .           .           .            .            .          .
WAITING_FACE     →  .           → WAITING_RDY .          .           .            .            .          → DEAD
WAITING_READY    →  .           .           → RUNNING    .          .            .            .          → DEAD
RUNNING          →  .           .           .           → CLOSING   → DEAD        .            .          → WAITING_FACE
CLOSING          →  .           .           .           .           → DEAD        → WAITING_RDY → DEAD     → DEAD
```

### Key Difference from Before

Old code had raw `surf->state = X` scattered across session.c,
face_handlers.c, and the poll loop. The SM centralizes all transitions
in one table. Each handler does the actual work (send messages, set
deadlines, allocate/free).

### Face Kill Policy

A face stays alive as long as it has surfaces (ref_count > 0).
When ref_count hits 0, start a 20s timer. If no new surface is assigned
within 20s, SIGKILL. If a new surface arrives before 20s, cancel the
timer (face reused — no kill/spawn cycle).

```
ref_count > 0    → face alive, no timer
ref_count == 0   → kill_deadline = now + 20
poll loop:        if now >= kill_deadline → SIGKILL + zero entry
ref_count > 0    → cancel kill_deadline (face reused)
```

Exception: face crash (unexpected disconnect) → immediate respawn,
no grace period.

---

## Close Protocol Flow

```
User clicks X
  → face: on_window_destroy → send CMD_CLOSE, CLOSING state
  → facaded: SURFACE_CLOSING, send LAST_SURFACE to app
  → App: on_last_surface → g_running=0, exits
  → facaded: BIND disconnect, sees CLOSING → send CLOSE_ACK to face
  → face: on_close_ack → exit GTK
  → Process exits cleanly ✓
```

### Hot-Reload Flows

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

**Face type switch** — facaded handles this:
```
facaded → decrements old face ref_count
facaded → if ref_count == 0: kill_deadline = now + 20
facaded → spawns/connects new face → FACE_HELLO → INIT → NEW_SURFACE
Old face gets disconnected when deadline expires.
```

---

## Public API (What 3rd Party Devs See)

The SM is internal. Devs register callbacks and call functions.

### Face Library (`facade/src/face/face.h`)

```c
facade_face_conn_t *facade_face_connect(const char *uri, uint32_t session_id);
void facade_face_on_widget(facade_face_conn_t *f, face_widget_fn fn, void *ud);
void facade_face_on_prop(facade_face_conn_t *f, face_prop_fn fn, void *ud);
void facade_face_on_bind(facade_face_conn_t *f, face_bind_fn fn, void *ud);
void facade_face_on_done(facade_face_conn_t *f, face_done_fn fn, void *ud);
void facade_face_on_var(facade_face_conn_t *f, face_var_fn fn, void *ud);
void facade_face_on_signal(facade_face_conn_t *f, face_signal_fn fn, void *ud);
void facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud);
void facade_face_on_close_ack(facade_face_conn_t *f, void (*fn)(uint16_t, void*), void *ud);
void facade_face_on_config(facade_face_conn_t *f, face_config_fn fn, void *ud);
int facade_face_ready(facade_face_conn_t *f, uint16_t surface_id);
int facade_face_close(facade_face_conn_t *f, uint16_t surface_id);
```

Internally, `drain_cmd()` does `sm_run(&f->sm, FACE_SM_EV_CLOSE)` when
CMD_CLOSE arrives. The handler fires the callback. No state management
for the dev.

### Bind Library (`facade/src/bind/bind.h`)

```c
facade_bind_t *facade_bind_connect(const char *uri);
int facade_bind_hello(facade_bind_t *b, const char *name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp);
void facade_bind_on_last_surface(facade_bind_t *b, facade_last_surface_fn fn, void *ud);
void facade_bind_on_face_crashed(facade_bind_t *b, facade_face_crashed_fn fn, void *ud);
int facade_bind_quit(facade_bind_t *b);
int facade_bind_reload(facade_bind_t *b, const char *bp_text);
```

---

## Implementation Files

| File | What |
|------|------|
| `facade/src/com/sm.h` | Generic SM header |
| `facade/src/com/sm.c` | Generic SM implementation |
| `facade/src/face/face_internal.h` | Face SM enums, sm_t field |
| `facade/src/face/face_cmd.c` | Face SM table, sm_run in dispatch |
| `facade/src/bind/bind_internal.h` | Bind SM enums, sm_t field |
| `facade/src/bind/bind_recv.c` | Bind SM table, sm_run in dispatch |
| `facade/src/facaded/facaded.h` | Surface SM enums, sm_t field |
| `facade/src/facaded/session/session.c` | Surface SM table, sm_run |
| `facade/src/facaded/session/face_handlers.c` | Face disconnect SM handling |
| `facade/src/facaded/facaded.c` | Timeout as SM event |

---

## Lessons Learned

**Declare state BEFORE the attempt, roll back on failure.** If you mark
DEAD after sending, the face disconnect handler sees RUNNING and respawns.

**facaded must never block.** A blocking timeout freezes the entire broker.
Use deadline timestamps checked on each poll() iteration.

**Don't kill a process in the same call as sending it a message.** The
message is buffered in the pipe but the process is dead before drain().
Use a non-blocking deadline (check each loop iteration).

**GTK signal ordering:** `delete-event` fires before `destroy`. For
protocol messages that need the widget alive (waiting for ACK), use
`delete-event` and return TRUE to block. For simple cleanup, use `destroy`.

**Never delete log files while processes have them open.** The fd follows
the inode. Use `> file` to truncate. Clear logs BEFORE test runs.
