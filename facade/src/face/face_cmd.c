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
	for (uint32_t i = 0; i < FACE_VAR_HASH_SIZE; i++)
		s->var_hash_head[i] = UINT32_MAX;

	uint32_t h = surface_hash_fn(session_id, surface_id);
	s->hash_next = f->surface_hash[h];
	f->surface_hash[h] = s;

	log_debug("face: surface s%u/%u created", session_id, surface_id);
	return s;
}

/* --- Var hash --- */

uint32_t var_hash_fn(const char *name) {
	uint32_t h = 0;
	for (const char *p = name; *p; p++)
		h = h * 31 + (uint8_t)*p;
	return h % FACE_VAR_HASH_SIZE;
}

void face_var_hash_insert(face_surface_t *s, uint32_t binding_idx) {
	const char *name = s->bindings[binding_idx].var_name;
	uint32_t h = var_hash_fn(name);
	s->var_hash_next[binding_idx] = s->var_hash_head[h];
	s->var_hash_head[h] = binding_idx;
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
			s->binding_count = 0;

			for (uint32_t i = 0; i < FACE_VAR_HASH_SIZE; i++)
				s->var_hash_head[i] = UINT32_MAX;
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

		face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
		if (!s) break;

		uint32_t h = var_hash_fn(name);
		uint32_t idx = s->var_hash_head[h];
		while (idx != UINT32_MAX) {
			if (strcmp(s->bindings[idx].var_name, name) == 0) {
				if (f->on_var) {
					f->on_var(session_id, surface_id, s->bindings[idx].node_id,
					          s->bindings[idx].prop_key, val_type,
					          val, val_len, f->var_ud);
				}
				return;
			}
			idx = s->var_hash_next[idx];
		}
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
