# Writing State Machines

Developer guide for defining, modifying, and debugging state machines in
Facade. The SM is the single source of truth for component behavior.

---

## Architecture

```
facade/src/com/sm.h, sm.c       ← generic SM types + implementation
facade/src/face/face_internal.h ← face SM enum, table, handlers, names
facade/src/broker/lifecycle/
  surface_sm.c / surface_sm.h   ← V4 surface lifecycle SM

facade/src/face/face_cmd.c      ← thin dispatch: parse wire → sm_run()
facade/src/bind/bind_recv.c     ← thin dispatch: parse wire → sm_run()
facade/src/broker/session/      ← thin dispatch: parse wire → sm_run()
```

The dispatch files parse wire headers and route to `sm_run()`. The SM
tables/handlers live next to their component. Reading one SM file tells
you everything that component does.

---

## Adding a New State

1. Add enum value to the state enum (in the component's `*_internal.h`)
2. Increment `STATE_COUNT`
3. Add name string to `state_names[]`
4. Add row to `sm_transition_table[][]` (NULL entries = invalid)
5. Implement handler function
6. Wire handler into the table

Example — adding `FACE_SM_RELOADING` to the face SM:

```c
// face_internal.h — add to state enum
enum {
    FACE_SM_DEAD,
    FACE_SM_WAITING,
    FACE_SM_READY,
    FACE_SM_RENDERING,
    FACE_SM_CLOSING,
    FACE_SM_RELOADING,    // NEW
    FACE_SM_STATE_COUNT
};
```

```c
// state/face_sm.c — add name, handler, table entries
const char *face_state_names[FACE_SM_STATE_COUNT] = {
    ...
    [FACE_SM_RELOADING] = "RELOADING",
};

static int face_sm_on_reload(void *ctx, uint8_t event) {
    facade_face_conn_t *f = ctx;
    struct face_msg *m = &f->current_msg;
    // do the work
    return 0;
}

// Add entries to the table for each state that can reach RELOADING
```

---

## Adding a New Event

1. Add enum value to the event enum
2. Increment `EVENT_COUNT`
3. Add name string to `event_names[]`
4. Add column entries to `sm_transition_table[][]`
5. Map wire command to event in dispatch

```c
// face_internal.h — add to event enum
enum {
    FACE_SM_EV_INIT,
    FACE_SM_EV_NEW_SURFACE,
    ...
    FACE_SM_EV_RELOAD,    // NEW
    FACE_SM_EV_COUNT
};
```

```c
// state/face_sm.c — add name, handler, table entries
const char *face_event_names[FACE_SM_EV_COUNT] = {
    ...
    [FACE_SM_EV_RELOAD] = "RELOAD",
};
```

```c
// face_cmd.c — map wire cmd to SM event
case CMD_RELOAD:
    f->current_msg = (struct face_msg){cmd, surface_id, payload, payload_len};
    sm_run(&f->sm, FACE_SM_EV_RELOAD);
    break;
```

---

## Handler Contract

Handlers always return 0. They never fail the transition.

```c
static int face_sm_on_new_surface(void *ctx, uint8_t event) {
    facade_face_conn_t *f = ctx;
    struct face_msg *m = &f->current_msg;

    // Parse payload, allocate surface, fire callbacks.
    // If payload is malformed: log and return 0.
    // If allocation fails: log and return 0.
    // The SM always advances.

    return 0;
}
```

Why: This is a mobile network. Errors happen. The SM must recover
gracefully. If a payload is malformed, log it and move on. The state
still transitions — the component doesn't get stuck.

---

## Current Message Context

Handlers need access to the message payload. Store it on the struct
before calling `sm_run()`.

```c
// In the internal header:
struct face_msg {
    uint8_t cmd;
    uint32_t surface_id;
    const uint8_t *payload;
    uint16_t payload_len;
};

struct facade_face_client {
    ...
    struct face_msg current_msg;
    sm_t sm;
    ...
};
```

```c
// In dispatch — set before sm_run:
f->current_msg = (struct face_msg){cmd, surface_id, payload, payload_len};
sm_run(&f->sm, FACE_SM_EV_NEW_SURFACE);
```

```c
// In handler — read from current_msg:
static int face_sm_on_new_surface(void *ctx, uint8_t event) {
    facade_face_conn_t *f = ctx;
    struct face_msg *m = &f->current_msg;
    // m->payload, m->payload_len, m->surface_id
    ...
    return 0;
}
```

---

## Data Channel vs Lifecycle Commands

Not all commands go through the SM. Only lifecycle commands do.

**Lifecycle commands** (go through SM):
- INIT, NEW_SURFACE, CLOSE, CLOSE_ACK, CONFIG (face)
- OK_HELLO, OK_SURFACE, FACE_CRASHED, LAST_SURFACE (bind)
- REGISTER, FACE_HELLO, FACE_READY, FACE_CLOSE, APP_QUIT (facaded)

**Data channel commands** (no SM involvement):
- VAR_SET, VAR_GET, VAR_DELETE, VAR_LIST
- SIGNAL_SEND
- CAPTURE_REQUEST, CAPTURE_IMAGE
- ERROR, STATE_*, CROSSAPP_*

Data channel commands happen in any state. They don't drive lifecycle
transitions. They stay in the dispatch function as a simple switch.

---

## Outbound IPC

Outbound IPC calls are effects of states, not drivers of states.

The caller is responsible for calling `facade_face_hello()`,
`facade_face_ready()`, `facade_face_close()` at the right time. The
SM doesn't gate outbound calls.

The SM tracks what happened (inbound messages). Outbound calls are
what the component does in response. The caller knows when to call them.

---

## Debugging

Every transition is logged:

```
SM: WAITING + NEW_SURFACE → RENDERING
SM: RENDERING + CLOSE → CLOSING
SM: CLOSING + CLOSE_ACK → DEAD
```

Invalid transitions are logged:

```
SM: DEAD + NEW_SURFACE → REJECT (null handler)
```

The log shows the full state/event name because `sm_set_names()` attaches
name arrays. If you see "REJECT" in logs, the dispatch sent an event
that's not valid for the current state — check the dispatch mapping.

---

## Testing State Transitions

To verify a specific flow:

1. Clear logs: `> ~/.facade/log/facaded.log`
2. Run the component
3. Trigger the flow (e.g., click X for close)
4. Check logs: `grep "SM:" ~/.facade/log/facaded.log`

Expected close flow:
```
SM: RENDERING + CLOSE → CLOSING
SM: CLOSING + CLOSE_ACK → DEAD
```

If you see unexpected transitions, the dispatch is mapping commands to
wrong events, or the table has wrong entries.

---

## File Reference

| File | Contains |
|------|----------|
| `facade/src/com/sm.h` | Generic SM types and API |
| `facade/src/com/sm.c` | Generic SM implementation |
| `facade/src/face/face_internal.h` | Face SM: enum, table, handlers, names |
| `facade/src/broker/lifecycle/surface_sm.c` | Surface lifecycle SM (V4) |
| `facade/doc/states.md` | SM specifications (states, events, transitions) |
