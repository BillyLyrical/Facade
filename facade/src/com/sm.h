#ifndef FACADE_SM_H
#define FACADE_SM_H

#include <stdint.h>

/* Generic state machine — table-driven, NULL handler = invalid transition.

   Usage:
     1. Define state and event enums (STATE_COUNT, EVENT_COUNT)
     2. Define a static const sm_transition_t table[STATE_COUNT][EVENT_COUNT]
     3. Initialize with sm_init()
     4. Run events with sm_run()

   NULL handler entries are rejected (logged, current state unchanged).
   The compiler warns about uninitialized fields in static const tables. */

typedef int (*sm_handler_t)(void *ctx, uint8_t event);

typedef struct sm_transition {
	sm_handler_t handler;   /* NULL = invalid transition */
	uint8_t      next;      /* next state (ignored if handler is NULL) */
} sm_transition_t;

typedef struct sm {
	uint8_t                current;
	uint8_t                previous;      /* state before last transition */
	uint8_t                state_count;
	uint8_t                event_count;
	const sm_transition_t *table;   /* [state_count][event_count] */
	void                  *ctx;     /* passed to handler */
	const char *const     *state_names;  /* optional: state name array */
	const char *const     *event_names;  /* optional: event name array */
} sm_t;

/* Initialize a state machine */
void sm_init(sm_t *sm, const sm_transition_t *table,
             uint8_t state_count, uint8_t event_count,
             void *ctx);

/* Initialize at a specific state (for SMs that start mid-lifecycle) */
void sm_init_at(sm_t *sm, const sm_transition_t *table,
                uint8_t state_count, uint8_t event_count,
                void *ctx, uint8_t initial_state);

/* Set name tables for logging (optional) */
void sm_set_names(sm_t *sm, const char *const *states,
                  const char *const *events);

/* Run an event. Returns 0 on success, -1 if transition is invalid. */
int sm_run(sm_t *sm, uint8_t event);

/* Get current state */
uint8_t sm_state(const sm_t *sm);

/* Force state (for teardown/shortcuts that bypass normal transitions) */
void sm_set_state(sm_t *sm, uint8_t state);

#endif /* FACADE_SM_H */
