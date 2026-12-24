/* session.c */
/* Session lifecycle: create, track, destroy + BIND protocol handlers.
 * Surface SM table + entry actions live in lifecycle/surface_sm.c.
 * Callers here only pick events and sm_run — effects are in handlers. */

#include "session.h"
#include "../lifecycle/teardown.h"
#include "../lifecycle/surface_sm.h"
#include "../internal.h"
#include "../spawn.h"
#include "../peer.h"
#include "../blueprint/blueprint.h"
#include "../parse/parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>

/* --- Surface management --- */

facade_surface_t *surface_alloc(facade_session_t *s) {
	/* Reuse dead slot if available */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		if (sm_state(&s->surfaces[i].sm) == SURFACE_DEAD) {
			facade_surface_t *surf = &s->surfaces[i];
			memset(surf, 0, sizeof(*surf));
			surf->session = s;
			surf->face_idx = UINT32_MAX;
			surf->face_handle = -1;
			surf->external_handle = -1;
			surf->wheel_handle = -1;
			surf->snap_dest = -1;
			surf->snap_left = 0;
			surf->id = 0; /* caller assigns */
			surf->window_index = UINT32_MAX; /* whole tree until REGISTER splits */
			sm_init_at(&surf->sm, &surface_sm_table[0][0], 8, SURFACE_EV_COUNT, surf, SURFACE_INIT);
			sm_set_names(&surf->sm, surface_state_names, surface_event_names);
			return surf;
		}
	}

	/* No dead slot — grow array */
	if (s->surface_count >= s->surface_cap) {
		uint32_t cap = s->surface_cap ? s->surface_cap * 2 : 4;
		facade_surface_t *tmp = realloc(s->surfaces, cap * sizeof(facade_surface_t));
		if (!tmp) return NULL;
		s->surfaces = tmp;
		s->surface_cap = cap;
	}
	facade_surface_t *surf = &s->surfaces[s->surface_count++];
	memset(surf, 0, sizeof(*surf));
	surf->session = s;
	surf->face_idx = UINT32_MAX;
	surf->face_handle = -1;
	surf->external_handle = -1;
	surf->wheel_handle = -1;
	surf->snap_dest = -1;
	surf->snap_left = 0;
	surf->window_index = UINT32_MAX; /* whole tree until REGISTER splits */
	sm_init_at(&surf->sm, &surface_sm_table[0][0], 8, SURFACE_EV_COUNT, surf, SURFACE_INIT);
	sm_set_names(&surf->sm, surface_state_names, surface_event_names);
	return surf;
}

facade_surface_t *surface_find(facaded_t *m, uint32_t session_id, uint32_t surface_id) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (s->id != session_id || !s->surfaces)
			continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			if (s->surfaces[j].id == surface_id &&
			    sm_state(&s->surfaces[j].sm) != SURFACE_DEAD)
				return &s->surfaces[j];
		}
	}
	return NULL;
}

facade_surface_t *surface_find_by_session(facade_session_t *s, uint32_t surface_id) {
	for (uint32_t i = 0; i < s->surface_count; i++) {
		if (s->surfaces[i].id == surface_id &&
		    sm_state(&s->surfaces[i].sm) != SURFACE_DEAD)
			return &s->surfaces[i];
	}
	return NULL;
}

void surface_free(facade_surface_t *surf) {
	free(surf->face_type);
	free(surf->bp_name);
	free(surf->bp_text);
	free(surf->bp_path);
	free(surf->title);
	free(surf->switch_face_type);
	free(surf->reopen_text);
	free(surf->prev_face_type);
	free(surf->style_path);
	free(surf->peer_tree);
	surf->peer_tree = NULL;
	surf->peer_tree_len = 0;
	memset(surf, 0, sizeof(*surf));
	/* Only allowed sm_set_state: slot recycle bookkeeping (DEAD sentinel).
	 * Lifecycle transitions must go through sm_run. */
	sm_set_state(&surf->sm, SURFACE_DEAD);
	surf->face_idx = UINT32_MAX;
	surf->face_handle = -1;
	surf->external_handle = -1;
	surf->snap_dest = -1;
	surf->observer_count = 0;
}

/* --- Seat authority (option B external seat + normal face path) --- */

int surface_handle_is_seat(const facade_surface_t *surf, int handle)
{
	if (!surf || handle < 0) return 0;
	return (surf->face_handle == handle) ||
	       (surf->external_pending && surf->external_handle == handle);
}

/* --- Multi-viewer OBSERVE (mode 3) ---
 * Read-only second seats: fan-out only, never external_handle / REPLACE. */

/* Gated-mirror (A1): tell bind who is watching so it can start/stop
 * copying vars to us. replay=1 asks for a var_cache snapshot delivered
 * only to dest_handle (A3 — bind is the sole cache). */
static void surface_observer_bind_notify(facade_surface_t *surf,
                                         int dest_handle, int replay)
{
	if (!surf || !surf->session || !surf->session->m) return;
	facaded_t *m = surf->session->m;
	if (surf->session->app_handle < 0 || !m->bind_srv) return;
	msg_buf_t msg = msg_begin(CMD_BIND_OBSERVERS,
	                          (uint16_t)surf->session->id,
	                          (uint8_t)surf->id);
	msg_append_u8(&msg, surf->observer_count);
	msg_append_u8(&msg, (uint8_t)(replay ? 1 : 0));
	msg_append_u16(&msg, (uint16_t)dest_handle);
	msg_send(m->bind_srv, surf->session->app_handle, &msg);
}

int surface_observer_add(facade_surface_t *surf, int handle) {
	if (!surf || handle < 0) return -1;
	for (uint8_t i = 0; i < surf->observer_count; i++)
		if (surf->observer_handles[i] == handle) return 0; /* idempotent */
	if (surf->observer_count >= FACADE_SURFACE_MAX_OBSERVERS) return -1;
	surf->observer_handles[surf->observer_count++] = handle;
	surface_observer_bind_notify(surf, handle, 1);
	return 0;
}

int surface_observer_remove(facade_surface_t *surf, int handle) {
	if (!surf) return 0;
	for (uint8_t i = 0; i < surf->observer_count; i++) {
		if (surf->observer_handles[i] != handle) continue;
		surf->observer_handles[i] =
		    surf->observer_handles[--surf->observer_count];
		/* Mid-snapshot disconnect: abandon the burst so later live
		 * FACE_VAR is not swallowed as snapshot items. */
		if (surf->snap_dest == handle) {
			surf->snap_dest = -1;
			surf->snap_left = 0;
		}
		surface_observer_bind_notify(surf, handle, 0);
		return 1;
	}
	return 0;
}

int surface_observer_has(const facade_surface_t *surf, int handle) {
	if (!surf) return 0;
	for (uint8_t i = 0; i < surf->observer_count; i++)
		if (surf->observer_handles[i] == handle) return 1;
	return 0;
}

void surface_observer_fanout(facaded_t *m, facade_surface_t *surf,
                             const msg_buf_t *msg) {
	if (!m || !surf || !msg || !msg->data || !m->face_srv) return;
	for (uint8_t i = 0; i < surf->observer_count; i++) {
		int h = surf->observer_handles[i];
		if (h < 0) continue;
		msg_buf_t clone = {0};
		clone.data = malloc(msg->len);
		if (!clone.data) continue;
		memcpy(clone.data, msg->data, msg->len);
		clone.len = msg->len;
		msg_send(m->face_srv, h, &clone);
	}
}

void surface_observer_notify(facaded_t *m, facade_surface_t *surf,
                             uint8_t cmd, uint8_t reason) {
	if (!m || !surf || surf->observer_count == 0) return;
	msg_buf_t msg = msg_begin(cmd,
	                          (uint16_t)(surf->session ? surf->session->id : 0),
	                          (uint8_t)surf->id);
	msg_append_u8(&msg, reason);
	/* Fan-out clones; free original without sending to seat. */
	surface_observer_fanout(m, surf, &msg);
	free(msg.data);
}

void surface_observers_drop_handle(facaded_t *m, int handle) {
	if (!m) return;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++)
			surface_observer_remove(&s->surfaces[j], handle);
	}
}

/* Surface going away: stop bind's mirror (count 0). Callers already
 * fan-out CLOSE/CLOSE_ACK to the observers themselves. */
void surface_observers_clear(facade_surface_t *surf) {
	if (!surf || surf->observer_count == 0) return;
	surf->observer_count = 0;
	surf->snap_dest = -1;
	surf->snap_left = 0;
	surface_observer_bind_notify(surf, 0, 0);
}

/* --- Session management --- */

facade_session_t *session_alloc(facaded_t *m) {
	/* Reuse dead slot if available */
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].surfaces == NULL &&
		    m->sessions[i].app_handle == 0) {
			facade_session_t *s = &m->sessions[i];
			memset(s, 0, sizeof(*s));
			s->id = m->next_session_id++;
			s->m = m;
			s->proxy_handle = -1;
			return s;
		}
	}

	/* No dead slot — grow array */
	if (m->session_count >= m->session_cap) {
		uint32_t cap = m->session_cap ? m->session_cap * 2 : 16;
		facade_session_t *tmp = realloc(m->sessions, cap * sizeof(facade_session_t));
		if (!tmp) return NULL;
		m->sessions = tmp;
		m->session_cap = cap;
	}
	facade_session_t *s = &m->sessions[m->session_count++];
	memset(s, 0, sizeof(*s));
	s->id = m->next_session_id++;
	s->m = m;
	s->proxy_handle = -1;
	return s;
}

facade_session_t *session_find(facaded_t *m, uint32_t id) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		/* peer_role=2: app lives on peer; app_handle is quic handle (may be 0 pre-auth) */
		if (m->sessions[i].id == id &&
		    (m->sessions[i].app_handle != 0 || m->sessions[i].peer_role == 2))
			return &m->sessions[i];
	}
	return NULL;
}

facade_session_t *session_find_by_handle(facaded_t *m, int handle) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].app_handle != 0 &&
		    m->sessions[i].peer_role != 2)
			return &m->sessions[i];
	}
	return NULL;
}

void session_free(facade_session_t *s) {
	/* Free all surfaces */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		surface_free(&s->surfaces[i]);
	}
	free(s->surfaces);

	free(s->app_name);
	free(s->app_identity);
	free(s->face_type);
	memset(s, 0, sizeof(*s));
	s->proxy_handle = -1;
}

/* --- FACE management --- */

/* Face type may be a registry id ("veneer") or a path ("/home/clam/bin/veneer")
 * depending on config vs switch — match either form. */
static const char *face_base_name(const char *face_type) {
	if (!face_type) return NULL;
	const char *slash = strrchr(face_type, '/');
	return slash ? slash + 1 : face_type;
}

static int face_type_matches(const char *stored, const char *query) {
	if (!stored || !query) return 0;
	if (strcmp(stored, query) == 0) return 1;
	return strcmp(face_base_name(stored), face_base_name(query)) == 0;
}

facade_face_t *face_find(facaded_t *m, const char *face_type) {
	/* face_type NULL is a real caller bug (FACE_HELLO with no default face).
	 * strcmp(x, NULL) SIGSEGVs — guard here so every call site is safe. */
	if (!m || !face_type) return NULL;
	for (uint32_t i = 0; i < m->face_count; i++) {
		if (!face_type_matches(m->faces[i].face_type, face_type))
			continue;
		/* Idle + kill_pending: torn-down session leftover. Never attach
		 * a new surface (hot-swap/REGISTER) — spawn a fresh process. */
		if (m->faces[i].ref_count == 0 && m->faces[i].kill_deadline > 0)
			continue;
		return &m->faces[i];
	}
	return NULL;
}

facade_face_t *face_alloc(facaded_t *m) {
	if (m->face_count >= m->face_cap) {
		uint32_t cap = m->face_cap ? m->face_cap * 2 : 8;
		facade_face_t *tmp = realloc(m->faces, cap * sizeof(facade_face_t));
		if (!tmp) return NULL;
		m->faces = tmp;
		m->face_cap = cap;
	}
	facade_face_t *f = &m->faces[m->face_count++];
	memset(f, 0, sizeof(*f));
	/* 0 is a valid ipc handle — unset must be negative or FACE_REUSE
	 * will fire before FACE_HELLO and ship a tree at nobody. */
	f->face_handle = -1;
	return f;
}

/* --- HELLO handler --- */

int facaded_handle_hello(facaded_t *m, int handle,
                         const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;

	const char *name = read_str(payload, len, &off);
	if (!name) {
		log_warn("HELLO: missing app name");
		return -1;
	}

	if (off + 1 > len) { free((char *)name); return -1; }
	uint8_t flags = payload[off];

	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].app_handle != 0) {
			log_warn("HELLO: client %d already registered", handle);
			free((char *)name);
			return -1;
		}
	}

	facade_session_t *s = session_alloc(m);
	if (!s) { free((char *)name); return -1; }

	s->app_handle = handle;
	s->app_name = (char *)name;
	s->is_admin = (flags & HELLO_FLAG_ADMIN) ? 1 : 0;

	int pid = 0;
	if (ipc_server_get_peer_pid(m->bind_srv, handle, &pid) == 0 && pid > 0)
		s->app_pid = pid;

	/* Identity from /proc/{pid}/exe via identity_hash.h —
	 * not the HELLO name (anti-spoof / collision). Falls back to
	 * name=00000000 inside bp_compute_identity if pid/exe unavailable. */
	s->app_identity = bp_compute_identity(s->app_name, s->app_pid);
	if (!s->app_identity) {
		s->app_identity = strdup(s->app_name);
		log_warn("HELLO: identity alloc failed for session %u, using bare name '%s'",
		         s->id, s->app_identity);
	}

	/* N3: missing hook also denies — never leave is_admin=1 unguarded. */
	if (s->is_admin) {
		if (!m->ops.admin_allowed || !m->ops.admin_allowed(m->ops.ud, s->app_name)) {
			log_warn("HELLO: admin rejected for '%s'", s->app_name);
			s->is_admin = 0;
		}
	}

	log_info("HELLO: session %u app='%s' identity='%s' admin=%d pid=%d",
	         s->id, s->app_name, s->app_identity, s->is_admin, s->app_pid);

	/* Push log policy (logging.md §Level). Per-app level comes from the
	 * host (log_level_for → store: app:N > global). Mechanism must not
	 * reach into the store; no hook = leaf level (squiz). */
	int log_level = facade_log_get_level();
	if (m->log_level_for)
		log_level = m->log_level_for(m, s->app_identity, NULL);
	int log_roll = 0, log_keep = 0;
	facade_log_get_rollover(&log_roll, &log_keep);

	msg_buf_t msg = msg_begin(CMD_OK_HELLO, 0, 0);
	msg_append_u32(&msg, s->id);
	msg_append_u8(&msg, (uint8_t)log_level);
	msg_append_u8(&msg, (uint8_t)log_roll);
	msg_append_u16(&msg, (uint16_t)(log_keep > 65535 ? 65535 : log_keep));
	return msg_send(m->bind_srv, handle, &msg);
}

/* --- REGISTER handler (data prep only; effects in SM) --- */

int facaded_handle_register(facaded_t *m, int handle,
                            const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) {
		log_warn("REGISTER: no session for client %d", handle);
		return -1;
	}

	/* Allocate a new surface for this registration */
	facade_surface_t *surf = surface_alloc(s);
	if (!surf) {
		log_error("REGISTER: failed to allocate surface for session %u", s->id);
		return -1;
	}

	/* Session-local window index (Topology A). 0 is invalid; 255 max. */
	s->next_surface_id = (uint8_t)(s->next_surface_id ? s->next_surface_id : 1);
	surf->id = s->next_surface_id++;
	if (s->next_surface_id == 0)
		s->next_surface_id = 1; /* wrap; DEAD slots are reused first */

	uint16_t off = 0;

	const char *bp = read_str(payload, len, &off);
	if (bp) {
		if (strchr(bp, '/') || strchr(bp, '\n') || strchr(bp, '[')) {
			surf->bp_text = strdup(bp);
			log_debug("REGISTER: session %u surface %u blueprint=text (%zu bytes)",
			          s->id, surf->id, strlen(bp));
		} else {
			surf->bp_name = strdup(bp);
			log_debug("REGISTER: session %u surface %u blueprint='%s'",
			          s->id, surf->id, bp);
		}
		free((char *)bp);
	}

	/* Choose face type onto the surface (data for the entry action).
	 * Session preference wins after the first surface: close+REGISTER
	 * (facade_bind_reload / toggle) must not snap back to the registry face. */
	char *chosen = NULL;
	if (s->face_type && s->face_type[0]) {
		chosen = strdup(s->face_type);
		log_debug("REGISTER: session %u inheriting face '%s'",
		          s->id, chosen ? chosen : "?");
	} else {
		const char *face_type = m->default_face;
		if (m->ops.resolve_app_face) {
			const char *logic_face = m->ops.resolve_app_face(m->ops.ud,
			                                                s->app_name);
			if (logic_face) {
				face_type = logic_face;
				log_debug("REGISTER: session %u surface %u using per-app face '%s'",
				          s->id, surf->id, face_type);
			}
		}
		chosen = strdup(face_type ? face_type : "default");
	}
	if (!chosen) {
		surface_free(surf);
		return -1;
	}
	free(s->face_type);
	s->face_type = chosen;
	free(surf->face_type);
	surf->face_type = strdup(s->face_type);

	/* N2: opt-in share + live peer → remote face (role=1). Stub face entry
	 * so OK_SURFACE can carry peer:// and SM has a face_idx. */
	if (peer_share_allowed(m, s->app_name) && peer_any_outbound(m) >= 0) {
		s->peer_role = 1;
		s->peer_idx = peer_any_outbound(m);
		surf->window_index = UINT32_MAX; /* one remote tree, no split */
		facade_face_t *stub = face_alloc(m);
		if (stub) {
			free(stub->face_type);
			stub->face_type = strdup(s->face_type ? s->face_type : "peer");
			stub->face_handle = -1;
			free(stub->face_uri);
			stub->face_uri = strdup("peer://");
			surf->face_idx = (uint32_t)(stub - m->faces);
			surf->face_handle = -1;
		}
		log_info("REGISTER: session %u share→peer idx=%d", s->id, s->peer_idx);
	}

	/* Topology: one top-level Window/Dialog = one surface. Fan out N
	 * surfaces when the blueprint carries N windows; each gets its own
	 * window_index for emit isolate. Named blueprints resolve via host. */
	surf->window_index = UINT32_MAX;
	uint32_t nwin = 1;
	/* Resolved once for window count AND one-shot title capture. */
	char *bp_resolved = NULL;
	if (surf->bp_text && surf->bp_text[0])
		bp_resolved = strdup(surf->bp_text);
	else if (surf->bp_name && m->ops.resolve_blueprint)
		m->ops.resolve_blueprint(m->ops.ud, s->app_identity,
		                         surf->bp_name, &bp_resolved);
	if (bp_resolved) {
		nwin = facade_blueprint_window_count(bp_resolved, s->app_name);
	}
	if (nwin < 1) nwin = 1;
	if (nwin > 1) {
		surf->window_index = 0;
		log_info("REGISTER: session %u blueprint has %u windows → %u surfaces",
		         s->id, nwin, nwin);
	}

	/* Clone sibling surfaces for windows 1..N-1 (same face + blueprint). */
	facade_surface_t *extra[64];
	uint32_t extra_n = 0;
	for (uint32_t wi = 1; wi < nwin && extra_n < 64; wi++) {
		facade_surface_t *s2 = surface_alloc(s);
		if (!s2) {
			log_error("REGISTER: failed to allocate surface %u of %u", wi + 1, nwin);
			break;
		}
		s->next_surface_id = (uint8_t)(s->next_surface_id ? s->next_surface_id : 1);
		s2->id = s->next_surface_id++;
		if (s->next_surface_id == 0)
			s->next_surface_id = 1;
		if (surf->bp_text) s2->bp_text = strdup(surf->bp_text);
		if (surf->bp_name) s2->bp_name = strdup(surf->bp_name);
		s2->face_type = strdup(s->face_type ? s->face_type : "default");
		s2->window_index = wi;
		extra[extra_n++] = s2;
	}

	/* One-shot declared title per surface (Window[title(...)]). window_index
	 * UINT32_MAX means whole tree → first window's title. Missing title →
	 * NULL, reported as "". */
	if (bp_resolved) {
		for (uint32_t i = 0; i <= extra_n; i++) {
			facade_surface_t *sp = (i == 0) ? surf : extra[i - 1];
			uint32_t wi = (sp->window_index == UINT32_MAX) ? 0 : sp->window_index;
			free(sp->title);
			sp->title = facade_blueprint_window_title(bp_resolved, s->app_name, wi);
			if (sp->title)
				log_debug("REGISTER: session %u surface %u title='%s'",
				          s->id, sp->id, sp->title);
		}
		free(bp_resolved);
	}

	/* Event selection (not effects): reuse vs spawn are two SM events. */
	int peer_path = (s->peer_role == 1);
	for (uint32_t i = 0; i <= extra_n; i++) {
		facade_surface_t *sp = (i == 0) ? surf : extra[i - 1];
		if (peer_path) {
			/* No local spawn — tree goes to peer; wait for peer FACE_READY. */
			log_info("REGISTER: session %u surface %u remote face via peer",
			         s->id, sp->id);
			sm_run(&sp->sm, SURFACE_EV_REGISTER);
			continue;
		}
		facade_face_t *live = face_find(m, sp->face_type);
		if (live && live->face_handle >= 0) {
			log_info("REGISTER: session %u surface %u reusing FACE '%s'",
			         s->id, sp->id, sp->face_type);
			sm_run(&sp->sm, SURFACE_EV_FACE_REUSE);
		} else {
			/* First spawns; siblings attach to the same face entry and
			 * wait for FACE_HELLO (see facade_spawn_face no-op attach). */
			log_info("REGISTER: session %u surface %u spawn/attach FACE '%s'",
			         s->id, sp->id, sp->face_type);
			sm_run(&sp->sm, SURFACE_EV_REGISTER);
		}
	}
	return 0;
}

/* --- QUIT handler --- */

int facaded_handle_quit(facaded_t *m, int handle) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	log_info("QUIT: session %u app='%s'", s->id, s->app_name);
	/* One funnel for every surface + session_free (Phase 1). */
	lifecycle_session_teardown(m, s, TEARDOWN_APP_QUIT);
	return 0;
}

/* --- App disconnect handler (crash or ungraceful exit) --- */

int facaded_handle_disconnect(facaded_t *m, int handle) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	log_info("DISCONNECT: session %u app='%s' (exit or ungraceful disconnect)",
	         s->id, s->app_name);
	lifecycle_session_teardown(m, s, TEARDOWN_APP_DISCONNECT);
	return 0;
}

/* --- CLOSE_SURFACE handler (app requests surface close) --- */

int facaded_handle_close_surface(facaded_t *m, int handle,
                                  uint16_t surface_id) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	facade_surface_t *surf = surface_find_by_session(s, surface_id);
	if (!surf) {
		log_warn("CLOSE_SURFACE: no surface %u in session %u", surface_id, s->id);
		return 0;
	}

	log_info("CLOSE_SURFACE: session %u closing surface %u", s->id, surface_id);
	surf->close_reason = REASON_APP_CLOSE;
	lifecycle_surface_teardown(m, s, surf, TEARDOWN_APP_CLOSE);
	return 0;
}

/* --- REOPEN_REQUEST (app countermands close with Because text) --- */

int facaded_handle_reopen_request(facaded_t *m, int handle,
                                   uint16_t surface_id,
                                   const uint8_t *payload, uint16_t len) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	facade_surface_t *surf = surface_find_by_session(s, surface_id);
	if (!surf) {
		log_warn("REOPEN_REQUEST: no surface %u in session %u", surface_id, s->id);
		return 0;
	}

	free(surf->reopen_text);
	surf->reopen_text = NULL;
	if (payload && len >= 2) {
		uint16_t off = 0;
		const char *text = read_str(payload, len, &off);
		surf->reopen_text = (char *)text; /* already malloc'd */
	}

	log_info("REOPEN_REQUEST: session %u surface %u text='%s'",
	         s->id, surface_id, surf->reopen_text ? surf->reopen_text : "");
	return sm_run(&surf->sm, SURFACE_EV_REOPEN_REQUEST);
}

/* --- REOPEN_RESULT (face: user OK / Force Close on prompt) --- */

int facaded_handle_reopen_result(facaded_t *m, int handle,
                                  uint32_t session_id, uint16_t surface_id,
                                  const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 1) return -1;

	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf) {
		log_warn("REOPEN_RESULT: no surface s%u/%u", session_id, surface_id);
		return 0;
	}

	/* Same seat rule as FACE_READY: OBSERVE is read-only, including
	 * the Reopen Prompt outcome. */
	if (!surface_handle_is_seat(surf, handle)) {
		log_debug("REOPEN_RESULT: ignore non-seat handle=%d s%u/%u",
		          handle, session_id, surface_id);
		return 0;
	}

	uint8_t result = payload[0];
	log_info("REOPEN_RESULT: surface %u result=%s", surface_id,
	         result == REOPEN_OK ? "REOPEN_OK" : "FORCE_CLOSE");

	return sm_run(&surf->sm, result == REOPEN_OK
	                              ? SURFACE_EV_REOPEN_OK
	                              : SURFACE_EV_FORCE_CLOSE);
}

/* --- SEND_BLUEPRINT handler (stub) --- */

int facaded_handle_send_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len) {
	(void)m; (void)handle; (void)payload; (void)len;
	log_warn("SEND_BLUEPRINT: not yet implemented");
	return 0;
}

/* --- USE_BLUEPRINT handler (stub) --- */

int facaded_handle_use_blueprint(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len) {
	(void)m; (void)handle; (void)payload; (void)len;
	log_warn("USE_BLUEPRINT: not yet implemented");
	return 0;
}
