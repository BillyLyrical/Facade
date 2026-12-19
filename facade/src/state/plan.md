# facade/src/state/ — state machines are the logic

One file per machine: the transition table, the entry-action handlers
that do the real work, and the name arrays for logs. Dispatch elsewhere
only routes messages into `sm_run()`. See `state.h` for the contract and
`facade/doc/todo/state_change.md` for the plan this directory serves.

## Files

- `state.h` — shared contract: handler rules (never fail the
  transition), current_msg pattern, data-channel carve-out, per-surface
  events on connection-level SMs.
- `face_sm.c` — face library connection SM (DEAD/WAITING/READY/
  RENDERING/CLOSING). Handlers parse `f->current_msg`, allocate
  surfaces, fire face callbacks. Table is total over per-surface events
  so multi-window traffic is never dropped; handlers refine state via
  the surface table (`refine_alive`).
- `bind_sm.c` — bind library connection SM (DEAD/WAITING_HELLO/
  WAITING_READY/RUNNING/CRASHED). Handlers parse `b->current_msg`,
  connect face sockets, fire bind callbacks. `bind_state_t` and its
  raw assignments are gone — this table is the only state truth.

## Planned here (state_change.md Stage 3+)

- `facaded_sm.c` — facaded's surface SM already lives in
  `broker/lifecycle/surface_sm.c` with handlers-as-logic; a move here is
  cosmetic and not scheduled.

## Gotchas

- Entry-action order: `sm_run()` commits the next state BEFORE calling
  the handler (see com/sm.c — teardown handlers free their ctx). A
  handler that did nothing restores `sm->previous` via `sm_set_state`.
- The face SM is connection-level; windows are per-surface. CLOSE of
  one window must not send the connection to CLOSING if others live —
  that's what `refine_alive` is for.
