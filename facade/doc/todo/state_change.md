# Rebuild Face and Bind Libraries Around State Machines

## The Problem

Face and Bind libraries have two parallel systems: imperative dispatch logic that does the real work, and a state machine that just tracks transitions. The SM handlers are no-ops (return 0 with "work done before sm_run" comments). This means:

- Changes must be synchronized across both systems
- The dispatch switch duplicates the SM routing
- State violations are caught by the SM but the work already happened
- The code is brittle because the real logic is scattered across imperative switches

## The Fix

**The SM IS the logic.** Handlers do the real work. The dispatch function just routes messages to `sm_run()`. No more "work first, SM last" pattern.

### Key Design Decisions

1. **Current message context**: Handlers need access to the message payload. Store it on the struct before `sm_run()`. Add a `current_msg` field to both structs.

2. **Error handling**: Handlers never fail the transition. They handle errors internally (log, skip, continue). The SM always advances. This is a mobile network — expect errors, recover gracefully.

3. **Data channel commands**: VAR_SET, SIGNAL_SEND, CAPTURE_REQUEST don't go through the SM. They stay as a separate dispatch path — they're orthogonal to lifecycle.

4. **No outbound state checks**: Outbound IPC calls are effects of states, not drivers. The caller is responsible for calling them at the right time. The SM handles inbound message handling and state tracking.

5. **Bind `b->state`**: Delete it and the `bind_state_t` enum. 3 raw assignments go away.

6. **Reload guard**: Keep `b->reloading` flag outside the SM. It's orthogonal to connection state.

## Changes

### Stage 0: Create `facade/src/state/` directory

All state tables, handlers, and name arrays live here. This is the single source of truth for system behavior.

```
facade/src/state/
  face_sm.c      ← face SM: table + handlers + names
  bind_sm.c      ← bind SM: table + handlers + names
  facaded_sm.c   ← facaded SM: table + handlers + names
  state.h        ← shared declarations (handler prototypes, current_msg structs)
```

### Stage 1: Face Library

**face_internal.h:**
- Add `current_msg` struct to `facade_face_client`:
  ```c
  struct face_msg {
      uint8_t cmd;
      uint32_t surface_id;
      const uint8_t *payload;
      uint16_t payload_len;
  } current_msg;
  ```

**NEW `facade/src/state/face_sm.c`:**
- Move all face SM handlers from `face_cmd.c` here
- Move `face_sm_table`, `face_state_names`, `face_event_names` here
- Handlers do real work: parse payload, allocate surface, fire callbacks
- Includes `face_internal.h` for struct access

**face_cmd.c:**
- Delete `dispatch_surface()` function (work moved to handlers)
- Delete SM handlers, table, name arrays (moved to `state/face_sm.c`)
- Simplify `dispatch_cmd()`:
  - CMD_INIT, CMD_NEW_SURFACE, CMD_CLOSE, CMD_CLOSE_ACK, CMD_CONFIG → set `f->current_msg`, call `sm_run()`
  - CMD_VAR_SET, CMD_SIGNAL_SEND, CMD_CAPTURE_REQUEST → data dispatch (no SM)
- `drain_cmd()` stays as wire parser + dispatch router

**face.c:**
- No changes to outbound calls — caller's responsibility

### Stage 2: Bind Library

**bind_internal.h:**
- Delete `bind_state_t` enum and `b->state` field
- Add `current_msg` struct to `facade_bind_t`:
  ```c
  struct bind_msg {
      uint8_t cmd;
      uint16_t surface_id;
      const uint8_t *payload;
      uint16_t payload_len;
  } current_msg;
  ```

**NEW `facade/src/state/bind_sm.c`:**
- Move all bind SM handlers from `bind_recv.c` here
- Move `bind_sm_table`, `bind_state_names`, `bind_event_names` here
- Handlers do real work: extract session_id, connect face, fire callbacks
- Includes `bind_internal.h` for struct access

**bind_recv.c:**
- Delete SM handlers, table, name arrays (moved to `state/bind_sm.c`)
- Simplify `bind_recv_one()`:
  - CMD_OK_HELLO, CMD_OK_SURFACE, CMD_FACE_CRASHED, CMD_LAST_SURFACE → set `b->current_msg`, call `sm_run()`
  - CMD_FACE_SIGNAL, CMD_FACE_VAR → data dispatch (no SM)
  - CMD_ERROR, CMD_STATE_*, CMD_CROSSAPP_* → dispatch (no SM)
- Delete `b->state = BIND_RUNNING` in `auto_connect_face()`

**bind.c:**
- `facade_bind_connect()`: delete `b->state = BIND_CONNECTING`
- `facade_bind_hello()`: delete `b->state = BIND_WAITING_FACE`

### Stage 3: Facaded

**NEW `facade/src/state/facaded_sm.c`:**
- Move facaded SM handlers from `session.c` here
- Move `surface_sm_table`, name arrays here
- Includes `facaded.h` for struct access

**session.c:**
- Delete SM handlers, table, name arrays (moved to `state/facaded_sm.c`)
- Set `surf->current_msg` before `sm_run()` calls

### Stage 4: Documentation — `facade/doc/writing_states.md`

Create `writing_states.md` documenting:
- SM module API (`sm.h`)
- How to define states, events, and transition tables
- Handler contract: always return 0, handle errors internally
- Current message context pattern
- Data channel commands vs lifecycle commands
- Outbound IPC is the caller's responsibility (effects of states, not drivers)

## Files Modified

- `facade/src/state/` — NEW directory
- `facade/src/state/state.h` — shared declarations
- `facade/src/state/face_sm.c` — face SM (table + handlers + names)
- `facade/src/state/bind_sm.c` — bind SM (table + handlers + names)
- `facade/src/state/facaded_sm.c` — facaded SM (table + handlers + names)
- `facade/src/face/face_internal.h` — add `current_msg` field
- `facade/src/face/face_cmd.c` — thin dispatch (delete handlers, table, dispatch_surface)
- `facade/src/bind/bind_internal.h` — delete `bind_state_t`, add `current_msg`
- `facade/src/bind/bind_recv.c` — thin dispatch (delete handlers, table)
- `facade/src/bind/bind.c` — delete raw assignments
- `facade/src/facaded/session/session.c` — thin dispatch (delete handlers, table)
- `facade/doc/writing_states.md` — NEW

## Verification

1. `tools/update.sh` — rebuild all
2. Run countdown from user's terminal — verify single window works
3. Run countdown2 — verify double-window works
4. Click X — verify clean close (no zombies, no hang)
5. Hot-reload blueprint — verify CLOSING → RENDERING transition
6. Check logs: all transitions logged as `SM: STATE + EVENT → NEXT_STATE`
7. No raw `b->state` assignments remain
8. Open `facade/src/state/` — all SM behavior visible in one directory
