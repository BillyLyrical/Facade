/* surface_sm.c — facaded per-surface lifecycle SM (Phase 2)
 *
 * Handlers are the logic. Each entry action performs its effects
 * (send, arm timer, face bookkeeping, free) then returns 0.
 * Callers: decode wire → pick event → sm_run(&surf->sm, ev).
 */

#include "surface_sm.h"
#include "teardown.h"
#include "replace.h"
#include "crash.h"
#include "../session/session.h"
#include "../spawn.h"
#include "../peer.h"
#include "../internal.h"
#include "../../log.h"
#include <time.h>
#include <string.h>
#include <stdlib.h>

/* --- names (logs: SM: STATE + EVENT → NEXT) --- */

const char *surface_state_names[] = {
	[SURFACE_INIT]          = "INIT",
	[SURFACE_WAITING_FACE]  = "WAITING_FACE",
	[SURFACE_WAITING_READY] = "WAITING_READY",
	[SURFACE_RUNNING]       = "RUNNING",
	[SURFACE_CLOSING]       = "CLOSING",
	[SURFACE_REOPEN_PROMPT] = "REOPEN_PROMPT",
	[SURFACE_REPLACING]     = "REPLACING",
	[SURFACE_DEAD]          = "DEAD",
};

const char *surface_event_names[] = {
	[SURFACE_EV_REGISTER]        = "REGISTER",
	[SURFACE_EV_FACE_REUSE]      = "FACE_REUSE",
	[SURFACE_EV_FACE_HELLO]      = "FACE_HELLO",
	[SURFACE_EV_FACE_READY]      = "FACE_READY",
	[SURFACE_EV_FACE_CLOSE]      = "FACE_CLOSE",
	[SURFACE_EV_APP_QUIT]        = "APP_QUIT",
	[SURFACE_EV_APP_REGISTER]    = "APP_REGISTER",
	[SURFACE_EV_TIMEOUT]         = "TIMEOUT",
	[SURFACE_EV_FACE_DISCONNECT] = "FACE_DISCONNECT",
	[SURFACE_EV_REOPEN_REQUEST]  = "REOPEN_REQUEST",
	[SURFACE_EV_REOPEN_OK]       = "REOPEN_OK",
	[SURFACE_EV_FORCE_CLOSE]     = "FORCE_CLOSE",
	[SURFACE_EV_REPLACE]         = "REPLACE",
};

/* --- helpers --- */

static facaded_t *surf_m(facade_surface_t *surf)
{
	return surf->session ? surf->session->m : NULL;
}

/* --- entry actions --- */

/* INIT + REGISTER: app wants a window; spawn the face if needed.
 * Face is not up yet — wait for FACE_HELLO. */
static int on_register(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return -1;

	/* N2 remote face (role=1): no local spawn — tree already sent / sending
	 * via resolve_and_send_surface → peer. Wait for peer FACE_READY. */
	if (surf->session->peer_role == 1) {
		log_debug("SM-ENTER: REGISTER session %u surface %u → peer face",
		          surf->session->id, surf->id);
		facade_face_t *f = (surf->face_idx < m->face_count)
		                   ? &m->faces[surf->face_idx] : NULL;
		if (!f) {
			log_error("SM: peer face missing stub, surface %u", surf->id);
			msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
			msg_append_str(&err, "peer face not ready");
			msg_send(m->bind_srv, surf->session->app_handle, &err);
			surface_free(surf);
			return -1;
		}
		return resolve_and_send_surface(m, surf, f);
	}

	log_debug("SM-ENTER: REGISTER session %u surface %u → spawn face '%s'",
	          surf->session->id, surf->id,
	          surf->face_type ? surf->face_type : "?");

	if (facade_spawn_face(m, surf->session, surf) < 0) {
		log_error("SM: REGISTER spawn face failed, surface %u", surf->id);
		msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
		msg_append_str(&err, "failed to spawn face");
		msg_send(m->bind_srv, surf->session->app_handle, &err);
		surface_free(surf);
		return -1;
	}
	return 0;
}

/* INIT + FACE_REUSE: face process already up — send tree now.
 * Replaces the old sm_set_state(WAITING_READY) shortcut. */
static int on_face_reuse(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	facaded_t *m = surf_m(surf);
	if (!m) return -1;

	facade_face_t *f = face_find(m, surf->face_type);
	if (!f) {
		log_error("SM: FACE_REUSE face '%s' vanished, surface %u",
		          surf->face_type ? surf->face_type : "?", surf->id);
		surface_free(surf);
		return -1;
	}

	surf->face_idx = (uint32_t)(f - m->faces);
	surf->face_handle = f->face_handle;
	f->ref_count++;
	f->kill_deadline = 0;

	log_info("SM: FACE_REUSE session %u surface %u face='%s' ref_count=%u",
	         surf->session ? surf->session->id : 0, surf->id,
	         f->face_type ? f->face_type : "?", f->ref_count);

	return resolve_and_send_surface(m, surf, f);
}

/* WAITING_FACE + FACE_HELLO: face process attached. Tree send stays with
 * the face_handlers startup path (not teardown). */
static int on_face_hello(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	log_debug("SM-ENTER: FACE_HELLO surface %u face_handle=%d",
	          surf->id, surf->face_handle);
	return 0;
}

/* WAITING_READY / REPLACING + FACE_READY: app may talk to the face. */
static int on_face_ready(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return -1;

	/* Cutover complete (Phase 5). */
	if (surf->sm.previous == SURFACE_REPLACING) {
		lifecycle_effects_finish_replace(surf);
		return 0;
	}

	/* N2 role=2: local face ready for a remote app — notify peer, no OK_SURFACE. */
	if (surf->session->peer_role == 2) {
		log_info("SM: FACE_READY s%u/%u → peer (remote app)",
		         surf->session->id, surf->id);
		peer_notify_face_ready(m, surf->session, (uint8_t)surf->id);
		return 0;
	}

	if (surf->face_idx >= m->face_count) return -1;
	facade_face_t *f = &m->faces[surf->face_idx];
	if (!f->face_uri) return -1;

	int swapping = surf->switch_face_type != NULL;
	uint8_t reason = REASON_NONE;
	if (swapping) {
		log_info("SM: FACE_READY surface %u swap to '%s' uri='%s'",
		         surf->id, surf->switch_face_type, f->face_uri);
		free(surf->switch_face_type);
		surf->switch_face_type = NULL;
		reason = REASON_FACE_SWAP;
	}

	msg_buf_t msg = msg_begin(CMD_OK_SURFACE,
	                           (uint16_t)(surf->session ? surf->session->id : 0),
	                           (uint8_t)surf->id);
	msg_append_str(&msg, f->face_uri);
	msg_append_u8(&msg, reason);
	/* Mis-route probe: which session/surface/handle gets the OK? */
	log_info("SM: OK_SURFACE s%u/%u uri='%s' → app_handle=%d app='%s' reason=%s",
	         surf->session ? surf->session->id : 0, surf->id,
	         f->face_uri ? f->face_uri : "?",
	         surf->session->app_handle,
	         surf->session->app_name ? surf->session->app_name : "?",
	         reason_name(reason));
	return msg_send(m->bind_srv, surf->session->app_handle, &msg);
}

/* RUNNING + REPLACE: hot-reload or face-swap (Phase 5). */
static int on_replace(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	log_info("SM: REPLACE surface %u reason=%s target='%s'",
	         surf->id, reason_name(surf->replace_reason),
	         surf->switch_face_type ? surf->switch_face_type
	                                : (surf->face_type ? surf->face_type : "?"));
	lifecycle_effects_begin_replace(surf);
	return 0;
}

/* RUNNING + FACE_DISCONNECT: face process died. crash.c has already set
 * replace_reason=FACE_RESTARTED and cleared the face handle. Respawn via
 * the REPLACING cutover (do not use switch_face_type — that is swap-only). */
static int on_face_crash(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	log_info("SM: FACE_CRASH surface %u — REPLACING (FACE_RESTARTED)",
	         surf->id);
	lifecycle_effects_begin_replace(surf);
	return 0;
}

/* RUNNING + FACE_CLOSE: user dismissed a window. Arm grace, tell the app. */
static int on_face_close(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return -1;

	lifecycle_effects_begin_close(surf);
	return 0;
}

/* Death entry: finish the surface (face msg, release, free).
 * Used from APP_QUIT, TIMEOUT, FACE_DISCONNECT toward DEAD, and
 * error paths that abandon a half-built surface. */
static int on_die(void *ctx, uint8_t event)
{
	facade_surface_t *surf = ctx;
	teardown_cause_t cause = TEARDOWN_APP_QUIT;

	switch (event) {
	case SURFACE_EV_TIMEOUT:         cause = TEARDOWN_TIMEOUT; break;
	case SURFACE_EV_FACE_DISCONNECT: cause = TEARDOWN_APP_DISCONNECT; break;
	default:                         cause = TEARDOWN_APP_QUIT; break;
	}

	lifecycle_effects_die(surf, cause);
	return 0;
}

/* CLOSING + APP_REGISTER: old slot dies; a fresh REGISTER owns the new
 * surface. (Documented hazard; Phase 4 reopen path replaces this.) */
static int on_closing_reregister(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	log_warn("SM: APP_REGISTER while CLOSING surface %u — dying this slot; "
	         "new surface comes from a fresh REGISTER", surf->id);
	lifecycle_effects_die(surf, TEARDOWN_APP_CLOSE);
	return 0;
}

/* CLOSING + REOPEN_REQUEST: app countermands with Because text.
 * Show the Reopen Prompt on the viewer; do not rebuild the surface. */
static int on_reopen_request(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	lifecycle_effects_prompt_reopen(surf);
	return 0;
}

/* REOPEN_PROMPT + REOPEN_OK: user accepted — window stays (already unhidden).
 * No NEW_SURFACE (confirmed: no rebuild on reopen). */
static int on_reopen_ok(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	surf->close_deadline = 0;
	surf->close_reason = REASON_NONE;
	log_info("SM: REOPEN_OK surface %u → RUNNING (same tree, no rebuild)",
	         surf->id);
	return 0;
}

/* REOPEN_PROMPT + FORCE_CLOSE: user overrode the app; destroy now. */
static int on_force_close(void *ctx, uint8_t event)
{
	(void)event;
	facade_surface_t *surf = ctx;
	surf->close_reason = REASON_USER_FORCE_CLOSED;
	lifecycle_effects_die(surf, TEARDOWN_APP_CLOSE);
	return 0;
}

/* --- table --- */

const sm_transition_t surface_sm_table[8][SURFACE_EV_COUNT] = {
	[SURFACE_INIT] = {
		[SURFACE_EV_REGISTER]   = { on_register,    SURFACE_WAITING_FACE },
		[SURFACE_EV_FACE_REUSE] = { on_face_reuse,  SURFACE_WAITING_READY },
		[SURFACE_EV_APP_QUIT]   = { on_die,         SURFACE_DEAD },
	},
	[SURFACE_WAITING_FACE] = {
		[SURFACE_EV_FACE_HELLO]      = { on_face_hello,   SURFACE_WAITING_READY },
		[SURFACE_EV_FACE_DISCONNECT] = { on_die,          SURFACE_DEAD },
		[SURFACE_EV_APP_QUIT]        = { on_die,          SURFACE_DEAD },
	},
	[SURFACE_WAITING_READY] = {
		[SURFACE_EV_FACE_READY]      = { on_face_ready,   SURFACE_RUNNING },
		[SURFACE_EV_FACE_DISCONNECT] = { on_die,          SURFACE_DEAD },
		[SURFACE_EV_APP_QUIT]        = { on_die,          SURFACE_DEAD },
	},
	[SURFACE_RUNNING] = {
		[SURFACE_EV_FACE_CLOSE]      = { on_face_close,   SURFACE_CLOSING },
		[SURFACE_EV_APP_QUIT]        = { on_die,          SURFACE_DEAD },
		[SURFACE_EV_FACE_DISCONNECT] = { on_face_crash,   SURFACE_REPLACING },
		[SURFACE_EV_REPLACE]         = { on_replace,      SURFACE_REPLACING },
	},
	[SURFACE_CLOSING] = {
		[SURFACE_EV_APP_QUIT]        = { on_die,               SURFACE_DEAD },
		[SURFACE_EV_APP_REGISTER]    = { on_closing_reregister, SURFACE_DEAD },
		[SURFACE_EV_TIMEOUT]         = { on_die,               SURFACE_DEAD },
		[SURFACE_EV_FACE_DISCONNECT] = { on_die,               SURFACE_DEAD },
		[SURFACE_EV_REOPEN_REQUEST]  = { on_reopen_request,    SURFACE_REOPEN_PROMPT },
	},
	[SURFACE_REOPEN_PROMPT] = {
		[SURFACE_EV_REOPEN_OK]       = { on_reopen_ok,   SURFACE_RUNNING },
		[SURFACE_EV_FORCE_CLOSE]     = { on_force_close, SURFACE_DEAD },
		[SURFACE_EV_TIMEOUT]         = { on_die,         SURFACE_DEAD },
		[SURFACE_EV_APP_QUIT]        = { on_die,         SURFACE_DEAD },
		[SURFACE_EV_FACE_DISCONNECT] = { on_die,         SURFACE_DEAD },
	},
	[SURFACE_REPLACING] = {
		[SURFACE_EV_FACE_HELLO]      = { on_face_hello,   SURFACE_REPLACING },
		[SURFACE_EV_FACE_READY]      = { on_face_ready,   SURFACE_RUNNING },
		[SURFACE_EV_APP_QUIT]        = { on_die,          SURFACE_DEAD },
		[SURFACE_EV_FACE_DISCONNECT] = { on_die,          SURFACE_DEAD },
		[SURFACE_EV_TIMEOUT]         = { on_die,          SURFACE_DEAD },
		[SURFACE_EV_REPLACE]         = { on_replace,      SURFACE_REPLACING },
	},
};
