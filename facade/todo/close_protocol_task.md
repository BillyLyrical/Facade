# Close Protocol — Window Exit Bug

## Status: SM INTEGRATED, SINGLE-WINDOW WORKS, ENV ISSUE REMAINS

### Fixed

1. **veneer `on_window_destroy` rebuilding guard removed** — now always sends CMD_CLOSE
2. **facaded disconnect handler uses `kill_deadline = now + 20`** — no more immediate SIGTERM
3. **`closing` flag replaced with `veneer_state_t`** — VENEER_NORMAL/CLOSING/DEAD
4. **`on_close` no longer resets state** — only destroys windows, state machine untouched
5. **Generic SM module** (`sm.h/sm.c`) — table-driven, NULL handler = invalid transition
6. **SM integrated into face, bind, facaded, veneer** — all transitions through sm_run()
7. **fonzie missing `on_last_surface`** — added, window close now exits cleanly
8. **kill_deadline changed from 3s to 20s** — face lingers after last surface

### Current issue

Single window works. Double window (countdown2) has problems — likely a state machine
ordering issue when two surfaces share one face.

Running from my shell works. Running from user's terminal fails — possible environment
difference. Needs investigation.

---

## The Close Protocol Flow

```
User clicks X
  → veneer: on_window_destroy → send CMD_CLOSE, closing=1
  → facaded: SURFACE_CLOSING, send LAST_SURFACE to app
  → App: on_last_surface → g_running=0, exits
  → facaded: BIND disconnect, sees CLOSING → send CLOSE_ACK to face
  → veneer: on_close_ack → closing=0, gtk_main_quit()
  → Process exits cleanly ✓
```

This works IF the full round-trip completes within the 3s kill_deadline.
It can fail if veneer's GTK loop is blocked, or if multiple surfaces
create confusing state.

---

## The Deeper Problem

**Veneer** uses `int closing` — can't distinguish "waiting for CLOSE_ACK"
from "close done" from "close in progress".

**facaded** uses `surface_state_t` but transitions are imperative:
```c
surf->state = SURFACE_CLOSING;  // raw assignment, no validation
```
No structured logging, no precondition checks, no transition history.

**face** has NO state enum at all — tracks via `tree_received` flag and
`surface.active` boolean. Can't tell if it's waiting for INIT, rendering,
or closing.

---

## Proposed Fix: explicit state machines

### Veneer state machine

Replace `int closing` with:

```c
typedef enum {
    VENEER_NORMAL,      // window alive, processing events
    VENEER_CLOSING,     // sent CMD_CLOSE, waiting for CLOSE_ACK
    VENEER_DEAD         // received CLOSE_ACK, ready to exit
} veneer_state_t;
```

Transitions:
```
NORMAL → CLOSING    (on_window_destroy: send CMD_CLOSE)
CLOSING → DEAD      (on_close_ack: received ACK)
CLOSING → DEAD      (timeout: 5s without ACK, force exit)
NORMAL → DEAD       (on_close: facaded tells us to close, not user-initiated)
```

Properties:
- In CLOSING: ignore further close requests (idempotent)
- In DEAD: ignore all messages, exit GTK
- Timeout ensures no infinite wait

### facaded: transition validation functions

The `surface_state_t` enum already exists. Replace raw assignments with:

```c
void surface_transition_closing(facade_surface_t *surf, const char *reason);
void surface_transition_dead(facade_surface_t *surf, const char *reason);
void surface_transition_running(facade_surface_t *surf, const char *reason);
```

Each function:
1. Logs the transition (structured: `TRANSITION: state → new_state (reason)`)
2. Validates the current state (rejects invalid transitions with a warning)
3. Sets the new state
4. Performs associated actions (send messages, set deadlines)

### face: add state enum

```c
typedef enum {
    FACE_DEAD,          // not running
    FACE_WAITING,       // spawned, waiting for INIT from facaded
    FACE_READY,         // INIT received, sent FACE_READY
    FACE_RENDERING,     // NEW_SURFACE received, tree built
    FACE_CLOSING        // received CMD_CLOSE, waiting for CLOSE_ACK
} face_state_t;
```

Key transition:
```
RENDERING → CLOSING  (receive CMD_CLOSE from facaded)
CLOSING → DEAD       (receive CLOSE_ACK, or timeout)
```

In CLOSING state: don't process new trees, don't send signals,
just drain until CLOSE_ACK arrives.

---

## Lessons Learned

### State machine discipline
**Declare state BEFORE the attempt, roll back on failure.** Not after.
If you mark DEAD after sending, the face disconnect handler sees RUNNING
and respawns.

### IPC timing in single-threaded brokers
**facaded must never block.** A blocking timeout freezes the entire broker.
Use deadline timestamps checked on each poll() iteration. Same pattern as
SURFACE_CLOSING timeouts (already in codebase).

### Send-then-kill is a race
**Don't kill a process in the same call as sending it a message.** The
message is buffered in the pipe but the process is dead before drain().
Either:
- Let the process exit naturally after receiving the message
- Use a non-blocking deadline (check each loop iteration)

### GTK signal ordering
**`delete-event` fires before `destroy`.** `destroy` fires after GTK has
already started tearing down the widget. For protocol messages that need
the widget alive (e.g., waiting for ACK), use `delete-event` and return
TRUE to block. For simple cleanup, use `destroy`.

### Log file lifecycle
**Never delete log files while processes have them open.** The fd follows
the inode to Trash. Use `> file` to truncate. Always clear logs BEFORE
test runs.

---

## Files

- `facade/src/com/sm.h`, `sm.c` — generic state machine module
- `faces/veneer/main.c` — veneer_state_t, on_window_destroy, on_close, on_close_ack
- `facade/src/facaded/session/session.c` — surface SM table, sm_run in handlers
- `facade/src/facaded/session/face_handlers.c` — face SM table, sm_run in handlers
- `facade/src/facaded/session/face_swap.c` — kill_deadline instead of immediate SIGTERM
- `facade/src/facaded/facaded.c` — timeout as SM event, 20s kill_deadline
- `facade/src/facaded/facaded.h` — surface_event_t enum, sm_t field
- `facade/src/face/face_internal.h` — face SM enums, sm_t field
- `facade/src/face/face_cmd.c` — face SM table, sm_run in dispatch_cmd
- `facade/src/bind/bind_internal.h` — bind SM enums, sm_t field
- `facade/src/bind/bind_recv.c` — bind SM table, sm_run in dispatch
- `apps/fonzie/main.c` — added missing on_last_surface handler
- `apps/masquerade/masquerade` — fixed FACADE_HOME path
