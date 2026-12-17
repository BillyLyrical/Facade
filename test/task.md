# Session Notes — 2026-07-20

## Status

Committed `9b03610` — SM integration, named transitions, single-state source, doc overhaul.

## What Works

- SM module (`sm.h/sm.c`) with named logging: `WAITING + NEW_SURFACE → RENDERING`
- `sm_init_at()` for SMs starting mid-lifecycle
- `sm_set_state()` for teardown/shortcuts
- Face, bind, facaded SMs all use `sm_run()` with tables
- `surf->state` removed from facaded — `sm_state(&surf->sm)` is single source of truth
- `states.md` consolidates `state_machine_plan.md` and `state_public_api.md`
- Docs updated: `ipc_flow.md`, `actual_command_flow.md`, `writing_*.md`
- `countdown` builds and runs (when launched from agent shell)
- Face SM handles NEW_SURFACE in CLOSING state (hot reload)

## Remaining Bug: Window Flash

Countdown shows window briefly then exits when run from user's terminal.

### Root Cause (suspected)

NNG pair1 poly socket race: `ipc_server_create` returns before the listener is
accepting connections. When facaded sends OK_SURFACE to the app, the app dials
the face URI and gets "Connection refused".

### What Was Tried

1. **Retry loop in `bind_recv.c:auto_connect_face`** — 10 retries × 50ms.
   User said it's a code smell (right). Reverted.

2. **Probe in `ipc_server_create`** — dial own socket with `nng_pair1_open`.
   Broke polyamorous socket pipe tracking (connections dropped after OK_HELLO).

3. **Probe with `nng_pair1_open_poly`** — matches server socket type.
   Works in agent tests but still fails for user. Needs investigation.

### What's NOT Working

The probe succeeds in agent's shell but fails in user's terminal. Possible causes:
- Different NNG version behavior
- Socket file permissions
- Environment difference (DISPLAY, XDG_RUNTIME_DIR)
- Timing difference (agent runs via `timeout`, user runs directly)

### Next Steps

1. **Test with `nng_pair1_open_poly` probe from user's terminal** — check if
   `ipc_server.c` probe code is actually compiled into the installed binary.
   Run: `strings ~/bin/facaded | grep probe` or check `~/.facade/lib/libfacade-face.so`.

2. **If probe is in binary but still fails**: The issue may be that the probe
   connects and disconnects, leaving the poly socket in a bad state for the
   FIRST real client. Try removing the probe and instead have veneer wait for
   the socket file to exist before sending FACE_HELLO.

3. **Alternative fix**: In veneer's `facade_face_hello()`, after `ipc_server_init()`,
   stat() the socket file in a loop until it exists. This confirms the listener
   created the socket before veneer sends FACE_HELLO.

4. **Alternative fix 2**: Add a flag to `ipc_server_create` that does a
   blocking `nng_dial` with a timeout (not NONBLOCK) to ensure the listener
   is fully accepting.

## Files Modified

### Core
- `facade/src/com/sm.h` — added `sm_init_at()`, `sm_set_state()`, name fields
- `facade/src/com/sm.c` — named logging, `sm_set_state()` impl
- `facade/src/com/ipc_server.c` — probe with poly socket (still buggy)

### Face library
- `facade/src/face/face.c` — `sm_init_at()` at WAITING state
- `facade/src/face/face_cmd.c` — CMD_INIT dispatch, name arrays, NEW_SURFACE in WAITING/CLOSING
- `facade/src/face/face_internal.h` — extern name arrays

### Bind library
- `facade/src/bind/bind.c` — `sm_init_at()` at WAITING_HELLO
- `facade/src/bind/bind_recv.c` — name arrays, WAITING_HELLO table entry, removed retry loop
- `facade/src/bind/bind_internal.h` — extern name arrays

### Facaded
- `facade/src/facaded/facaded.h` — removed `surf->state` field
- `facade/src/facaded/facaded.c` — `sm_state()` reads
- `facade/src/facaded/session/session.c` — all raw assignments → sm_run/sm_set_state
- `facade/src/facaded/session/face_handlers.c` — all raw assignments → sm_run/sm_set_state
- `facade/src/facaded/session/face_swap.c` — `sm_state()` reads
- `facade/src/facaded/admin/admin_cmd.c` — `sm_state()` reads
- `facade/src/facaded/admin/admin_state.c` — `sm_state()` reads

### Docs
- `facade/doc/states.md` — NEW, consolidates SM plan + public API
- `facade/doc/ipc_flow.md` — rewritten with flat CMD_* bytes
- `facade/doc/actual_command_flow.md` — SM section updated
- `facade/doc/writing_facades.md` — SM section, kill_deadline 20s
- `facade/doc/writing_apps.md` — thread-safe, register() 2 args
- `facade/doc/writing_bindings.md` — callback signatures with surface_id

### Apps
- `apps/countdown/countdown.c` — .face filenames, debug logging
- `apps/countdown/countdown2.face` — Title widget in first window
- `apps/countdown/Makefile` — fixed identity.sh path

### Deleted
- `facade/doc/todo/state_machine_plan.md` — consolidated into states.md
- `facade/doc/todo/state_public_api.md` — consolidated into states.md

## Key Learnings

1. **NNG pair1 poly sockets** — probe with non-poly breaks pipe tracking.
   Must use same socket type (poly) for probe.

2. **`nng_listener_start` is async** — returns before socket is accepting.
   Need to verify readiness before dependent code runs.

3. **Two state fields = sync bugs** — removing `surf->state` and using
   `sm_state()` as single source eliminated an entire class of bugs.

4. **SM tables must match actual protocol flow** — face SM needed
   NEW_SURFACE in WAITING (not just READY) and in CLOSING (for reload).

5. **`sm_init_at()` is essential** — SMs that start mid-lifecycle (face at
   WAITING, bind at WAITING_HELLO) need non-zero initial states.
