#ifndef FACADE_LIFECYCLE_TEARDOWN_H
#define FACADE_LIFECYCLE_TEARDOWN_H

/*
 * Teardown funnel + SM entry-action effects (Phase 2).
 *
 * Callers never send/close/free around the surface SM. They:
 *   lifecycle_surface_teardown(m, s, surf, cause)   // or sm_run an event
 * and the handler performs the effects.
 *
 * Wire protocol unchanged in Phase 1–2 (CLOSE / CLOSE_ACK / LAST_SURFACE).
 */

#include "../facaded.h"
#include "../session/session.h"

typedef enum {
	TEARDOWN_APP_QUIT,       /* CMD_QUIT from app */
	TEARDOWN_APP_DISCONNECT, /* app IPC EOF / ungraceful */
	TEARDOWN_APP_CLOSE,      /* app CMD_CLOSE_SURFACE */
	TEARDOWN_ADMIN_CLOSE,    /* admin CMD_ADMIN_CLOSE_SURFACE */
	TEARDOWN_TIMEOUT,        /* close grace expired while CLOSING */
} teardown_cause_t;

const char *teardown_cause_name(teardown_cause_t cause);
uint8_t     teardown_reason(teardown_cause_t cause);

/* Map cause → SM event and sm_run. Effects live in surface_sm handlers. */
void lifecycle_surface_teardown(facaded_t *m, facade_session_t *s,
                                facade_surface_t *surf, teardown_cause_t cause);

/* Every live surface in the session dies via the funnel, then session_free. */
void lifecycle_session_teardown(facaded_t *m, facade_session_t *s,
                                teardown_cause_t cause);

/* --- entry-action effects (called only from surface_sm handlers) --- */

/* DEAD-entry: CLOSE_ACK if already CLOSING (or timeout), else CMD_CLOSE.
 * Face bookkeeping, then surface_free. */
void lifecycle_effects_die(facade_surface_t *surf, teardown_cause_t cause);

/* CLOSING-entry: arm close grace, send CMD_SURFACE_CLOSED to the app. */
void lifecycle_effects_begin_close(facade_surface_t *surf);

/* REOPEN_PROMPT-entry: tell the viewer to show the Because prompt. */
void lifecycle_effects_prompt_reopen(facade_surface_t *surf);

#endif /* FACADE_LIFECYCLE_TEARDOWN_H */
