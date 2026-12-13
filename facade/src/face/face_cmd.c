/* face_cmd.c */
/* FACADED channel: recv commands, dispatch to surfaces */

#include "face_internal.h"
#include "../com/message.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Surface hash --- */

uint32_t surface_hash_fn(uint32_t session_id, uint32_t surface_id) {
	/* Pair key (Topology A) — never hash surface_id alone. */
	uint32_t h = session_id * 0x9e3779b9u + surface_id;
	return h % FACE_SURFACE_HASH_SIZE;
}

face_surface_t *face_surface_lookup(facade_face_conn_t *f, uint32_t session_id,
                                    uint32_t surface_id) {
	uint32_t h = surface_hash_fn(session_id, surface_id);
	face_surface_t *s = f->surface_hash[h];
	while (s) {
		if (s->session_id == session_id && s->surface_id == surface_id && s->active)
			return s;
		s = s->hash_next;
	}
	return NULL;
}

static face_surface_t *surface_alloc(facade_face_conn_t *f, uint32_t session_id,
                                    uint32_t surface_id) {
	if (f->surface_count >= FACE_MAX_SURFACES) return NULL;
	if (face_surface_lookup(f, session_id, surface_id)) return NULL;

	face_surface_t *s = &f->surfaces[f->surface_count++];
	memset(s, 0, sizeof(*s));
	s->session_id = session_id;
	s->surface_id = surface_id;
	s->active = 1;

	uint32_t h = surface_hash_fn(session_id, surface_id);
	s->hash_next = f->surface_hash[h];
	f->surface_hash[h] = s;

	log_debug("face: surface s%u/%u created", session_id, surface_id);
	return s;
}

/* --- Session-scoped var bindings ---
 * One var name can bind many nodes (countdown2 binds "count" on two
 * Titles). Lookup is by session; dispatch fans out to every match. */

uint32_t var_hash_fn(const char *name) {
	uint32_t h = 0;
	for (const char *p = name; *p; p++)
		h = h * 31 + (uint8_t)*p;
	return h % FACE_VAR_HASH_SIZE;
}

face_bind_session_t *face_bind_session_lookup(facade_face_conn_t *f, uint32_t session_id) {
	uint32_t h = session_id % FACE_SURFACE_HASH_SIZE;
	face_bind_session_t *bs = f->bind_session_hash[h];
	while (bs) {
		if (bs->session_id == session_id && bs->active)
			return bs;
		bs = bs->hash_next;
	}
	return NULL;
}

face_bind_session_t *face_bind_session_ensure(facade_face_conn_t *f, uint32_t session_id) {
	face_bind_session_t *bs = face_bind_session_lookup(f, session_id);
	if (bs) return bs;

	for (int i = 0; i < FACE_MAX_BIND_SESSIONS; i++) {
		if (f->bind_sessions[i].active) continue;
		bs = &f->bind_sessions[i];
		memset(bs, 0, sizeof(*bs));
		bs->session_id = session_id;
		bs->active = 1;
		for (uint32_t j = 0; j < FACE_VAR_HASH_SIZE; j++)
			bs->var_hash_head[j] = UINT32_MAX;
		uint32_t h = session_id % FACE_SURFACE_HASH_SIZE;
		bs->hash_next = f->bind_session_hash[h];
		f->bind_session_hash[h] = bs;
		log_debug("face: bind session %u created", session_id);
		return bs;
	}
	log_warn("face: bind session table full (session=%u)", session_id);
	return NULL;
}

/* Drop every binding that belongs to `surface_id`. */
void face_bind_clear_surface(facade_face_conn_t *f, uint32_t session_id, uint32_t surface_id) {
	face_bind_session_t *bs = face_bind_session_lookup(f, session_id);
	if (!bs) return;

	uint32_t w = 0;
	for (uint32_t r = 0; r < bs->binding_count; r++) {
		if (bs->bindings[r].surface_id == surface_id)
			continue;
		if (w != r)
			bs->bindings[w] = bs->bindings[r];
		w++;
	}
	if (w == bs->binding_count) return;
	bs->binding_count = w;

	/* Rebuild the hash — indices shifted. */
	for (uint32_t i = 0; i < FACE_VAR_HASH_SIZE; i++)
		bs->var_hash_head[i] = UINT32_MAX;
	for (uint32_t i = 0; i < bs->binding_count; i++) {
		uint32_t h = var_hash_fn(bs->bindings[i].var_name);
		bs->var_hash_next[i] = bs->var_hash_head[h];
		bs->var_hash_head[h] = i;
	}
}

void face_bind_clear_session(facade_face_conn_t *f, uint32_t session_id) {
	face_bind_session_t *bs = face_bind_session_lookup(f, session_id);
	if (!bs) return;
	bs->binding_count = 0;
	for (uint32_t i = 0; i < FACE_VAR_HASH_SIZE; i++)
		bs->var_hash_head[i] = UINT32_MAX;
}

void face_bind_dispatch_var(facade_face_conn_t *f, uint32_t session_id,
                            const char *name, uint8_t val_type,
                            const void *val, uint16_t val_len) {
	face_bind_session_t *bs = face_bind_session_lookup(f, session_id);
	if (!bs || !f->on_var) return;

	uint32_t h = var_hash_fn(name);
	int hits = 0;
	for (uint32_t idx = bs->var_hash_head[h]; idx != UINT32_MAX;
	     idx = bs->var_hash_next[idx]) {
		if (strcmp(bs->bindings[idx].var_name, name) != 0)
			continue;
		/* Fan out — every node bound to this var, not just the first. */
		f->on_var(session_id, bs->bindings[idx].surface_id,
		          bs->bindings[idx].node_id, bs->bindings[idx].prop_key,
		          val_type, val, val_len, f->var_ud);
		hits++;
	}
	if (!hits)
		log_debug("face: var '%s' not bound (session=%u)", name, session_id);
}

/* --- Dispatch --- */

/* SM handler: CMD_NEW_SURFACE */
static int face_sm_on_new_surface(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	/* Work done in dispatch_surface before sm_run */
	return 0;
}

/* SM handler: CMD_CLOSE */
static int face_sm_on_close(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	/* Work done in dispatch_surface before sm_run */
	return 0;
}

/* SM handler: CMD_CLOSE_ACK */
static int face_sm_on_close_ack(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	/* Work done in dispatch_surface before sm_run */
	return 0;
}

/* SM handler: CMD_CONFIG (stylesheet hot-reload) */
static int face_sm_on_config(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	/* Work done in dispatch_cmd before sm_run */
	return 0;
}

/* SM handler: disconnect */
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

/* SM handler: INIT (internal) */
static int face_sm_on_init(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	return 0;
}

/* SM handler: READY (internal) */
static int face_sm_on_ready(void *ctx, uint8_t event) {
	(void)event;
	facade_face_conn_t *f = ctx;
	f->tree_received = 1;
	return 0;
}

/* --- State machine table --- */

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

const sm_transition_t face_sm_table[FACE_SM_STATE_COUNT][FACE_SM_EV_COUNT] = {
	[FACE_SM_DEAD] = {
		[FACE_SM_EV_INIT]     = { face_sm_on_init,     FACE_SM_WAITING },
	},
	[FACE_SM_WAITING] = {
		[FACE_SM_EV_READY]       = { face_sm_on_ready,       FACE_SM_READY },
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_CLOSE]       = { face_sm_on_close,       FACE_SM_CLOSING },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect,  FACE_SM_DEAD },
	},
	[FACE_SM_READY] = {
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
	},
	[FACE_SM_RENDERING] = {
		[FACE_SM_EV_CLOSE]    = { face_sm_on_close,    FACE_SM_CLOSING },
		[FACE_SM_EV_CONFIG]   = { face_sm_on_config,   FACE_SM_RENDERING },
		[FACE_SM_EV_DISCONNECT] = { face_sm_on_disconnect, FACE_SM_DEAD },
	},
	[FACE_SM_CLOSING] = {
		[FACE_SM_EV_CLOSE_ACK]   = { face_sm_on_close_ack, FACE_SM_DEAD },
		[FACE_SM_EV_NEW_SURFACE] = { face_sm_on_new_surface, FACE_SM_RENDERING },
		[FACE_SM_EV_DISCONNECT]  = { face_sm_on_disconnect, FACE_SM_DEAD },
	},
};

static void dispatch_surface(facade_face_conn_t *f, uint8_t cmd,
                             uint32_t session_id, uint32_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	switch (cmd) {
	case CMD_NEW_SURFACE: {
		log_info("face: NEW_SURFACE s%u/%u payload_len=%u", session_id, surface_id, payload_len);
		if (payload_len < 5) { log_warn("face: NEW_SURFACE payload too short %u", payload_len); break; }
		uint8_t has_style = payload[0];
		uint16_t off = 1;

		uint8_t dialect = STYLE_DIALECT_NONE;
		const char *style_content = NULL;
		uint32_t style_len = 0;

		if (has_style) {
			if (off + 1 + 4 > payload_len) { log_warn("face: NEW_SURFACE style header overflow"); break; }
			dialect = payload[off++];
			style_len = unpack_u32(payload + off);
			off += 4;
			if (off + style_len > payload_len) { log_warn("face: NEW_SURFACE style overflow style_len=%u off=%u", style_len, off); break; }
			style_content = (const char *)(payload + off);
			off += style_len;
		}

		if (off + 4 > payload_len) { log_warn("face: NEW_SURFACE tree header overflow off=%u payload_len=%u", off, payload_len); break; }
		uint32_t tree_len = unpack_u32(payload + off);
		off += 4;
		log_info("face: NEW_SURFACE has_style=%u style_len=%u tree_len=%u off=%u payload_len=%u",
		         has_style, style_len, tree_len, off, payload_len);
		if (off + tree_len > payload_len) { log_warn("face: NEW_SURFACE tree overflow tree_len=%u off=%u payload_len=%u", tree_len, off, payload_len); break; }
		const uint8_t *tree = payload + off;

		face_surface_t *s = surface_alloc(f, session_id, surface_id);
		if (!s) {
			log_error("face: NEW_SURFACE failed for s%u/%u", session_id, surface_id);
			break;
		}

		face_parse_tree(f, session_id, surface_id, tree, tree_len);

		if (has_style && f->on_config) {
			f->on_config(session_id, surface_id, dialect, style_content,
			             style_len, f->config_ud);
		}

		if (f->on_done)
			f->on_done(session_id, surface_id, f->done_ud);

		f->tree_received = 1;

		log_debug("face: surface %u ready (%u bytes tree, style=%s)",
		          surface_id, tree_len,
		          has_style ? "yes" : "no");
		break;
	}
	case CMD_CLOSE: {
		face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
		if (s) {
			log_debug("face: surface s%u/%u closed", session_id, surface_id);

			if (f->on_close)
				f->on_close(session_id, surface_id, f->close_ud);

			s->active = 0;
			/* Drop only this surface's bindings — other windows in the
			 * same session keep theirs. */
			face_bind_clear_surface(f, session_id, surface_id);
		}
		break;
	}
	case CMD_CLOSE_ACK: {
		log_info("face: close ACK for s%u/%u", session_id, surface_id);
		if (f->on_close_ack)
			f->on_close_ack(session_id, surface_id, f->close_ack_ud);
		break;
	}
	case CMD_PROMPT_REOPEN: {
		uint8_t reason = 0, remaining = 0;
		char text[256];
		text[0] = '\0';
		uint16_t off = 0;
		if (payload_len >= 1) reason = payload[off++];
		if (payload_len >= 2) remaining = payload[off++];
		if (off + 2 <= payload_len) {
			uint16_t tlen = unpack_u16(payload + off);
			off += 2;
			if (off + tlen <= payload_len) {
				size_t n = tlen < sizeof(text) - 1 ? tlen : sizeof(text) - 1;
				memcpy(text, payload + off, n);
				text[n] = '\0';
			}
		}
		log_info("face: PROMPT_REOPEN surface %u reason=%u remaining=%u text='%s'",
		         surface_id, reason, remaining, text);
		if (f->on_prompt_reopen)
			f->on_prompt_reopen(session_id, surface_id, reason, remaining, text,
			                    f->prompt_reopen_ud);
		break;
	}
	case CMD_HIDE_SURFACE: {
		uint8_t reason = payload_len >= 1 ? payload[0] : 0;
		log_info("face: HIDE_SURFACE s%u/%u reason=%u", session_id, surface_id, reason);
		if (f->on_hide)
			f->on_hide(session_id, surface_id, reason, f->hide_ud);
		break;
	}
	case CMD_SURFACE_GONE: {
		uint8_t reason = payload_len >= 1 ? payload[0] : 0;
		log_info("face: SURFACE_GONE s%u/%u reason=%u — destroy", session_id, surface_id, reason);
		if (f->on_close)
			f->on_close(session_id, surface_id, f->close_ud);
		/* Same as CLOSE: free the pair slot so a later swap can re-alloc.
		 * Without this, face-swap back to a live face process fails
		 * surface_alloc and the broker sits in REPLACING forever. */
		face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
		if (s) {
			s->active = 0;
			face_bind_clear_surface(f, session_id, surface_id);
		}
		break;
	}
	default:
		log_debug("face: unknown surface cmd %d", cmd);
		break;
	}
}

static void dispatch_var(facade_face_conn_t *f, uint8_t cmd,
                         uint32_t session_id, uint32_t surface_id,
                         const uint8_t *payload,
                         uint16_t payload_len) {
	switch (cmd) {
	case CMD_VAR_SET: {
		if (payload_len < 2) break;
		uint16_t name_len = unpack_u16(payload);
		if (name_len + 2 > payload_len) break;

		char name[64];
		if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
		memcpy(name, payload + 2, name_len);
		name[name_len] = '\0';

		uint16_t off = 2 + name_len;
		if (off >= payload_len) break;
		uint8_t val_type = payload[off++];
		const void *val = &payload[off];
		uint16_t val_len = payload_len - off;

		/* Session-scoped: every binding of this var in the session
		 * gets the value (wire surface_id is only a routing hint). */
		(void)surface_id;
		face_bind_dispatch_var(f, session_id, name, val_type, val, val_len);
		break;
	}
	default:
		log_debug("face: unknown var cmd %d", cmd);
		break;
	}
}

static void dispatch_signal(facade_face_conn_t *f, uint8_t cmd,
                            uint32_t session_id, uint32_t surface_id,
                         const uint8_t *payload,
                            uint16_t payload_len) {
	switch (cmd) {
	case CMD_SIGNAL_SEND: {
		if (payload_len < 2) break;
		uint16_t name_len = unpack_u16(payload);
		if (name_len + 2 > payload_len) break;

		char name[64];
		if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
		memcpy(name, payload + 2, name_len);
		name[name_len] = '\0';

		uint16_t off = 2 + name_len;
		if (off >= payload_len) break;
		uint8_t val_type = payload[off++];
		const void *val = &payload[off];
		uint16_t val_len = payload_len - off;

		if (f->on_signal)
			f->on_signal(session_id, surface_id, name, val_type, val, val_len, f->signal_ud);
		break;
	}
	default:
		log_debug("face: unknown signal cmd %d", cmd);
		break;
	}
}

/* --- Attach API replies (0x28–0x2A) --- */

static void copy_bounded(char *dst, size_t dstsz, const char *src) {
	if (!dst || dstsz == 0) return;
	if (!src) { dst[0] = '\0'; return; }
	size_t n = strlen(src);
	if (n >= dstsz) n = dstsz - 1;
	memcpy(dst, src, n);
	dst[n] = '\0';
}

void face_parse_attach_reply(facade_face_conn_t *f, uint8_t cmd,
                             const uint8_t *payload, uint16_t payload_len) {
	if (!f || !payload) return;

	if (cmd == CMD_FACE_SESSIONS) {
		facade_face_sessions_t *out = &f->attach_sessions;
		memset(out, 0, sizeof(*out));
		if (payload_len < 3) {
			f->attach_reply_cmd = cmd;
			f->attach_reply_status = FACADE_FACE_ATTACH_NO_SESSION;
			return;
		}
		out->status = payload[0];
		out->count = unpack_u16(payload + 1);
		uint16_t off = 3;

		if (out->count > FACADE_FACE_SESSIONS_MAX)
			out->count = FACADE_FACE_SESSIONS_MAX;

		for (uint16_t i = 0; i < out->count; i++) {
			facade_face_session_info_t *s = &out->sessions[i];
			if (off + 4 > payload_len) { out->count = i; break; }
			s->session_id = unpack_u32(payload + off);
			off += 4;

			const char *name = read_str(payload, payload_len, &off);
			if (!name) { out->count = i; break; }
			copy_bounded(s->app_name, sizeof(s->app_name), name);
			free((char *)name);

			const char *ident = read_str(payload, payload_len, &off);
			if (!ident) { out->count = i; break; }
			copy_bounded(s->app_identity, sizeof(s->app_identity), ident);
			free((char *)ident);

			if (off + 1 > payload_len) { out->count = i; break; }
			uint8_t scount = payload[off++];
			s->surface_count = scount;
			if (s->surface_count > FACADE_FACE_SESSION_SURFACES_MAX)
				s->surface_count = FACADE_FACE_SESSION_SURFACES_MAX;

			for (uint8_t j = 0; j < scount; j++) {
				if (off + 1 > payload_len) break;
				uint8_t sid = payload[off++];
				const char *ft = read_str(payload, payload_len, &off);
				if (!ft) break;
				if (j < s->surface_count) {
					facade_face_surface_info_t *sf = &s->surfaces[j];
					sf->id = sid;
					copy_bounded(sf->face_type, sizeof(sf->face_type), ft);
				}
				free((char *)ft);
				if (off + 2 > payload_len) break;
				uint8_t st = payload[off++];
				uint8_t act = payload[off++];
				if (j < s->surface_count) {
					s->surfaces[j].sm_state = st;
					s->surfaces[j].active = act;
				}
			}
		}

		f->attach_reply_status = out->status;
		f->attach_reply_cmd = CMD_FACE_SESSIONS;
		return;
	}

	/* ATTACH / RELEASE: [u8 status][u8 surface_id][u32 session_id] */
	if (payload_len < 6) {
		f->attach_reply_cmd = cmd;
		f->attach_reply_status = FACADE_FACE_ATTACH_NO_SESSION;
		f->attach_reply_surface = 0;
		f->attach_reply_session = 0;
		return;
	}
	f->attach_reply_status = payload[0];
	f->attach_reply_surface = payload[1];
	f->attach_reply_session = unpack_u32(payload + 2);
	f->attach_reply_cmd = cmd;
}

static void dispatch_cmd(facade_face_conn_t *f, uint8_t cmd,
                         uint32_t session_id, uint32_t surface_id,
                         const uint8_t *payload,
                         uint16_t payload_len) {
	switch (cmd) {
	case CMD_INIT:
		sm_run(&f->sm, FACE_SM_EV_INIT);
		break;

	case CMD_NEW_SURFACE:
		/* Do work first, then transition SM */
		dispatch_surface(f, cmd, session_id, surface_id, payload, payload_len);
		sm_run(&f->sm, FACE_SM_EV_NEW_SURFACE);
		break;

	case CMD_CLOSE:
		dispatch_surface(f, cmd, session_id, surface_id, payload, payload_len);
		sm_run(&f->sm, FACE_SM_EV_CLOSE);
		break;

	case CMD_CLOSE_ACK:
		dispatch_surface(f, cmd, session_id, surface_id, payload, payload_len);
		sm_run(&f->sm, FACE_SM_EV_CLOSE_ACK);
		break;

	case CMD_PROMPT_REOPEN:
	case CMD_HIDE_SURFACE:
	case CMD_SURFACE_GONE:
		dispatch_surface(f, cmd, session_id, surface_id, payload, payload_len);
		break;

	case CMD_CONFIG:
		/* Stylesheet hot-reload — no state change, just fire callback */
		if (payload_len >= 5 && f->on_config) {
			uint8_t dialect = payload[0];
			uint32_t content_len = unpack_u32(payload + 1);
			if (5 + content_len <= payload_len) {
				const char *content = (const char *)(payload + 5);
				f->on_config(session_id, surface_id, dialect, content, content_len, f->config_ud);
			}
		}
		sm_run(&f->sm, FACE_SM_EV_CONFIG);
		break;

	case CMD_VAR_SET:
	case CMD_VAR_GET:
	case CMD_VAR_DELETE:
	case CMD_VAR_LIST:
		/* No SM involvement — data channel */
		dispatch_var(f, cmd, session_id, surface_id, payload, payload_len);
		break;

	case CMD_SIGNAL_SEND:
		/* No SM involvement — data channel */
		dispatch_signal(f, cmd, session_id, surface_id, payload, payload_len);
		break;

	case CMD_FACE_SESSIONS:
	case CMD_FACE_ATTACH:
	case CMD_FACE_RELEASE:
		/* Attach API same-cmd status replies — stage for wait helpers. */
		face_parse_attach_reply(f, cmd, payload, payload_len);
		break;

	case CMD_CAPTURE_REQUEST: {
		log_info("face: CAPTURE_REQUEST for s%u/%u", session_id, surface_id);
		if (f->on_capture)
			f->on_capture(session_id, surface_id, f->capture_ud);
		else
			facade_face_send_capture_image(f, session_id, surface_id, NULL, 0);
		break;
	}

	default:
		log_debug("face: unknown cmd %d", cmd);
		break;
	}
}

/* --- Drain --- */

int drain_cmd(facade_face_conn_t *f) {
	int count = 0;
	struct pollfd pfd = { .fd = ipc_client_get_event_fd(f->conn), .events = POLLIN };
	while (poll(&pfd, 1, 0) > 0) {
		ipc_event_t *evt = ipc_client_read_event(f->conn);
		if (!evt) break;

		if (evt->type == IPC_EVENT_DISCONNECT) {
			log_warn("face: disconnected from FACADED, sm_state=%d", sm_state(&f->sm));
			sm_run(&f->sm, FACE_SM_EV_DISCONNECT);
			ipc_event_free(evt);
			return -1;
		}

		if (evt->type == IPC_EVENT_MSG && evt->len >= WIRE_HEADER_SIZE) {
			const uint8_t *p = (const uint8_t *)evt->data;
			int8_t cmd_raw = (int8_t)p[0];
			if (cmd_raw < 0) {
				log_warn("face: expanded header not yet implemented (cmd=%d)", cmd_raw);
				ipc_event_free(evt);
				continue;
			}
			uint8_t cmd = (uint8_t)cmd_raw;
			uint16_t session_id = (uint16_t)p[1] | ((uint16_t)p[2] << 8);
			uint8_t surface_id = p[3];
			const uint8_t *payload = p + WIRE_HEADER_SIZE;
			uint16_t payload_len = (uint16_t)(evt->len - WIRE_HEADER_SIZE);
			dispatch_cmd(f, cmd, session_id, surface_id,
			             payload, payload_len);
		}

		ipc_event_free(evt);
		count++;
	}
	return count;
}
