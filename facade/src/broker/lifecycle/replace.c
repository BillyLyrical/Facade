/* replace.c — hot-reload / face-swap cutover (Phase 5) */

#include "replace.h"
#include "teardown.h"
#include "surface_sm.h"
#include "../session/session.h"
#include "../spawn.h"
#include "../internal.h"
#include "../../log.h"
#include "../../var_debug.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static facaded_t *surf_m(facade_surface_t *surf)
{
	return surf->session ? surf->session->m : NULL;
}

static void face_send_hide(facaded_t *m, facade_face_t *f,
                           uint16_t session_id, uint32_t surface_id,
                           uint8_t reason)
{
	if (!f || f->face_handle < 0) return;
	msg_buf_t msg = msg_begin(CMD_HIDE_SURFACE, session_id, (uint8_t)surface_id);
	msg_append_u8(&msg, reason);
	msg_send(m->face_srv, f->face_handle, &msg);
	log_info("REPLACE: HIDE_SURFACE s%u/%u reason=%s → face pid=%d",
	         session_id, surface_id, reason_name(reason), f->face_pid);
}

static void face_send_destroy(facaded_t *m, facade_face_t *f,
                              uint16_t session_id, uint32_t surface_id,
                              uint8_t reason)
{
	if (!f || f->face_handle < 0) return;
	msg_buf_t msg = msg_begin(CMD_SURFACE_GONE, session_id, (uint8_t)surface_id);
	msg_append_u8(&msg, reason);
	msg_send(m->face_srv, f->face_handle, &msg);
	log_info("REPLACE: SURFACE_GONE s%u/%u reason=%s → face pid=%d",
	         session_id, surface_id, reason_name(reason), f->face_pid);
}

void lifecycle_effects_begin_replace(facade_surface_t *surf)
{
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return;

	uint8_t reason = surf->replace_reason;
	if (reason == REASON_NONE) reason = REASON_HOT_RELOAD;
	vd("BRK replace_begin s%u/%u target='%s' old_face=%d reason=%u",
	   surf->session->id, surf->id,
	   surf->switch_face_type ? surf->switch_face_type : surf->face_type,
	   (int)surf->face_idx, reason);

	/* Hide the current viewer surface immediately (no user dialog). */
	facade_face_t *old = NULL;
	if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count)
		old = &m->faces[surf->face_idx];
	uint16_t session_id = surf->session->id;
	face_send_hide(m, old, session_id, surf->id, reason);
	/* Observers see the same hide; tree re-emits when new seat builds. */
	surface_observer_notify(m, surf, CMD_HIDE_SURFACE, reason);
	surf->replace_old_face_idx = surf->face_idx;

	/* External attach (option B TAKE): hide only — caller FACE_HELLOs.
	 * No spawn, no live-face attach. Same REPLACE SM path as swap. */
	if (surf->external_pending) {
		log_info("REPLACE: external attach armed s%u/%u handle=%d target='%s'",
		         session_id, surf->id, surf->external_handle,
		         surf->switch_face_type ? surf->switch_face_type : "?");
		return;
	}

	/* Target face: same unless switch_face_type names another. */
	const char *target = surf->switch_face_type ? surf->switch_face_type
	                                            : surf->face_type;
	if (!target) target = m->default_face;

	/* One process per face type while it has users (ref_count > 0).
	 * face_find skips idle+kill_pending leftovers — never resurrect a
	 * torn-down face session; spawn a fresh process instead. */
	facade_face_t *f = face_find(m, target);
	if (!f) {
		char *old_type = surf->face_type;
		surf->face_type = strdup(target ? target : "default");
		log_info("REPLACE: spawning face '%s' for surface %u",
		         surf->face_type, surf->id);
		vd("BRK spawn_face '%s' s%u/%u", surf->face_type, session_id,
		   surf->id);
		if (facade_spawn_face(m, surf->session, surf) < 0) {
			log_error("REPLACE: spawn failed for surface %u — staying on old face",
			          surf->id);
			free(surf->face_type);
			surf->face_type = old_type;
			/* SM already committed REPLACING; put the old face back so the
			 * surface is not stuck (later SWITCH only targets RUNNING). */
			surf->face_idx = surf->replace_old_face_idx;
			if (old) {
				surf->face_handle = old->face_handle;
				face_send_hide(m, old, session_id, surf->id, REASON_NONE);
				resolve_and_send_surface(m, surf, old);
			}
			return;
		}
		free(old_type);
	} else {
		/* Live face already serving this type — attach a new session. */
		surf->face_idx = (uint32_t)(f - m->faces);
		surf->face_handle = f->face_handle;
		if (f != old) {
			f->ref_count++;
			f->kill_deadline = 0;
			free(surf->face_type);
			surf->face_type = strdup(target);
		}
		log_info("REPLACE: attach live face '%s' pid=%d surface %u",
		         target, f->face_pid, surf->id);
		vd("BRK attach_live face='%s' pid=%d s%u/%u", target, f->face_pid,
		   session_id, surf->id);
		/* Same-face HOT_RELOAD (language flip, SET_I18N): SURFACE_GONE
		 * retires the live pair so NEW_SURFACE re-allocs and the face
		 * rebuilds from the fresh tree. Without this, surface_alloc
		 * rejects the re-emit and the old tree sticks. */
		if (f == old)
			face_send_destroy(m, f, session_id, surf->id, reason);
		resolve_and_send_surface(m, surf, f);
		/* Attach-live: face is already READY — it will not re-send
		 * FACE_READY. Without this, SM stays REPLACING and the next
		 * reload (CMD_RELOAD_BLUEPRINT / CMD_SET_I18N) is rejected
		 * (not RUNNING). Nested sm_run completes cutover → RUNNING. */
		sm_run(&surf->sm, SURFACE_EV_FACE_READY);
	}
}

void lifecycle_effects_finish_replace(facade_surface_t *surf)
{
	facaded_t *m = surf_m(surf);
	if (!m || !surf->session) return;

	uint8_t reason = surf->replace_reason ? surf->replace_reason
	                                      : REASON_HOT_RELOAD;
	facade_face_t *f = NULL;
	if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count)
		f = &m->faces[surf->face_idx];

	/* Destroy the old hidden surface if we moved to a different face. */
	if (surf->replace_old_face_idx != UINT32_MAX &&
	    surf->replace_old_face_idx < m->face_count &&
	    surf->replace_old_face_idx != surf->face_idx) {
		facade_face_t *old = &m->faces[surf->replace_old_face_idx];
		face_send_destroy(m, old, surf->session->id, surf->id, reason);
		if (old->ref_count > 0) old->ref_count--;
		if (old->ref_count == 0 && old->face_pid > 0) {
			int secs = (m->face_kill_ms > 0)
			               ? m->face_kill_ms / 1000 : 20;
			old->kill_deadline = time(NULL) + secs;
			log_info("REPLACE: old face pid=%d idle, kill_deadline +%ds",
			         old->face_pid, secs);
		}
	}
	surf->replace_old_face_idx = UINT32_MAX;

	/* App: switch direct IPC if URI changed; reason explains why. */
	if (f && f->face_uri) {
		msg_buf_t msg = msg_begin(CMD_OK_SURFACE,
		                           (uint16_t)(surf->session ? surf->session->id : 0),
		                           (uint8_t)surf->id);
		msg_append_str(&msg, f->face_uri);
		msg_append_u8(&msg, reason);
		int rc = msg_send(m->bind_srv, surf->session->app_handle, &msg);
		log_info("REPLACE: OK_SURFACE surface %u uri='%s' reason=%s app_handle=%d rc=%d",
		         surf->id, f->face_uri, reason_name(reason),
		         surf->session->app_handle, rc);
		vd("BRK ok_surface s%u/%u uri='%s' reason=%u",
		   surf->session ? surf->session->id : 0, surf->id, f->face_uri,
		   reason);
	}

	surf->replace_reason = REASON_NONE;
	free(surf->switch_face_type);
	surf->switch_face_type = NULL;
}
