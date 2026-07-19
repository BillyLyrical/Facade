/* sm.c */
/* Generic state machine — table-driven, NULL handler = invalid transition */

#include "sm.h"
#include "../log.h"
#include <string.h>

void sm_init(sm_t *sm, const sm_transition_t *table,
             uint8_t state_count, uint8_t event_count,
             void *ctx) {
	if (!sm) return;
	memset(sm, 0, sizeof(*sm));
	sm->table = table;
	sm->state_count = state_count;
	sm->event_count = event_count;
	sm->ctx = ctx;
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
		log_debug("sm: rejected event %d in state %d (no handler)",
		          event, sm->current);
		return -1;
	}

	log_debug("sm: state %d + event %d → state %d",
	          sm->current, event, t->next);

	int rc = t->handler(sm->ctx, event);
	sm->current = t->next;
	return rc;
}

uint8_t sm_state(const sm_t *sm) {
	return sm ? sm->current : 0;
}
