/* face_handlers.c */
/* FACE protocol: FACE_HELLO, FACE_READY, FACE_DISCONNECT,
 * attach API (FACE_SESSIONS / FACE_ATTACH / FACE_RELEASE). */

#include "session.h"
#include "../lifecycle/crash.h"
#include "../lifecycle/teardown.h"
#include "../lifecycle/replace.h"
#include "../internal.h"
#include "../spawn.h"
#include "../peer.h"
#include "../../com/ipc_server.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>

/* Pending TAKE: client must FACE_HELLO within this window or the arm
 * falls back to normal REPLACE spawn of the current face_type. */
#define FACE_ATTACH_HELLO_TIMEOUT_SEC 10

/* --- A7 auth plug (mux.md) ---
 *
 * Consulted ONLY at FACE_ATTACH and WHEEL_TAKE entry — never inside the
 * grant/REPLACE paths. Identity is real (SO_PEERCRED); the *policy* is
 * B1/B2 UNRATIFIED. Default is local trust: anyone who could open the
 * FACE UDS is allowed. Hosts tighten this via ops.face_action_allowed.
 *
 * Keep the call sites at the two entries. When B1/B2 is ratified, replace
 * the hook body (or the default here) — do not scatter checks into the
 * surface state machine. */
static int face_auth_action(facaded_t *m, int handle, const char *action,
                            uint32_t session_id, uint8_t surface_id)
{
	int pid = 0, uid = 0, gid = 0;
	ipc_server_get_peer_cred(m->face_srv, handle, &pid, &uid, &gid);

	/* Missing hook = allow (local trust). Unlike admin_allowed (deny):
	 * attach was never gated and a silent default-deny would lock out
	 * every existing face. */
	int allow = 1;
	if (m->ops.face_action_allowed)
		allow = m->ops.face_action_allowed(m->ops.ud, action,
		                                   pid, uid, gid,
		                                   session_id, surface_id);

	log_info("FACE_AUTH: %s handle=%d pid=%d uid=%d gid=%d s%u/%u → %s",
	         action, handle, pid, uid, gid, session_id, surface_id,
	         allow ? "allow" : "deny");
	return allow;
}

/* --- helpers --- */

static void wheel_drop_handle(facaded_t *m, int handle);

static void face_attach_reply(facaded_t *m, int handle, uint8_t cmd,
                              uint8_t status, uint8_t surface_id,
                              uint32_t session_id)
{
	msg_buf_t reply = msg_begin(cmd, (uint16_t)session_id, surface_id);
	msg_append_u8(&reply, status);
	msg_append_u8(&reply, surface_id);
	msg_append_u32(&reply, session_id);
	msg_send(m->face_srv, handle, &reply);
}

/* Resolve request surface: payload u8, 0 = first live surface of session. */
static facade_surface_t *attach_resolve_surface(facade_session_t *s,
                                                uint8_t surface_id)
{
	if (!s || !s->surfaces) return NULL;
	if (surface_id != 0) {
		facade_surface_t *by_id = surface_find_by_session(s, surface_id);
		return by_id;
	}
	/* 0 = first / only live surface (prefer RUNNING). */
	facade_surface_t *fallback = NULL;
	for (uint32_t i = 0; i < s->surface_count; i++) {
		facade_surface_t *surf = &s->surfaces[i];
		uint8_t st = sm_state(&surf->sm);
		if (st == SURFACE_DEAD) continue;
		if (st == SURFACE_RUNNING) return surf;
		if (!fallback) fallback = surf;
	}
	return fallback;
}

/* Cancel a still-pending FACE_ATTACH(TAKE): the seat never transferred
 * (no FACE_HELLO). Restore the face that was live before TAKE and clear
 * all external-attach state so the caller can re-fire REPLACE to spawn it. */
static void attach_cancel_pending(facade_surface_t *surf)
{
	/* face_type still names the cancelled caller (FACE_ATTACH overwrote it)
	 * and switch_face_type is the cancelled swap target. Restore both so the
	 * REPLACE respawn target is the previous live face, not facade-ctl. */
	free(surf->switch_face_type);
	surf->switch_face_type = NULL;
	if (surf->prev_face_type && surf->prev_face_type[0]) {
		free(surf->face_type);
		surf->face_type = strdup(surf->prev_face_type);
	}
	free(surf->prev_face_type);
	surf->prev_face_type = NULL;

	surf->external_handle = -1;
	surf->external_pending = 0;
	surf->attach_deadline = 0;
}

static void attach_drop_external(facade_surface_t *surf, int handle)
{
	if (surf->external_handle != handle) return;

	int was_pending = surf->external_pending;
	uint8_t st = sm_state(&surf->sm);
	log_info("ATTACH: external handle %d dropped s%u/%u pending=%d state=%u",
	         handle,
	         surf->session ? surf->session->id : 0, surf->id,
	         was_pending, st);

	if (was_pending) {
		/* Arm never completed — restore prev face and spawn it. */
		attach_cancel_pending(surf);
		if (st == SURFACE_REPLACING) {
			surf->replace_reason = REASON_FACE_RESTARTED;
			sm_run(&surf->sm, SURFACE_EV_REPLACE);
		}
		return;
	}

	/* Post-hello TAKE drop: the taker is gone. A dead taker has no
	 * session to resume — restore prev_face_type so the human gets
	 * their face back (crash recovery then spawns that, not facade-ctl).
	 * A new agent re-TAKEs, which REPLACEs again. Only FACE_RELEASE
	 * is a clean hand-back; this is crash recovery of a stolen seat. */
	log_info("ATTACH: seat drop s%u/%u — restoring '%s'",
	         surf->session ? surf->session->id : 0, surf->id,
	         surf->prev_face_type ? surf->prev_face_type : "?");
	attach_cancel_pending(surf);
}

/* --- FACE disconnect handler (FACE crash + recovery) --- */

int facaded_handle_face_disconnect(facaded_t *m, int handle) {
	if (!m) return -1;

	/* Clear external attach + multi-viewer observe bookkeeping first. */
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++)
			attach_drop_external(&s->surfaces[j], handle);
	}
	surface_observers_drop_handle(m, handle);
	wheel_drop_handle(m, handle);

	facade_face_t *f = NULL;
	for (uint32_t i = 0; i < m->face_count; i++) {
		if (m->faces[i].face_handle == handle) {
			f = &m->faces[i];
			break;
		}
	}

	if (!f) {
		log_warn("DISCONNECT: unknown FACE handle %d", handle);
		return 0;
	}

	log_info("FACE_DISCONNECT: face='%s' pid=%d (exit or disconnect)",
	         f->face_type, f->face_pid);

	char *crash_face_type = f->face_type ? strdup(f->face_type) : NULL;
	uint32_t crash_face_idx = (uint32_t)(f - m->faces);

	/* Clear the dead face entry BEFORE respawning.
	 * spawn.c:face_find() must NOT find this stale entry,
	 * or it gets reused then immediately zeroed — killing
	 * the new face_pid and causing an infinite respawn loop. */
	/* Tidy-up is facaded's: unlink even if the face died hard. */
	facade_sock_unlink(f->face_uri);
	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));

	/* Phase 6: recovery lives in lifecycle/crash.c (REASON_FACE_RESTARTED). */
	lifecycle_face_crash_recover(m, crash_face_idx, crash_face_type);
	free(crash_face_type);

	return 0;
}

/* --- FACE_HELLO handler --- */

int facaded_handle_face_hello(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;

	if (off + 4 > len) return -1;
	uint32_t session_id = unpack_u32(payload + off);
	off += 4;

	const char *uri = read_str(payload, len, &off);
	if (!uri) {
		log_warn("FACE_HELLO: missing URI for session %u", session_id);
		return -1;
	}

	facade_session_t *s = session_find(m, session_id);
	if (!s) {
		log_warn("FACE_HELLO: unknown session %u", session_id);
		free((char *)uri);
		return -1;
	}

	/* Find the surface waiting for this face (startup or replace spawn) */
	facade_surface_t *surf = NULL;
	for (uint32_t i = 0; i < s->surface_count; i++) {
		uint8_t st = sm_state(&s->surfaces[i].sm);
		if (st == SURFACE_WAITING_FACE || st == SURFACE_REPLACING) {
			surf = &s->surfaces[i];
			break;
		}
	}

	if (!surf) {
		log_warn("FACE_HELLO: no surface waiting for session %u", session_id);
		free((char *)uri);
		return -1;
	}

	/* External TAKE armed for a different client — reject this hello. */
	if (surf->external_handle >= 0 && surf->external_handle != handle) {
		log_warn("FACE_HELLO: s%u/%u reserved for external handle %d, got %d",
		         session_id, surf->id, surf->external_handle, handle);
		free((char *)uri);
		return -1;
	}

	surf->face_handle = handle;
	if (surf->external_pending && surf->external_handle == handle) {
		surf->external_pending = 0;
		surf->attach_deadline = 0;
		log_info("FACE_HELLO: external attach completed s%u/%u handle=%d",
		         session_id, surf->id, handle);
	}
	sm_run(&surf->sm, SURFACE_EV_FACE_HELLO);

	const char *face_type = surf->face_type ? surf->face_type : m->default_face;
	facade_face_t *f = face_find(m, face_type);
	if (!f) {
		f = face_alloc(m);
		if (!f) {
			log_error("FACE_HELLO: face_alloc failed for session %u", session_id);
			free((char *)uri);
			return -1;
		}
		f->face_type = strdup(face_type ? face_type : "default");
	}
	f->face_handle = handle;
	free(f->face_uri);
	f->face_uri = strdup(uri);
	f->ref_count++;

	if (off + 1 <= len) {
		f->style_dialect_count = payload[off++];
		if (f->style_dialect_count > 4) f->style_dialect_count = 4;
		for (uint8_t i = 0; i < f->style_dialect_count && off < len; i++)
			f->style_dialects[i] = payload[off++];
		log_debug("FACE_HELLO: session %u surface %u face dialects [%d,%d,%d,%d] count=%d",
		          s->id, surf->id, f->style_dialects[0], f->style_dialects[1],
		          f->style_dialects[2], f->style_dialects[3], f->style_dialect_count);
	}

	/* Optional trailing PSK (QUIC face path only). Local UDS FACE_HELLO
	 * ends after dialects — faces never append PSK — so require payload
	 * remaining or a broker with quic_psk would reject every local face. */
	if (m->config && m->config->quic_psk && m->config->quic_psk[0] && off < len) {
		const char *client_psk = read_str(payload, len, &off);
		if (!client_psk || strcmp(client_psk, m->config->quic_psk) != 0) {
			log_warn("FACE_HELLO: session %u PSK auth failed", s->id);
			free((char *)client_psk);
			free((char *)uri);
			free(f->face_type);
			free(f->face_uri);
			memset(f, 0, sizeof(*f));
			surface_free(surf);
			return -1;
		}
		free((char *)client_psk);
		log_debug("FACE_HELLO: session %u PSK auth OK", s->id);
	}

	surf->face_idx = (uint32_t)(f - m->faces);

	log_info("FACE_HELLO: session %u surface %u face='%s' uri='%s' pid=%d",
	         s->id, surf->id, f->face_type, uri, f->face_pid);

	/* N2 role=2: open proxy to face's app channel so FACE_VAR can cross. */
	if (s->peer_role == 2)
		peer_proxy_connect(m, s, uri);

	/* N2 role=2: deliver stashed peer NEW_SURFACE instead of local resolve. */
	if (s->peer_role == 2 && surf->peer_tree && surf->peer_tree_len) {
		int rc = ipc_server_send(m->face_srv, handle,
		    surf->peer_tree, surf->peer_tree_len);
		log_info("FACE_HELLO: delivered peer tree %u bytes rc=%d",
		         surf->peer_tree_len, rc);
		free(surf->peer_tree);
		surf->peer_tree = NULL;
		surf->peer_tree_len = 0;
		free((char *)uri);
		return rc;
	}

	free((char *)uri);

	int rc = resolve_and_send_surface(m, surf, f);

	/* Topology: one window = one surface. Multi-window REGISTER parks
	 * siblings in WAITING_FACE on this same face entry — ship each tree
	 * now that FACE_HELLO has the handle. */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		facade_surface_t *o = &s->surfaces[i];
		if (o == surf) continue;
		uint8_t st = sm_state(&o->sm);
		if (st != SURFACE_WAITING_FACE && st != SURFACE_REPLACING)
			continue;
		if (o->face_handle >= 0 && o->face_handle != handle)
			continue;
		o->face_handle = handle;
		o->face_idx = (uint32_t)(f - m->faces);
		f->ref_count++;
		sm_run(&o->sm, SURFACE_EV_FACE_HELLO);
		int r2 = resolve_and_send_surface(m, o, f);
		if (r2 != 0) rc = r2;
		log_info("FACE_HELLO: sibling surface %u tree sent rc=%d", o->id, r2);
	}
	return rc;
}

/* --- FACE_READY handler --- */
/* Entry action sends OK_SURFACE / finishes REPLACING (lifecycle/surface_sm.c). */

int facaded_handle_face_ready(facaded_t *m, int handle,
                              uint32_t session_id, uint32_t surface_id) {
	/* Topology A: window is (session, surface) — never a global id. */
	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf) {
		log_warn("FACE_READY: no surface s%u/%u", session_id, surface_id);
		return -1;
	}

	/* Only the seat (live face or pending external TAKE) may complete
	 * READY. Observers receive trees but never own the cutover. */
	if (!surface_handle_is_seat(surf, handle)) {
		log_debug("FACE_READY: ignore non-seat handle=%d s%u/%u ext=%d",
		          handle, session_id, surface_id, surf->external_handle);
		return 0;
	}

	if (sm_state(&surf->sm) != SURFACE_WAITING_READY &&
	    sm_state(&surf->sm) != SURFACE_REPLACING) {
		log_warn("FACE_READY: s%u/%u not waiting (state=%d)",
		         session_id, surface_id, sm_state(&surf->sm));
		return -1;
	}

	return sm_run(&surf->sm, SURFACE_EV_FACE_READY);
}

/* --- FACE CLOSE handler --- */
/* CLOSING entry action arms grace and sends CMD_SURFACE_CLOSED. */

int facaded_handle_face_close(facaded_t *m, int handle,
                               uint32_t session_id, uint16_t surface_id,
                               uint8_t reason) {
	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf) {
		log_warn("FACE_CLOSE: no surface s%u/%u", session_id, surface_id);
		return 0;
	}

	/* Same seat rule as FACE_READY: observers see trees/lifecycle,
	 * they never close the window. */
	if (!surface_handle_is_seat(surf, handle)) {
		log_debug("FACE_CLOSE: ignore non-seat handle=%d s%u/%u",
		          handle, session_id, surface_id);
		return 0;
	}

	log_info("FACE_CLOSE: surface %u close requested reason=%s",
	         surface_id, reason_name(reason));
	surf->close_reason = reason;
	return sm_run(&surf->sm, SURFACE_EV_FACE_CLOSE);
}

/* --- FACE_SESSIONS (option B discover) --- */

int facaded_handle_face_sessions(facaded_t *m, int handle) {
	if (!m) return -1;

	msg_buf_t reply = msg_begin(CMD_FACE_SESSIONS, 0, 0);
	msg_append_u8(&reply, FACE_ATTACH_OK);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	uint16_t count = 0;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		if (s->app_handle == 0) continue;

		msg_append_u32(&reply, s->id);
		msg_append_str(&reply, s->app_name ? s->app_name : "");
		msg_append_str(&reply, s->app_identity ? s->app_identity : "");
		msg_append_u8(&reply, (uint8_t)s->surface_count);

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			uint8_t st = sm_state(&surf->sm);
			msg_append_u8(&reply, (uint8_t)surf->id);
			msg_append_str(&reply, surf->face_type ? surf->face_type : "");
			msg_append_u8(&reply, st);
			msg_append_u8(&reply, st != SURFACE_DEAD ? 1 : 0);
			/* Declared title + blueprint name (one-shot from REGISTER).
			 * Face lib and broker are rebuilt together — keep in sync
			 * with face_parse_attach_reply. */
			msg_append_str(&reply, surf->title ? surf->title : "");
			msg_append_str(&reply, surf->bp_name ? surf->bp_name : "");
		}
		count++;
	}

	*(uint16_t *)(reply.data + count_pos) = count;
	log_info("FACE_SESSIONS: %u sessions → handle %d", count, handle);
	return msg_send(m->face_srv, handle, &reply);
}

/* --- FACE_ATTACH (option B take / given / observe) --- */

int facaded_handle_face_attach(facaded_t *m, int handle,
                               uint16_t header_session, uint8_t header_surface,
                               const uint8_t *payload, uint16_t len) {
	if (!m || !payload) return -1;

	uint16_t off = 0;
	if (off + 1 > len) return -1;
	uint8_t mode = payload[off++];

	if (mode != FACE_ATTACH_TAKE && mode != FACE_ATTACH_GIVEN &&
	    mode != FACE_ATTACH_OBSERVE) {
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_DENIED, 0, 0);
		return 0;
	}

	/* Payload: mode, session_id:u32, surface_id:u8, face_type:str
	 * (header session/surface are redundant; payload is authoritative). */
	if (off + 4 > len) return -1;
	uint32_t session_id = unpack_u32(payload + off);
	off += 4;
	if (off + 1 > len) return -1;
	uint8_t surface_id = payload[off++];
	const char *face_type = read_str(payload, len, &off);
	if (!face_type) face_type = "";

	/* Fallback to header when payload omitted session (defensive). */
	if (session_id == 0)
		session_id = header_session;
	if (surface_id == 0 && header_surface != 0)
		surface_id = header_surface;

	/* A7: auth before session lookup — a denied peer must not learn
	 * whether the session exists. */
	const char *action = (mode == FACE_ATTACH_TAKE) ? "take" :
	                     (mode == FACE_ATTACH_GIVEN) ? "given" : "observe";
	if (!face_auth_action(m, handle, action, session_id, surface_id)) {
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_DENIED, 0, session_id);
		free((char *)face_type);
		return 0;
	}

	facade_session_t *s = session_find(m, session_id);
	if (!s) {
		log_warn("FACE_ATTACH: no session %u", session_id);
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_NO_SESSION, 0, session_id);
		free((char *)face_type);
		return 0;
	}

	facade_surface_t *surf = attach_resolve_surface(s, surface_id);
	if (!surf) {
		log_warn("FACE_ATTACH: no surface s%u/%u", session_id, surface_id);
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_NO_SESSION, 0, session_id);
		free((char *)face_type);
		return 0;
	}

	uint8_t st = sm_state(&surf->sm);
	uint8_t granted = (uint8_t)surf->id;

	/* --- OBSERVE: multi-viewer, non-exclusive, no REPLACE --- */
	if (mode == FACE_ATTACH_OBSERVE) {
		if (st == SURFACE_DEAD) {
			face_attach_reply(m, handle, CMD_FACE_ATTACH,
			                  FACE_ATTACH_NO_SESSION, granted, session_id);
			free((char *)face_type);
			return 0;
		}
		/* Already this handle's seat: observe is redundant but ok. */
		if (surf->external_handle == handle) {
			face_attach_reply(m, handle, CMD_FACE_ATTACH,
			                  FACE_ATTACH_OK, granted, session_id);
			free((char *)face_type);
			return 0;
		}
		if (surface_observer_add(surf, handle) != 0) {
			log_info("FACE_ATTACH: OBSERVE full s%u/%u (max %d)",
			         session_id, surf->id,
			         FACADE_SURFACE_MAX_OBSERVERS);
			face_attach_reply(m, handle, CMD_FACE_ATTACH,
			                  FACE_ATTACH_BUSY, granted, session_id);
			free((char *)face_type);
			return 0;
		}

		/* Snapshot tree if one already exists (past WAITING_FACE). */
		facade_face_t *seat = NULL;
		if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count)
			seat = &m->faces[surf->face_idx];
		uint8_t has_tree = (st == SURFACE_WAITING_READY ||
		                    st == SURFACE_RUNNING ||
		                    st == SURFACE_CLOSING ||
		                    st == SURFACE_REOPEN_PROMPT ||
		                    st == SURFACE_REPLACING);
		if (seat && seat->face_handle >= 0 && has_tree)
			surface_send_tree_to(m, surf, seat, handle);

		log_info("FACE_ATTACH: OBSERVE s%u/%u handle=%d observers=%u state=%u",
		         session_id, surf->id, handle, surf->observer_count, st);
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_OK, granted, session_id);
		free((char *)face_type);
		return 0;
	}

	/* Already the seat (pending or running) — idempotent ok. */
	if (surf->external_handle == handle) {
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_OK, granted, session_id);
		free((char *)face_type);
		return 0;
	}

	/* One external seat / one in-flight replace per surface. */
	if (surf->external_handle >= 0 ||
	    (st == SURFACE_REPLACING && surf->external_pending) ||
	    st == SURFACE_WAITING_READY ||
	    st == SURFACE_CLOSING ||
	    st == SURFACE_REOPEN_PROMPT) {
		log_info("FACE_ATTACH: busy s%u/%u state=%u ext=%d",
		         session_id, surf->id, st, surf->external_handle);
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_BUSY, granted, session_id);
		free((char *)face_type);
		return 0;
	}

	if (mode == FACE_ATTACH_GIVEN) {
		/* Pre-armed or already waiting for a face — hello only (no SM
		 * change, no REPLACE, no swap target). Record the seat owner so
		 * FACE_HELLO reserves it for this handle and FACE_RELEASE
		 * recognises it. face_type is already the caller's (the surface
		 * was spawned / pre-armed for this client) — never overwrite it,
		 * never save prev_face_type (nothing is being stolen/hidden). */
		if (st == SURFACE_WAITING_FACE ||
		    st == SURFACE_REPLACING ||
		    surf->external_handle == handle) {
			surf->external_handle = handle;
			face_attach_reply(m, handle, CMD_FACE_ATTACH,
			                  FACE_ATTACH_OK, granted, session_id);
		} else {
			face_attach_reply(m, handle, CMD_FACE_ATTACH,
			                  FACE_ATTACH_DENIED, granted, session_id);
		}
		free((char *)face_type);
		return 0;
	}

	/* TAKE: only from RUNNING (or INIT with no face yet is not allowed —
	 * app must be up). Mid-replace without our arm → busy (above). */
	if (st != SURFACE_RUNNING) {
		log_info("FACE_ATTACH: TAKE denied s%u/%u state=%u (need RUNNING)",
		         session_id, surf->id, st);
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_BUSY, granted, session_id);
		free((char *)face_type);
		return 0;
	}

	if (!face_type[0]) {
		face_attach_reply(m, handle, CMD_FACE_ATTACH,
		                  FACE_ATTACH_DENIED, granted, session_id);
		free((char *)face_type);
		return 0;
	}

	/* Save release target once (do not clobber if already mid-swap). */
	if (!surf->prev_face_type && surf->face_type) {
		surf->prev_face_type = strdup(surf->face_type);
	}

	surf->external_handle = handle;
	surf->external_pending = 1;
	surf->attach_deadline = time(NULL) + FACE_ATTACH_HELLO_TIMEOUT_SEC;

	/* Becoming the seat: drop self from multi-viewer list. */
	surface_observer_remove(surf, handle);

	free(surf->switch_face_type);
	surf->switch_face_type = strdup(face_type);
	free(surf->face_type);
	surf->face_type = strdup(face_type);
	surf->replace_reason = REASON_FACE_SWAP;

	log_info("FACE_ATTACH: TAKE s%u/%u → '%s' prev='%s' handle=%d",
	         session_id, surf->id, face_type,
	         surf->prev_face_type ? surf->prev_face_type : "?", handle);

	/* Arm REPLACE without spawn (external path in replace.c). */
	sm_run(&surf->sm, SURFACE_EV_REPLACE);

	face_attach_reply(m, handle, CMD_FACE_ATTACH,
	                  FACE_ATTACH_OK, granted, session_id);
	free((char *)face_type);
	return 0;
}

/* --- FACE_RELEASE (option B hand-back) --- */

int facaded_handle_face_release(facaded_t *m, int handle,
                                uint16_t header_session, uint8_t header_surface,
                                const uint8_t *payload, uint16_t len) {
	if (!m) return -1;

	uint32_t session_id = header_session;
	uint8_t surface_id = header_surface;
	uint16_t off = 0;

	/* Payload: session_id:u32, surface_id:u8 (optional; header fallback). */
	if (payload && len >= 5) {
		session_id = unpack_u32(payload);
		surface_id = payload[4];
		off = 5;
	}
	(void)off;

	facade_session_t *s = session_find(m, session_id);
	facade_surface_t *surf = s ? attach_resolve_surface(s, surface_id) : NULL;
	if (!surf) {
		face_attach_reply(m, handle, CMD_FACE_RELEASE,
		                  FACE_ATTACH_NO_SESSION, surface_id, session_id);
		return 0;
	}

	/* Observer detach: drop fan-out only — never REPLACE / never touch
	 * external_handle. Seat release continues below. Holding the wheel is
	 * released first (implicit) — the wheel belongs to the attach. */
	if (surf->external_handle != handle &&
	    surface_observer_remove(surf, handle)) {
		if (surf->wheel_handle == handle) {
			surf->wheel_handle = -1;
			log_info("WHEEL: released implicitly s%u/%u", surf->session ?
			         surf->session->id : 0, surf->id);
		}
		log_info("FACE_RELEASE: observer handle=%d s%u/%u observers=%u",
		         handle,
		         surf->session ? surf->session->id : 0, surf->id,
		         surf->observer_count);
		face_attach_reply(m, handle, CMD_FACE_RELEASE,
		                  FACE_ATTACH_OK, (uint8_t)surf->id,
		          surf->session ? surf->session->id : 0);
		return 0;
	}

	/* Only the external seat may release. */
	if (surf->external_handle != handle) {
		log_warn("FACE_RELEASE: handle %d is not seat (ext=%d) s%u/%u",
		         handle, surf->external_handle,
		         surf->session ? surf->session->id : 0, surf->id);
		face_attach_reply(m, handle, CMD_FACE_RELEASE,
		                  FACE_ATTACH_DENIED, (uint8_t)surf->id,
		          surf->session ? surf->session->id : 0);
		return 0;
	}

	uint8_t st = sm_state(&surf->sm);
	if (st == SURFACE_DEAD) {
		face_attach_reply(m, handle, CMD_FACE_RELEASE,
		                  FACE_ATTACH_NO_SESSION, (uint8_t)surf->id,
		          surf->session ? surf->session->id : 0);
		return 0;
	}

	/* Busy only if a *different* replace is somehow in flight without us
	 * owning it — we own the seat, so release always proceeds. */
	const char *target = surf->prev_face_type;
	if (!target || !target[0])
		target = m->default_face;

	log_info("FACE_RELEASE: s%u/%u → spawn '%s' (handle %d, state=%u)",
	         surf->session ? surf->session->id : 0, surf->id,
	         target ? target : "?", handle, st);

	/* Detach external seat BEFORE REPLACE so begin_replace spawns
	 * (external_pending must be 0). Hide/GONE still hit the old face
	 * via face_idx / replace_old_face_idx. */
	surf->external_handle = -1;
	surf->external_pending = 0;
	surf->attach_deadline = 0;

	free(surf->switch_face_type);
	surf->switch_face_type = strdup(target ? target : "default");
	surf->replace_reason = REASON_FACE_SWAP;

	free(surf->prev_face_type);
	surf->prev_face_type = NULL;

	/* Reply first, then arm — client may disconnect after reply.
	 * Order: reply → HIDE/GONE on old seat → app OK_SURFACE(prev). */
	face_attach_reply(m, handle, CMD_FACE_RELEASE,
	                  FACE_ATTACH_OK, (uint8_t)surf->id,
	          surf->session ? surf->session->id : 0);

	if (st == SURFACE_RUNNING || st == SURFACE_REPLACING)
		sm_run(&surf->sm, SURFACE_EV_REPLACE);
	else
		log_warn("FACE_RELEASE: s%u/%u state=%u — no REPLACE armed",
		         surf->session ? surf->session->id : 0, surf->id, st);

	return 0;
}

/* --- Split-seat write-wheel (composed with OBSERVE) ---
 *
 * WHEEL_TAKE requires an existing OBSERVE attach on the surface (a blind
 * writer is useless). The holder's FACE_VAR / FACE_SIGNAL are delivered on
 * the surface's bind socket, where bind_recv already dispatches them — same
 * path as remote-face delivery (peer.c). The seat is never touched: no
 * REPLACE, no HIDE, no spawn, no prev_face_type. Disconnect of the holder
 * auto-clears the wheel (returns to the seat). */

/* Clear the wheel wherever this handle holds it (disconnect / observe
 * release). Wheel returns to the seat; nothing else happens. */
static void wheel_drop_handle(facaded_t *m, int handle)
{
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (surf->wheel_handle != handle) continue;
			log_info("WHEEL: handle %d dropped s%u/%u — seat resumes",
			         handle, s->id, surf->id);
			surf->wheel_handle = -1;
		}
	}
}

int facaded_handle_wheel_take(facaded_t *m, int handle,
                              uint16_t header_session, uint8_t header_surface,
                              const uint8_t *payload, uint16_t len)
{
	if (!m) return -1;

	/* Payload: session_id:u32, surface_id:u8 (header fallback). */
	uint32_t session_id = header_session;
	uint8_t surface_id = header_surface;
	if (payload && len >= 5) {
		session_id = unpack_u32(payload);
		surface_id = payload[4];
	}

	/* A7: same plug as FACE_ATTACH — deny before we confirm the surface
	 * exists. WHEEL_TAKE still requires an OBSERVE attach (below). */
	if (!face_auth_action(m, handle, "wheel", session_id, surface_id)) {
		face_attach_reply(m, handle, CMD_WHEEL_TAKE,
		                  FACE_ATTACH_DENIED, surface_id, session_id);
		return 0;
	}

	facade_session_t *s = session_find(m, session_id);
	facade_surface_t *surf = s ? attach_resolve_surface(s, surface_id) : NULL;
	if (!surf) {
		face_attach_reply(m, handle, CMD_WHEEL_TAKE,
		                  FACE_ATTACH_NO_SESSION, surface_id, session_id);
		return 0;
	}

	if (!surface_observer_has(surf, handle)) {
		log_info("WHEEL_TAKE: handle %d not observing s%u/%u",
		         handle, session_id, surf->id);
		face_attach_reply(m, handle, CMD_WHEEL_TAKE,
		                  FACE_ATTACH_DENIED, (uint8_t)surf->id, session_id);
		return 0;
	}

	/* One delegated writer per surface. */
	if (surf->wheel_handle >= 0 && surf->wheel_handle != handle) {
		log_info("WHEEL_TAKE: busy s%u/%u holder=%d",
		         session_id, surf->id, surf->wheel_handle);
		face_attach_reply(m, handle, CMD_WHEEL_TAKE,
		                  FACE_ATTACH_BUSY, (uint8_t)surf->id, session_id);
		return 0;
	}

	surf->wheel_handle = handle;
	log_info("WHEEL_TAKE: handle=%d s%u/%u — wheel delegated",
	         handle, session_id, surf->id);
	face_attach_reply(m, handle, CMD_WHEEL_TAKE,
	                  FACE_ATTACH_OK, (uint8_t)surf->id, session_id);
	return 0;
}

int facaded_handle_wheel_release(facaded_t *m, int handle,
                                 uint16_t header_session, uint8_t header_surface,
                                 const uint8_t *payload, uint16_t len)
{
	if (!m) return -1;

	uint32_t session_id = header_session;
	uint8_t surface_id = header_surface;
	if (payload && len >= 5) {
		session_id = unpack_u32(payload);
		surface_id = payload[4];
	}

	facade_session_t *s = session_find(m, session_id);
	facade_surface_t *surf = s ? attach_resolve_surface(s, surface_id) : NULL;
	if (!surf) {
		face_attach_reply(m, handle, CMD_WHEEL_RELEASE,
		                  FACE_ATTACH_NO_SESSION, surface_id, session_id);
		return 0;
	}

	if (surf->wheel_handle != handle) {
		log_info("WHEEL_RELEASE: handle %d is not holder (%d) s%u/%u",
		         handle, surf->wheel_handle, session_id, surf->id);
		face_attach_reply(m, handle, CMD_WHEEL_RELEASE,
		                  FACE_ATTACH_DENIED, (uint8_t)surf->id, session_id);
		return 0;
	}

	surf->wheel_handle = -1;
	log_info("WHEEL_RELEASE: handle=%d s%u/%u — seat resumes",
	         handle, session_id, surf->id);
	face_attach_reply(m, handle, CMD_WHEEL_RELEASE,
	                  FACE_ATTACH_OK, (uint8_t)surf->id, session_id);
	return 0;
}

/* Wheel holder's writes → the surface's bind socket. The message header
 * carries the target (session, surface) — one handle may hold wheels on
 * several surfaces, so never guess by scanning. Non-holders are ignored
 * (write-guard, same class as observer CLOSE). */
static int wheel_forward_write(facaded_t *m, int handle,
                               uint32_t session_id, uint8_t surface_id,
                               uint8_t cmd,
                               const uint8_t *payload, uint16_t len)
{
	facade_session_t *s = session_find(m, session_id);
	facade_surface_t *surf = s ? attach_resolve_surface(s, surface_id) : NULL;
	if (!surf || surf->wheel_handle != handle) {
		log_debug("WHEEL: handle %d not wheel for s%u/%u — ignoring cmd=0x%02x",
		          handle, session_id, surface_id, cmd);
		return 0;
	}
	if (s->app_handle < 0) {
		log_warn("WHEEL: s%u/%u no app handle", s->id, surf->id);
		return 0;
	}

	msg_buf_t msg = msg_begin(cmd, (uint16_t)s->id, (uint8_t)surf->id);
	if (len) {
		uint8_t *tmp = realloc(msg.data, msg.len + len);
		if (tmp) {
			memcpy(tmp + msg.len, payload, len);
			msg.data = tmp;
			msg.len += len;
		}
	}
	return msg_send(m->bind_srv, s->app_handle, &msg);
}

int facaded_handle_face_var(facaded_t *m, int handle,
                            uint16_t header_session, uint8_t header_surface,
                            const uint8_t *payload, uint16_t len)
{
	if (!m) return -1;
	return wheel_forward_write(m, handle, header_session, header_surface,
	                           CMD_FACE_VAR, payload, len);
}

int facaded_handle_face_signal(facaded_t *m, int handle,
                               uint16_t header_session, uint8_t header_surface,
                               const uint8_t *payload, uint16_t len)
{
	if (!m) return -1;
	return wheel_forward_write(m, handle, header_session, header_surface,
	                           CMD_FACE_SIGNAL, payload, len);
}

/* --- Pending external-hello timeouts (facaded_poll) --- */

void facaded_attach_timeouts(facaded_t *m, time_t now) {
	if (!m) return;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (!surf->external_pending) continue;
			if (surf->attach_deadline <= 0 || now < surf->attach_deadline)
				continue;
			log_warn("ATTACH_TIMEOUT: s%u/%u handle=%d — no FACE_HELLO",
			         s->id, surf->id, surf->external_handle);
			/* Pre-hello TAKE cancelled: restore prev face, then REPLACE
			 * spawns it (same class as attach_drop_external pending). */
			attach_cancel_pending(surf);
			if (sm_state(&surf->sm) == SURFACE_REPLACING) {
				surf->replace_reason = REASON_FACE_RESTARTED;
				sm_run(&surf->sm, SURFACE_EV_REPLACE);
			}
		}
	}
}
