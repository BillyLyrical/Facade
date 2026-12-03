/* sm.c */
/* Generic state machine — table-driven, NULL handler = invalid transition */

#include "sm.h"
#include "../log.h"
#include <string.h>

void sm_init(sm_t *sm, const sm_transition_t *table,
             uint8_t state_count, uint8_t event_count,
             void *ctx) {
	sm_init_at(sm, table, state_count, event_count, ctx, 0);
}

void sm_init_at(sm_t *sm, const sm_transition_t *table,
                uint8_t state_count, uint8_t event_count,
                void *ctx, uint8_t initial_state) {
	if (!sm) return;
	memset(sm, 0, sizeof(*sm));
	sm->table = table;
	sm->state_count = state_count;
	sm->event_count = event_count;
	sm->ctx = ctx;
	sm->current = initial_state;
	sm->state_names = NULL;
	sm->event_names = NULL;
}

void sm_set_names(sm_t *sm, const char *const *states,
                  const char *const *events) {
	if (!sm) return;
	sm->state_names = states;
	sm->event_names = events;
}

static const char *sm_state_name(sm_t *sm, uint8_t state) {
	if (sm->state_names && state < sm->state_count && sm->state_names[state])
		return sm->state_names[state];
	return "?";
}

static const char *sm_event_name(sm_t *sm, uint8_t event) {
	if (sm->event_names && event < sm->event_count && sm->event_names[event])
		return sm->event_names[event];
	return "?";
}

int sm_run(sm_t *sm, uint8_t event) {
	if (!sm || !sm->table) return -1;
	if (sm->current >= sm->state_count) {
		log_warn("sm: current state %d out of range (max %d)",
		         sm->current, sm->state_count);
		return -1;
	}
	if (event >= sm->event_count) {
		log_warn("sm: event %d out of range (max %d)",
		         event, sm->event_count);
		return -1;
	}

	const sm_transition_t *t = &sm->table[sm->current * sm->event_count + event];

	if (!t->handler) {
		log_debug("sm: REJECT %s + %s (no handler)",
		          sm_state_name(sm, sm->current),
		          sm_event_name(sm, event));
		return -1;
	}

	log_debug("sm: %s + %s → %s",
	          sm_state_name(sm, sm->current),
	          sm_event_name(sm, event),
	          sm_state_name(sm, t->next));

	/* Commit next state BEFORE the handler runs.
	 * Tricky: teardown handlers free/zero their ctx (the surface slot).
	 * If we wrote sm->current after the handler, that would be a
	 * use-after-free on the memset'd slot. Entry-action style (UML):
	 * transition first, then effects. Handlers that need the door they
	 * entered from read sm->previous. */
	sm->previous = sm->current;
	sm->current = t->next;
	return t->handler(sm->ctx, event);
}

uint8_t sm_state(const sm_t *sm) {
	return sm ? sm->current : 0;
}

void sm_set_state(sm_t *sm, uint8_t state) {
	if (sm) sm->current = state;
}
