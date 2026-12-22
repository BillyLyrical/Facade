/* face_sm.c — face library connection SM. THE SM IS THE LOGIC.
 *
 * Entry-action style (com/sm.c commits next state BEFORE the handler):
 * each handler does its real work — parse current_msg, allocate, fire
 * callbacks — then returns 0. Dispatch in face_cmd.c only stashes
 * current_msg and calls sm_run(). See facade/src/state/state.h for the
 * full contract and facade/doc/writing_states.md for the guide.
 *
 * Tricky: this SM tracks the connection, but NEW_SURFACE / CLOSE /
 * CLOSE_ACK are per-surface events on a multi-window connection. The
 * table is therefore TOTAL over those events (every connected state
 * handles them) so no window's work is ever dropped by a stale
 * connection state; handlers refine the committed state with
 * sm_set_state() when other windows are still live. This is the one
 * place where "the SM always advances" bends: the advance is a default
 * the handler corrects from the surface table, not a lie left standing.
 */

#include "../face/face_internal.h"
#include "../com/message.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Surface alloc (moved from face_cmd.c with the NEW_SURFACE work) --- */

static face_surface_t *surface_alloc(facade_face_conn_t *f, uint32_t session_id,
                                    uint32_t surface_id) {
	if (f->surface_count >= FACE_MAX_SURFACES) return NULL;
	face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
	if (s) {
		/* Re-NEW_SURFACE on a live pair (HOT_RELOAD / language flip).
		 * Reuse the slot so the new tree parses — rejecting here left
		 * the face on the old tree forever. Face impl tears widgets
		 * down in on_hide before the re-emit. Vars stash until built. */
		s->built = 0;
		return s;
	}

	s = &f->surfaces[f->surface_count++];
	memset(s, 0, sizeof(*s));
	s->session_id = session_id;
	s->surface_id = surface_id;
	s->active = 1;
	s->built = 1; /* opt-in buffering via facade_face_surface_mark_unbuilt */

	uint32_t h = surface_hash_fn(session_id, surface_id);
	s->hash_next = f->surface_hash[h];
	f->surface_hash[h] = s;

	log_debug("face: surface s%u/%u created", session_id, surface_id);
	return s;
}

/* Refine after a per-surface death: RENDERING while any window lives. */
static void refine_alive(facade_face_conn_t *f) {
	for (uint32_t i = 0; i < f->surface_count; i++) {
		if (f->surfaces[i].active) {
			sm_set_state(&f->sm, FACE_SM_RENDERING);
			return;
		}
	}
}

/* --- Entry actions --- */

/* NEW_SURFACE: parse style+tree, build the window, fire on_done. */
static int face_sm_on_new_surface(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	struct face_msg *m = &f->current_msg;
	const uint8_t *payload = m->payload;
	uint16_t payload_len = m->payload_len;

	log_info("face: NEW_SURFACE s%u/%u payload_len=%u",
	         m->session_id, m->surface_id, payload_len);
	if (payload_len < 5) {
		log_warn("face: NEW_SURFACE payload too short %u", payload_len);
		return 0;
	}
	uint8_t has_style = payload[0];
	uint16_t off = 1;

	uint8_t dialect = STYLE_DIALECT_NONE;
	const char *style_content = NULL;
	uint32_t style_len = 0;

	if (has_style) {
		if (off + 1 + 4 > payload_len) {
			log_warn("face: NEW_SURFACE style header overflow");
			return 0;
		}
		dialect = payload[off++];
		style_len = unpack_u32(payload + off);
		off += 4;
		if (off + style_len > payload_len) {
			log_warn("face: NEW_SURFACE style overflow style_len=%u off=%u",
			         style_len, off);
			return 0;
		}
		style_content = (const char *)(payload + off);
		off += style_len;
	}

	if (off + 4 > payload_len) {
		log_warn("face: NEW_SURFACE tree header overflow off=%u payload_len=%u",
		         off, payload_len);
		return 0;
	}
	uint32_t tree_len = unpack_u32(payload + off);
	off += 4;
	log_info("face: NEW_SURFACE has_style=%u style_len=%u tree_len=%u off=%u payload_len=%u",
	         has_style, style_len, tree_len, off, payload_len);
	if (off + tree_len > payload_len) {
		log_warn("face: NEW_SURFACE tree overflow tree_len=%u off=%u payload_len=%u",
		         tree_len, off, payload_len);
		return 0;
	}
	const uint8_t *tree = payload + off;

	face_surface_t *s = surface_alloc(f, m->session_id, m->surface_id);
	if (!s) {
		log_error("face: NEW_SURFACE failed for s%u/%u",
		          m->session_id, m->surface_id);
		return 0;
	}

	face_parse_tree(f, m->session_id, m->surface_id, tree, tree_len);

	if (has_style && f->on_config) {
		f->on_config(m->session_id, m->surface_id, dialect, style_content,
		             style_len, f->config_ud);
	}

	if (f->on_done)
		f->on_done(m->session_id, m->surface_id, f->done_ud);

	f->tree_received = 1;

	log_debug("face: surface %u ready (%u bytes tree, style=%s)",
	          m->surface_id, tree_len,
	          has_style ? "yes" : "no");
	return 0;
}

/* CLOSE: retire one window. Stays CLOSING only while no window lives. */
static int face_sm_on_close(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	struct face_msg *m = &f->current_msg;
	face_surface_t *s = face_surface_lookup(f, m->session_id, m->surface_id);
	if (!s) {
		sm_set_state(&f->sm, f->sm.previous);
		return 0;
	}

	log_debug("face: surface s%u/%u closed", m->session_id, m->surface_id);

	if (f->on_close)
		f->on_close(m->session_id, m->surface_id, f->close_ud);

	face_var_stash_drop(f, m->session_id, m->surface_id);
	s->active = 0;
	/* Drop only this surface's bindings — other windows in the
	 * same session keep theirs. */
	face_bind_clear_surface(f, m->session_id, m->surface_id);
	refine_alive(f);
	return 0;
}

/* CLOSE_ACK: close confirmed for one window. */
static int face_sm_on_close_ack(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	struct face_msg *m = &f->current_msg;

	log_info("face: close ACK for s%u/%u", m->session_id, m->surface_id);
	if (f->on_close_ack)
		f->on_close_ack(m->session_id, m->surface_id, f->close_ack_ud);
	refine_alive(f);
	return 0;
}

/* CONFIG: stylesheet hot-reload for one window. */
static int face_sm_on_config(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	struct face_msg *m = &f->current_msg;
	const uint8_t *payload = m->payload;

	if (m->payload_len >= 5 && f->on_config) {
		uint8_t dialect = payload[0];
		uint32_t content_len = unpack_u32(payload + 1);
		if (5 + content_len <= m->payload_len) {
			const char *content = (const char *)(payload + 5);
			f->on_config(m->session_id, m->surface_id, dialect, content,
			             content_len, f->config_ud);
		}
	}
	/* Self-loop entry: no state change to refine. */
	return 0;
}

/* DISCONNECT: facaded is gone — notify every live window. */
static int face_sm_on_disconnect(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	if (f->on_close) {
		/* Notify for all active surfaces */
		for (uint32_t i = 0; i < f->surface_count; i++) {
			if (f->surfaces[i].active)
				f->on_close(f->surfaces[i].session_id, f->surfaces[i].surface_id, f->close_ud);
		}
	}
	return 0;
}

/* INIT: handshake marker only. */
static int face_sm_on_init(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	return 0;
}

/* READY: FACE_READY went out. */
static int face_sm_on_ready(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	f->tree_received = 1;
	return 0;
}

/* --- Names (logs: SM: STATE + EVENT → NEXT) --- */

const char *face_state_names[FACE_SM_STATE_COUNT] = {
	[FACE_SM_DEAD]      = "DEAD",
	[FACE_SM_WAITING]   = "WAITING",
	[FACE_SM_READY]     = "READY",
	[FACE_SM_RENDERING] = "RENDERING",
	[FACE_SM_CLOSING]   = "CLOSING",
};

const char *face_event_names[FACE_SM_EV_COUNT] = {
	[FACE_SM_EV_INIT]        = "INIT",
	[FACE_SM_EV_NEW_SURFACE] = "NEW_SURFACE",
	[FACE_SM_EV_READY]       = "READY",
	[FACE_SM_EV_CLOSE]       = "CLOSE",
	[FACE_SM_EV_CLOSE_ACK]   = "CLOSE_ACK",
	[FACE_SM_EV_CONFIG]      = "CONFIG",
	[FACE_SM_EV_DISCONNECT]  = "DISCONNECT",
};

/* --- Table ---
 * Per-surface events (NEW_SURFACE, CLOSE, CLOSE_ACK, CONFIG) are total
 * across connected states so multi-window traffic is never dropped;
 * handlers refine (see refine_alive). INIT only from DEAD. DISCONNECT
 * from anywhere → DEAD. */
const sm_transition_t face_sm_table[FACE_SM_STATE_COUNT][FACE_SM_EV_COUNT] = {
	[FACE_SM_DEAD] = {
		[FACE_SM_EV_INIT]        = { face_sm_on_init,        FACE_SM_WAITING },
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_CLOSE]       = { face_sm_on_close,       FACE_SM_CLOSING },
		[FACE_SM_EV_CLOSE_ACK]   = { face_sm_on_close_ack,   FACE_SM_DEAD },
		[FACE_SM_EV_CONFIG]      = { face_sm_on_config,      FACE_SM_DEAD },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect,  FACE_SM_DEAD },
	},
	[FACE_SM_WAITING] = {
		[FACE_SM_EV_READY]       = { face_sm_on_ready,       FACE_SM_READY },
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_CLOSE]       = { face_sm_on_close,       FACE_SM_CLOSING },
		[FACE_SM_EV_CLOSE_ACK]   = { face_sm_on_close_ack,   FACE_SM_DEAD },
		[FACE_SM_EV_CONFIG]      = { face_sm_on_config,      FACE_SM_WAITING },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect,  FACE_SM_DEAD },
	},
	[FACE_SM_READY] = {
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_CLOSE]       = { face_sm_on_close,       FACE_SM_CLOSING },
		[FACE_SM_EV_CLOSE_ACK]   = { face_sm_on_close_ack,   FACE_SM_DEAD },
		[FACE_SM_EV_CONFIG]      = { face_sm_on_config,      FACE_SM_READY },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect,  FACE_SM_DEAD },
	},
	[FACE_SM_RENDERING] = {
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_CLOSE]       = { face_sm_on_close,       FACE_SM_CLOSING },
		[FACE_SM_EV_CLOSE_ACK]   = { face_sm_on_close_ack,   FACE_SM_DEAD },
		[FACE_SM_EV_CONFIG]      = { face_sm_on_config,      FACE_SM_RENDERING },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect,  FACE_SM_DEAD },
	},
	[FACE_SM_CLOSING] = {
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_CLOSE]       = { face_sm_on_close,       FACE_SM_CLOSING },
		[FACE_SM_EV_CLOSE_ACK]   = { face_sm_on_close_ack,   FACE_SM_DEAD },
		[FACE_SM_EV_CONFIG]      = { face_sm_on_config,      FACE_SM_CLOSING },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect,  FACE_SM_DEAD },
	},
};
