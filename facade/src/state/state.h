#ifndef FACADE_STATE_H
#define FACADE_STATE_H

/* Shared declarations for the state-machine modules (face_sm, bind_sm,
 * facaded_sm). See facade/doc/todo/state_change.md.
 *
 * Contract (state_change.md "Key Design Decisions"):
 *
 *   1. The SM IS the logic. Handlers do the real work — parse payload,
 *      allocate, fire callbacks, send. Dispatch only routes a message to
 *      sm_run(); there is no "work first, SM last" split.
 *
 *   2. Handlers never fail the transition. sm_run() commits the next
 *      state BEFORE the handler runs (entry-action style). Handlers
 *      handle errors internally: log, skip, continue. Always return 0.
 *      A handler that did nothing may restore sm->previous via
 *      sm_set_state() so a no-op event leaves the tracker alone.
 *
 *   3. The in-flight message is stashed on the client struct as
 *      current_msg before sm_run() — sm_handler_t is (ctx, event) only.
 *      Valid for the duration of the handler call. See struct face_msg
 *      in face/face_internal.h (bind/facaded equivalents come with
 *      their own SM moves).
 *
 *   4. Data-channel commands (VAR_SET, SIGNAL_SEND, CAPTURE_REQUEST,
 *      attach replies) bypass the SM — they are orthogonal to
 *      connection lifecycle.
 *
 *   5. Per-surface events on a connection-level SM (the face SM tracks
 *      the connection, windows are many) refine the committed state
 *      when other surfaces are still live: a close that leaves windows
 *      open returns to RENDERING, not CLOSING/DEAD. This is why the
 *      face handlers consult the surface table after doing their work.
 */

#endif /* FACADE_STATE_H */
