/* teardown.c — teardown funnel + SM entry-action effects (Phase 2) */

#include "teardown.h"
#include "surface_sm.h"
#include "../internal.h"
#include "../peer.h"
#include "../../log.h"
#include <string.h>
#include <time.h>

/* Face idle kill after last surface goes away (config face_kill_ms). */
#define FACE_KILL_SECS_DEFAULT 20

static int face_kill_secs(facaded_t *m)
{
	if (m && m->face_kill_ms > 0)
		return m->face_kill_ms / 1000;
	return FACE_KILL_SECS_DEFAULT;
}

static int close_grace_secs(facaded_t *m)
{
	if (m && m->close_grace_ms > 0)
		return m->close_grace_ms / 1000;
	return 5;
}

static int prompt_grace_secs(facaded_t *m)
{
	if (m && m->prompt_grace_ms > 0)
		return m->prompt_grace_ms / 1000;
	return 30;
}

const char *teardown_cause_name(teardown_cause_t cause)
{
	switch (cause) {
	case TEARDOWN_APP_QUIT:       return "APP_QUIT";
	case TEARDOWN_APP_DISCONNECT: return "APP_DISCONNECT";
	case TEARDOWN_APP_CLOSE:      return "APP_CLOSE";
	case TEARDOWN_ADMIN_CLOSE:    return "ADMIN_CLOSE";
	case TEARDOWN_TIMEOUT:        return "TIMEOUT";
	}
	return "UNKNOWN";
}

uint8_t teardown_reason(teardown_cause_t cause)
{
	switch (cause) {
	case TEARDOWN_APP_QUIT:       return REASON_APP_QUIT;
	case TEARDOWN_APP_DISCONNECT: return REASON_APP_CRASHED;
	case TEARDOWN_APP_CLOSE:      return REASON_APP_CLOSE;
	case TEARDOWN_ADMIN_CLOSE:    return REASON_ADMIN_CLOSE;
	case TEARDOWN_TIMEOUT:        return REASON_TIMEOUT;
	}
	return REASON_NONE;
}

/* --- local effect helpers --- */

static facade_face_t *surface_face(facaded_t *m, facade_surface_t *surf)
{
	if (!m || !surf || surf->face_idx == UINT32_MAX ||
	    surf->face_idx >= m->face_count)
		return NULL;
	return &m->faces[surf->face_idx];
}

static facaded_t *surf_m(facade_surface_t *surf)
{
	return surf->session ? surf->session->m : NULL;
}

/* Topology A: face keys surfaces by (session, surface) — never surface alone. */
static void face_send_close(facaded_t *m, facade_face_t *f,
                            uint16_t session_id, uint32_t surface_id,
                            uint8_t reason)
{
	if (!f || f->face_pid <= 0) return;
	msg_buf_t msg = msg_begin(CMD_CLOSE, session_id, (uint8_t)surface_id);
	msg_append_u8(&msg, reason);
	msg_send(m->face_srv, f->face_handle, &msg);
	log_info("TEARDOWN: CMD_CLOSE s%u/%u reason=%s → face pid=%d",
	         session_id, surface_id, reason_name(reason), f->face_pid);
}

static void face_send_close_ack(facaded_t *m, facade_face_t *f,
                                uint16_t session_id, uint32_t surface_id)
{
	if (!f || f->face_handle < 0) return;
	msg_buf_t ack = msg_begin(CMD_CLOSE_ACK, session_id, (uint8_t)surface_id);
	msg_send(m->face_srv, f->face_handle, &ack);
	log_info("TEARDOWN: CMD_CLOSE_ACK s%u/%u → face pid=%d",
	         session_id, surface_id, f->face_pid);
}

static void face_release(facaded_t *m, facade_face_t *f, teardown_cause_t cause)
{
	if (!f) return;
	if (f->ref_count > 0) f->ref_count--;
	log_debug("TEARDOWN: face pid=%d ref_count now %u (%s)",
	          f->face_pid, f->ref_count, teardown_cause_name(cause));
	if (f->ref_count == 0 && f->face_pid > 0) {
		int secs = face_kill_secs(m);
		f->kill_deadline = time(NULL) + secs;
		log_info("TEARDOWN: face pid=%d idle, kill_deadline in %ds",
		         f->face_pid, secs);
	}
}

/* --- entry-action effects (from surface_sm handlers only) --- */

void lifecycle_effects_die(facade_surface_t *surf, teardown_cause_t cause)
{
	/* Session pointer is the liveness flag: surface_free memsets it. */
	if (!surf || !surf->session) return;

	facaded_t *m = surf_m(surf);
	uint16_t session_id = surf->session->id;
	uint32_t sid = surf->id;
	/* State is already committed to DEAD; previous says which door we used. */
	uint8_t  from = surf->sm.previous;
	facade_face_t *f = m ? surface_face(m, surf) : NULL;

	log_info("TEARDOWN: session %u surface %u cause=%s from=%u",
	         session_id, sid, teardown_cause_name(cause), from);

	/* Multi-viewer: drop observers' surface state before free. */
	if (from == SURFACE_CLOSING || from == SURFACE_REOPEN_PROMPT ||
	    cause == TEARDOWN_TIMEOUT)
		surface_observer_notify(m, surf, CMD_CLOSE_ACK,
		                        teardown_reason(cause));
	else
		surface_observer_notify(m, surf, CMD_CLOSE,
		                        teardown_reason(cause));
	surface_observers_clear(surf);

	/* CLOSING/REOPEN_PROMPT mean the face is waiting for ack or prompt
	 * outcome. Timeout only fires from those. Anything else is forced. */
	if (from == SURFACE_CLOSING || from == SURFACE_REOPEN_PROMPT ||
	    cause == TEARDOWN_TIMEOUT)
		face_send_close_ack(m, f, session_id, sid);
	else
		face_send_close(m, f, session_id, sid, teardown_reason(cause));

	/* N2 role=1 (app local, face remote): face_send_close is a no-op
	 * (stub face_pid=0). Ship CMD_CLOSE on the peer so the far-side
	 * broker closes its local window — otherwise quit leaves a zombie. */
	if (surf->session && surf->session->peer_role == 1 &&
	    from != SURFACE_CLOSING && from != SURFACE_REOPEN_PROMPT &&
	    cause != TEARDOWN_TIMEOUT)
		peer_notify_close(m, surf->session, (uint8_t)sid,
		                  teardown_reason(cause));

	face_release(m, f, cause);
	surface_free(surf);
}

/* Siblings that will still be open after this surface closes. CLOSING /
 * REOPEN_PROMPT / DEAD are already going away — counting them makes the
 * last [X] report remaining>0 and the app never takes the last-window
 * exit (3-party close: app decides, and it needs an honest remaining). */
static uint32_t count_remaining_open(facade_surface_t *surf)
{
	uint32_t remaining = 0;
	for (uint32_t i = 0; i < surf->session->surface_count; i++) {
		facade_surface_t *o = &surf->session->surfaces[i];
		if (o == surf) continue;
		uint8_t st = sm_state(&o->sm);
		if (st == SURFACE_DEAD || st == SURFACE_CLOSING ||
		    st == SURFACE_REOPEN_PROMPT)
			continue;
		remaining++;
	}
	return remaining > 255 ? 255 : remaining;
}

void lifecycle_effects_begin_close(facade_surface_t *surf)
{
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return;

	/* Configurable app-response grace (default 5s). */
	surf->close_deadline = time(NULL) + close_grace_secs(m);

	uint32_t remaining = count_remaining_open(surf);

	uint8_t reason = surf->close_reason;
	if (reason == REASON_NONE)
		reason = REASON_USER_CLOSED;

	/* Phase 3: SURFACE_CLOSED replaces LAST_SURFACE on the app channel. */
	msg_buf_t msg = msg_begin(CMD_SURFACE_CLOSED,
	                           (uint16_t)(surf->session ? surf->session->id : 0),
	                           (uint8_t)surf->id);
	msg_append_u8(&msg, reason);
	msg_append_u8(&msg, (uint8_t)remaining);
	msg_append_u16(&msg, 0); /* text_len */
	msg_send(m->bind_srv, surf->session->app_handle, &msg);

	log_info("TEARDOWN: CLOSING surface %u reason=%s remaining=%u → app '%s'",
	         surf->id, reason_name(reason), remaining,
	         surf->session->app_name);
}

void lifecycle_effects_prompt_reopen(facade_surface_t *surf)
{
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return;

	/* User is deciding — prompt grace (default 30s). */
	surf->close_deadline = time(NULL) + prompt_grace_secs(m);

	uint32_t remaining = count_remaining_open(surf);

	uint8_t reason = surf->close_reason;
	if (reason == REASON_NONE) reason = REASON_USER_CLOSED;

	const char *text = surf->reopen_text ? surf->reopen_text : "";
	size_t tlen = strlen(text);
	if (tlen > 1024) tlen = 1024;

	facade_face_t *f = surface_face(m, surf);
	if (!f || f->face_handle < 0) {
		log_warn("PROMPT_REOPEN: no face for surface %u", surf->id);
		return;
	}

	msg_buf_t msg = msg_begin(CMD_PROMPT_REOPEN,
	                           (uint16_t)(surf->session ? surf->session->id : 0),
	                           (uint8_t)surf->id);
	msg_append_u8(&msg, reason);
	msg_append_u8(&msg, (uint8_t)remaining);
	msg_append_u16(&msg, (uint16_t)tlen);
	for (size_t i = 0; i < tlen; i++)
		msg_append_u8(&msg, (uint8_t)text[i]);
	msg_send(m->face_srv, f->face_handle, &msg);

	log_info("TEARDOWN: PROMPT_REOPEN surface %u reason=%s remaining=%u text='%s'",
	         surf->id, reason_name(reason), remaining, text);
}

/* --- public funnel: event dispatch only --- */

static uint8_t sm_event_for_cause(teardown_cause_t cause)
{
	return (cause == TEARDOWN_TIMEOUT) ? SURFACE_EV_TIMEOUT
	                                   : SURFACE_EV_APP_QUIT;
}

void lifecycle_surface_teardown(facaded_t *m, facade_session_t *s,
                                facade_surface_t *surf, teardown_cause_t cause)
{
	(void)m;
	(void)s;
	if (!surf) return;
	if (sm_state(&surf->sm) == SURFACE_DEAD) return;

	log_debug("TEARDOWN: dispatch %s on surface %u",
	          teardown_cause_name(cause), surf->id);
	sm_run(&surf->sm, sm_event_for_cause(cause));
}

void lifecycle_session_teardown(facaded_t *m, facade_session_t *s,
                                teardown_cause_t cause)
{
	if (!m || !s) return;

	log_info("TEARDOWN: session %u app='%s' cause=%s",
	         s->id, s->app_name ? s->app_name : "?",
	         teardown_cause_name(cause));

	for (uint32_t i = 0; i < s->surface_count; i++)
		lifecycle_surface_teardown(m, s, &s->surfaces[i], cause);

	session_free(s);
}
