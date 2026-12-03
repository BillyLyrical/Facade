# State Machines

Table-driven state machines for face, bind, and facaded. Each component
has a `sm_t` field. Transitions go through `sm_run()` — NULL handler =
invalid transition, logged and rejected.

**Phase 2+ rule:** handlers own effects (IPC, timers, free). Callers only
decode wire → pick event → `sm_run`. Never `sm_set_state` except the
`surface_free` DEAD-slot sentinel.

3rd party devs never see the SM. They register callbacks and call
functions. The SM runs internally.

See also: `facade/src/broker/lifecycle/About.md` (as-built lifecycle map).

---

## Generic SM Module (`facade/src/com/sm.h`)

```c
typedef int (*sm_handler_t)(void *ctx, uint8_t event);

typedef struct sm_transition {
    sm_handler_t handler;   /* NULL = invalid transition */
    uint8_t      next;      /* next state (ignored if handler is NULL) */
} sm_transition_t;

typedef struct sm {
    uint8_t current;
    uint8_t previous;       /* state before last transition */
    ...
} sm_t;
```

`sm_run` commits `previous`/`current` **before** the handler (entry-action
style) so teardown handlers can free `ctx`. Handlers that need the door they
entered from read `sm->previous`.

Every transition is logged: `sm: STATE + EVENT → NEXT`.

---

## Surface SM (facaded) — source of truth

**File:** `facade/src/broker/lifecycle/surface_sm.c`  
**States:** `facade/src/broker/facaded.h` `surface_state_t`

```
INIT ──REGISTER───────────────────────────► WAITING_FACE
INIT ──FACE_REUSE─────────────────────────► WAITING_READY
WAITING_FACE ──FACE_HELLO─────────────────► WAITING_READY
WAITING_READY ──FACE_READY────────────────► RUNNING
RUNNING ──FACE_CLOSE──────────────────────► CLOSING
RUNNING ──REPLACE─────────────────────────► REPLACING
RUNNING ──FACE_DISCONNECT─────────────────► REPLACING   (crash, FACE_RESTARTED)
RUNNING ──APP_QUIT────────────────────────► DEAD
CLOSING ──REOPEN_REQUEST──────────────────► REOPEN_PROMPT
CLOSING ──APP_QUIT|TIMEOUT|DISCONNECT─────► DEAD
REOPEN_PROMPT ──REOPEN_OK─────────────────► RUNNING     (no rebuild)
REOPEN_PROMPT ──FORCE_CLOSE───────────────► DEAD
REOPEN_PROMPT ──TIMEOUT|QUIT|DISCONNECT───► DEAD
REPLACING ──FACE_READY────────────────────► RUNNING
REPLACING ──FACE_HELLO────────────────────► REPLACING
REPLACING ──QUIT|TIMEOUT|DISCONNECT───────► DEAD
```

### Entry actions (effects)

| Event | Effect |
|---|---|
| `REGISTER` | `facade_spawn_face` |
| `FACE_REUSE` | attach live face, `ref_count++`, send tree |
| `FACE_READY` | `OK_SURFACE(uri, reason)` or finish REPLACING |
| `FACE_CLOSE` | arm grace, `CMD_SURFACE_CLOSED` to app |
| `REPLACE` | `CMD_HIDE_SURFACE`, rebuild via target face |
| `REOPEN_REQUEST` | `CMD_PROMPT_REOPEN(Because…)` to face |
| `REOPEN_OK` | clear grace; same tree |
| `FORCE_CLOSE` | die with `REASON_USER_FORCE_CLOSED` |
| `APP_QUIT` / `TIMEOUT` / dying disconnect | `CMD_CLOSE` or `CLOSE_ACK`, face release, `surface_free` |

### Teardown causes → reasons

| Cause | `REASON_*` |
|---|---|
| app quit | `APP_QUIT` |
| app disconnect | `APP_CRASHED` |
| app close_surface | `APP_CLOSE` |
| admin close | `ADMIN_CLOSE` |
| grace timeout | `TIMEOUT` |
| face X | `USER_CLOSED` |
| force close prompt | `USER_FORCE_CLOSED` |
| reload | `HOT_RELOAD` |
| face swap | `FACE_SWAP` |
| face crash respawn | `FACE_RESTARTED` |

---

## Face library SM

Connection handshake SM lives on `facade_face_client` (`face_internal.h`).
Per-surface hide/prompt is driven by callbacks:

| Callback | When |
|---|---|
| `on_close` | broker destroy (`CMD_CLOSE` / `CMD_SURFACE_GONE`) |
| `on_close_ack` | final destroy confirm (`CMD_CLOSE_ACK`) |
| `on_hide` | `CMD_HIDE_SURFACE` (reload/swap) — hide, do not send CLOSE |
| `on_prompt_reopen` | `CMD_PROMPT_REOPEN` — Because dialog |
| `on_done` | tree built (show after hide) |

User X → `facade_face_close()` = hide-first + `CMD_CLOSE(USER_CLOSED)`.
`facade_face_reopen_ok` / `facade_face_force_close` answer the prompt.

---

## Bind library SM

```
DEAD → WAITING_HELLO → WAITING_READY → RUNNING
RUNNING + SURFACE_CLOSED → RUNNING   (self; optional handler)
RUNNING + OK_SURFACE     → RUNNING   (reconnect + var_cache_replay)
RUNNING + FACE_CRASHED   → CRASHED
```

**Silence = accept close.** If the app registers no `on_surface_closed` or
ignores the notice, it keeps running; facaded tears the surface down after
grace.

API: `facade_bind_on_surface_closed`, `facade_bind_reopen_surface`,
`facade_bind_close_surface`, `facade_bind_quit`.
(`on_last_surface` is **removed** — use `on_surface_closed`.)

---

## Timers (config `[broker]`)

| Timer | Key | Default | Fires |
|---|---|---|---|
| close grace | `close_grace_ms` | 5000 | finalize CLOSING |
| prompt grace | `prompt_grace_ms` | 30000 | finalize REOPEN_PROMPT |
| face idle kill | `face_kill_ms` | 20000 | `SIGKILL` idle face |
