/* bind.c */
/* App-facing library — core API: connect, send, callbacks, event loop */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <errno.h>

/* --- Pack/unpack --- */

void bind_pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

void bind_pack_u32(uint8_t *buf, uint32_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
	buf[2] = (uint8_t)((val >> 16) & 0xFF);
	buf[3] = (uint8_t)((val >> 24) & 0xFF);
}

uint16_t bind_unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

uint32_t bind_unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

void bind_pack_i16(uint8_t *buf, int16_t val) {
	bind_pack_u16(buf, (uint16_t)val);
}

void bind_pack_i32(uint8_t *buf, int32_t val) {
	bind_pack_u32(buf, (uint32_t)val);
}

int16_t bind_unpack_i16(const uint8_t *buf) {
	return (int16_t)bind_unpack_u16(buf);
}

int32_t bind_unpack_i32(const uint8_t *buf) {
	return (int32_t)bind_unpack_u32(buf);
}

/* --- Value packing --- */

size_t bind_value_size(uint8_t type, const void *val) {
	switch (type) {
	case TAG_INT:    return 8;
	case TAG_FLOAT:  return 8;
	case TAG_BOOL:   return 1;
	case TAG_STRING: return val ? strlen((const char *)val) + 1 : 1;
	default: return 0;
	}
}

void bind_pack_value(uint8_t *buf, uint8_t type, const void *val) {
	switch (type) {
	case TAG_INT: {
		int64_t v = *(const int32_t *)val;
		for (int i = 0; i < 8; i++)
			buf[i] = (uint8_t)((v >> (i * 8)) & 0xFF);
		break;
	}
	case TAG_FLOAT: {
		uint64_t v;
		memcpy(&v, val, 8);
		for (int i = 0; i < 8; i++)
			buf[i] = (uint8_t)((v >> (i * 8)) & 0xFF);
		break;
	}
	case TAG_BOOL:
		buf[0] = *(const uint8_t *)val ? 1 : 0;
		break;
	case TAG_STRING: {
		const char *s = val ? (const char *)val : "";
		uint32_t len = (uint32_t)strlen(s);
		memcpy(buf, s, len);
		buf[len] = '\0';
		break;
	}
	default:
		break;
	}
}

/* --- Message builder --- */

uint8_t *bind_build_msg(uint8_t cmd, uint16_t session, uint8_t surface,
                        const void *extra, uint32_t extra_len,
                        uint32_t *out_len) {
	uint32_t len = WIRE_HEADER_SIZE + extra_len;
	uint8_t *buf = malloc(len);
	if (!buf) { *out_len = 0; return NULL; }
	buf[0] = cmd;
	buf[1] = (uint8_t)(session & 0xFF);
	buf[2] = (uint8_t)((session >> 8) & 0xFF);
	buf[3] = surface;
	if (extra && extra_len > 0)
		memcpy(buf + WIRE_HEADER_SIZE, extra, extra_len);
	*out_len = len;
	return buf;
}

int bind_append_str(uint8_t **buf, uint32_t *len, const char *s) {
	uint16_t slen = s ? (uint16_t)strlen(s) : 0;
	uint8_t *tmp = realloc(*buf, *len + 2 + slen);
	if (!tmp) return -1;
	bind_pack_u16(tmp + *len, slen);
	if (slen > 0)
		memcpy(tmp + *len + 2, s, slen);
	*buf = tmp;
	*len += 2 + slen;
	return 0;
}

int bind_append_u8(uint8_t **buf, uint32_t *len, uint8_t val) {
	uint8_t *tmp = realloc(*buf, *len + 1);
	if (!tmp) return -1;
	tmp[*len] = val;
	*buf = tmp;
	(*len)++;
	return 0;
}

int bind_append_value(uint8_t **buf, uint32_t *len,
                      uint8_t type, const void *val) {
	size_t vlen = bind_value_size(type, val);
	if (vlen == 0) return -1;
	uint8_t *tmp = realloc(*buf, *len + vlen);
	if (!tmp) return -1;
	bind_pack_value(tmp + *len, type, val);
	*buf = tmp;
	*len += vlen;
	return 0;
}

/* --- Surface management --- */

bind_surface_t *bind_surface_find(facade_bind_t *b, uint16_t surface_id) {
	for (int i = 0; i < b->surface_count; i++) {
		if (b->surfaces[i].surface_id == surface_id)
			return &b->surfaces[i];
	}
	return NULL;
}

bind_surface_t *bind_surface_add(facade_bind_t *b, uint16_t surface_id,
                                 ipc_client_t *face_conn) {
	if (b->surface_count >= BIND_MAX_SURFACES) return NULL;

	bind_surface_t *s = &b->surfaces[b->surface_count++];
	memset(s, 0, sizeof(*s));
	s->session_id = b ? (uint16_t)b->session_id : 0;
	s->surface_id = surface_id;
	s->face_conn = face_conn;
	return s;
}

void bind_surface_remove(facade_bind_t *b, uint16_t surface_id) {
	for (int i = 0; i < b->surface_count; i++) {
		if (b->surfaces[i].surface_id == surface_id) {
			bind_var_cache_free(&b->surfaces[i]);
			if (b->surfaces[i].face_conn)
				ipc_client_destroy(b->surfaces[i].face_conn);
			/* Shift remaining surfaces */
			for (int j = i; j < b->surface_count - 1; j++)
				b->surfaces[j] = b->surfaces[j + 1];
			b->surface_count--;
			/* Fix active_surface_idx */
			if (b->active_surface_idx == i)
				b->active_surface_idx = b->surface_count > 0 ? 0 : -1;
			else if (b->active_surface_idx > i)
				b->active_surface_idx--;
			return;
		}
	}
}

/* --- Var cache (per-surface) --- */

void bind_var_cache_update(bind_surface_t *s, const char *name,
                           uint8_t type, const void *val) {
	if (!s || !name) return;

	for (int i = 0; i < s->var_cache_count; i++) {
		if (strcmp(s->var_cache[i].name, name) == 0) {
			free(s->var_cache[i].val);
			s->var_cache[i].type = type;
			s->var_cache[i].origin = BIND_ORIGIN_LIVE;
			size_t vlen = bind_value_size(type, val);
			s->var_cache[i].val = vlen > 0 ? malloc(vlen) : NULL;
			if (s->var_cache[i].val && val)
				bind_pack_value(s->var_cache[i].val, type, val);
			s->var_cache[i].val_len = (uint16_t)vlen;
			return;
		}
	}

	if (s->var_cache_count >= BIND_VAR_CACHE) return;
	var_cache_entry_t *e = &s->var_cache[s->var_cache_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->type = type;
	e->origin = BIND_ORIGIN_LIVE;
	size_t vlen = bind_value_size(type, val);
	e->val = vlen > 0 ? malloc(vlen) : NULL;
	if (e->val && val)
		bind_pack_value(e->val, type, val);
	e->val_len = (uint16_t)vlen;
}

/* Seed from a Var default: enters the value space, is not a change.
 * Never overwrites a live value (live wins on surface change). */
void bind_var_cache_set_default(bind_surface_t *s, const char *name,
                                uint8_t type, const void *val) {
	if (!s || !name) return;

	for (int i = 0; i < s->var_cache_count; i++) {
		if (strcmp(s->var_cache[i].name, name) != 0) continue;
		if (s->var_cache[i].origin == BIND_ORIGIN_LIVE) return;
		free(s->var_cache[i].val);
		s->var_cache[i].type = type;
		s->var_cache[i].origin = BIND_ORIGIN_DEFAULT;
		size_t vlen = bind_value_size(type, val);
		s->var_cache[i].val = vlen > 0 ? malloc(vlen) : NULL;
		if (s->var_cache[i].val && val)
			bind_pack_value(s->var_cache[i].val, type, val);
		s->var_cache[i].val_len = (uint16_t)vlen;
		return;
	}

	if (s->var_cache_count >= BIND_VAR_CACHE) return;
	var_cache_entry_t *e = &s->var_cache[s->var_cache_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->type = type;
	e->origin = BIND_ORIGIN_DEFAULT;
	size_t vlen = bind_value_size(type, val);
	e->val = vlen > 0 ? malloc(vlen) : NULL;
	if (e->val && val)
		bind_pack_value(e->val, type, val);
	e->val_len = (uint16_t)vlen;
}

int facade_bind_get_var(facade_bind_t *b, uint16_t surface_id, const char *name,
                        uint8_t *type, const void **val, uint16_t *val_len,
                        int *origin) {
	bind_surface_t *s = b ? bind_surface_find(b, surface_id) : NULL;
	if (!s || !name) return -1;
	for (int i = 0; i < s->var_cache_count; i++) {
		if (strcmp(s->var_cache[i].name, name) != 0) continue;
		if (type) *type = s->var_cache[i].type;
		if (val) *val = s->var_cache[i].val;
		if (val_len) *val_len = s->var_cache[i].val_len;
		if (origin) *origin = s->var_cache[i].origin;
		return 0;
	}
	return -1;
}

void bind_var_cache_free(bind_surface_t *s) {
	if (!s) return;
	for (int i = 0; i < s->var_cache_count; i++)
		free(s->var_cache[i].val);
	s->var_cache_count = 0;
}

void bind_var_cache_replay(bind_surface_t *s) {
	if (!s || !s->face_conn) return;
	log_info("bind: replaying %d cached vars to surface %u", s->var_cache_count, s->surface_id);
	for (int i = 0; i < s->var_cache_count; i++) {
		var_cache_entry_t *e = &s->var_cache[i];
		uint32_t extra_len = 0;
		uint8_t *extra = NULL;
		/* Preserve origin: a cached default must not replay as a change. */
		uint8_t wire_type = (uint8_t)(e->type |
			(e->origin == BIND_ORIGIN_DEFAULT ? TAG_FLAG_DEFAULT : 0));
		if (bind_append_str(&extra, &extra_len, e->name) < 0) { free(extra); continue; }
		if (bind_append_u8(&extra, &extra_len, wire_type) < 0) { free(extra); continue; }
		if (e->val && e->type != 0) {
			if (bind_append_value(&extra, &extra_len, e->type, e->val) < 0) { free(extra); continue; }
		}
		uint32_t msg_len = 0;
		uint8_t *msg = bind_build_msg(CMD_FACE_VAR, s->session_id, (uint8_t)s->surface_id, extra, extra_len, &msg_len);
		free(extra);
		if (!msg) continue;
		ipc_client_send(s->face_conn, msg, msg_len);
		free(msg);
	}
}

/* Gated-mirror late-join (A3). Framing: CMD_BIND_SNAPSHOT [dest][n] then
 * n × CMD_FACE_VAR. Tricky: broker snap_left accounting is exact — a
 * mid-burst skip desyncs it and later live vars get eaten as snapshot.
 * So pack first, then send the whole burst under send_lock so live
 * mirrors cannot interleave. */
void bind_var_cache_snapshot(facade_bind_t *b, bind_surface_t *s,
                             uint16_t dest_handle) {
	if (!b || !s || !b->conn) return;

	/* Pack first so n is the number we actually send. */
	uint8_t *msgs[BIND_VAR_CACHE];
	uint32_t lens[BIND_VAR_CACHE];
	int n = 0;
	for (int i = 0; i < s->var_cache_count && n < BIND_VAR_CACHE; i++) {
		var_cache_entry_t *e = &s->var_cache[i];
		uint32_t extra_len = 0;
		uint8_t *extra = NULL;
		uint8_t wire_type = (uint8_t)(e->type |
			(e->origin == BIND_ORIGIN_DEFAULT ? TAG_FLAG_DEFAULT : 0));
		if (bind_append_str(&extra, &extra_len, e->name) < 0) { free(extra); continue; }
		if (bind_append_u8(&extra, &extra_len, wire_type) < 0) { free(extra); continue; }
		if (e->val && e->type != 0) {
			if (bind_append_value(&extra, &extra_len, e->type, e->val) < 0) { free(extra); continue; }
		}
		uint8_t *msg = bind_build_msg(CMD_FACE_VAR, s->session_id,
		                             (uint8_t)s->surface_id, extra, extra_len, &lens[n]);
		free(extra);
		if (!msg) continue;
		msgs[n++] = msg;
	}

	uint8_t hdr_ex[4];
	bind_pack_u16(hdr_ex, dest_handle);
	bind_pack_u16(hdr_ex + 2, (uint16_t)n);
	uint32_t hdr_len = 0;
	uint8_t *hdr = bind_build_msg(CMD_BIND_SNAPSHOT, s->session_id,
	                              (uint8_t)s->surface_id, hdr_ex, 4, &hdr_len);
	if (!hdr) {
		for (int i = 0; i < n; i++) free(msgs[i]);
		return;
	}

	log_info("bind: snapshot %d vars surface=%u dest=%u", n, s->surface_id, dest_handle);
	pthread_mutex_lock(&b->send_lock);
	ipc_client_send(b->conn, hdr, hdr_len);
	for (int i = 0; i < n; i++) {
		ipc_client_send(b->conn, msgs[i], lens[i]);
		free(msgs[i]);
	}
	pthread_mutex_unlock(&b->send_lock);
	free(hdr);
}

/* Face-originated var/signal seen on the App channel: copy to the broker
 * so observers get live updates (A1). No-op unless the gate is open. */
void bind_mirror_raw(facade_bind_t *b, bind_surface_t *s,
                     uint8_t cmd, const uint8_t *payload, uint16_t len) {
	if (!b || !s || !b->conn || !s->observer_mirror) return;
	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(cmd, s->session_id, (uint8_t)s->surface_id,
	                             payload, len, &msg_len);
	if (!msg) return;
	pthread_mutex_lock(&b->send_lock);
	ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
}

/* --- Connection --- */

facade_bind_t *facade_bind_connect(const char *facaded_uri) {
	if (!facaded_uri) return NULL;

	facade_bind_t *b = calloc(1, sizeof(*b));
	if (!b) return NULL;

	pthread_mutex_init(&b->send_lock, NULL);
	pthread_mutex_init(&b->recv_lock, NULL);
	b->active_surface_idx = -1;

	b->conn = ipc_client_connect(facaded_uri);
	if (!b->conn) {
		pthread_mutex_destroy(&b->send_lock);
		pthread_mutex_destroy(&b->recv_lock);
		free(b);
		return NULL;
	}

	/* Initialize state machine — start at WAITING_HELLO since we send HELLO immediately */
	sm_init_at(&b->sm, &bind_sm_table[0][0],
	           BIND_SM_STATE_COUNT, BIND_SM_EV_COUNT, b, BIND_SM_WAITING_HELLO);
	sm_set_names(&b->sm, bind_state_names, bind_event_names);

	log_info("bind: connected to %s", facaded_uri);
	return b;
}

void facade_bind_disconnect(facade_bind_t *b) {
	if (!b) return;

	/* Free all surfaces */
	for (int i = 0; i < b->surface_count; i++)
		bind_var_cache_free(&b->surfaces[i]);

	if (b->conn) ipc_client_destroy(b->conn);
	pthread_mutex_destroy(&b->send_lock);
	pthread_mutex_destroy(&b->recv_lock);
	free(b);
	log_info("bind: disconnected");
}

int facade_bind_fd(const facade_bind_t *b) {
	if (!b) return -1;
	if (b->active_surface_idx >= 0 && b->active_surface_idx < b->surface_count) {
		ipc_client_t *fc = b->surfaces[b->active_surface_idx].face_conn;
		if (fc) return ipc_client_get_event_fd(fc);
	}
	return b->conn ? ipc_client_get_event_fd(b->conn) : -1;
}

uint16_t facade_bind_surface_id(const facade_bind_t *b) {
	if (!b || b->active_surface_idx < 0 || b->active_surface_idx >= b->surface_count)
		return 0;
	return b->surfaces[b->active_surface_idx].surface_id;
}

uint32_t facade_bind_surface_count(const facade_bind_t *b) {
	if (!b) return 0;
	return (uint32_t)b->surface_count;
}

uint16_t facade_bind_surface_at(const facade_bind_t *b, int index) {
	if (!b || index < 0 || index >= b->surface_count)
		return 0;
	return b->surfaces[index].surface_id;
}

/* --- Session setup --- */

int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin) {
	if (!b || !b->conn || !app_name) return FACADE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (bind_append_str(&extra, &extra_len, app_name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_u8(&extra, &extra_len, is_admin ? 0x01 : 0x00) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_HELLO, 0, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);

	if (rc == 0) {
		log_debug("bind: HELLO sent, app='%s' admin=%d", app_name, is_admin);
	}
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (bind_append_str(&extra, &extra_len, bp_name_or_text) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_REGISTER, 0, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);

	if (rc == 0) {
		int is_text = bp_name_or_text && strchr(bp_name_or_text, '[');
		if (is_text)
			log_debug("bind: REGISTER sent, blueprint text (%zu bytes)",
			          strlen(bp_name_or_text));
		else
			log_debug("bind: REGISTER sent, bp='%s'",
			          bp_name_or_text ? bp_name_or_text : "(null)");
	}
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

int facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_CLOSE, b->session_id, (uint8_t)surface_id, NULL, 0, &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	log_info("bind: sending CLOSE_SURFACE %u (msg_len=%u)", surface_id, msg_len);
	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	log_info("bind: CLOSE_SURFACE %u send rc=%d", surface_id, rc);
	free(msg);

	if (rc == 0) {
		pthread_mutex_lock(&b->send_lock);
		log_debug("bind: CLOSE removing surface %u (surfaces=%d)", surface_id, b->surface_count);
		bind_surface_remove(b, surface_id);
		log_debug("bind: CLOSE surface removed (surfaces=%d)", b->surface_count);
		pthread_mutex_unlock(&b->send_lock);
	}

	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

int facade_bind_reopen_surface(facade_bind_t *b, uint16_t surface_id,
                               const char *because_text) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;

	const char *text = because_text ? because_text : "";
	size_t tlen = strlen(text);
	if (tlen > 1024) tlen = 1024;

	uint8_t extra[2 + 1024];
	extra[0] = (uint8_t)(tlen & 0xff);
	extra[1] = (uint8_t)((tlen >> 8) & 0xff);
	memcpy(extra + 2, text, tlen);

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_REOPEN_REQUEST, b->session_id, (uint8_t)surface_id,
	                             extra, (uint16_t)(2 + tlen), &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	log_info("bind: REOPEN_REQUEST surface=%u text='%s'", surface_id, text);
	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

int facade_bind_reload(facade_bind_t *b, const char *bp_text) {
	if (!b || !b->conn || !bp_text) return FACADE_BIND_ERR_CONN;

	/* Suppress last_surface / face_crashed / surface_closed during the
	 * transition. Cleared when the first new surface is added (or on
	 * disconnect / register failure). Apps must not close+register by hand. */
	b->reloading = 1;

	/* Snapshot sids first: close_surface mutates b->surfaces[]. */
	uint16_t sids[BIND_MAX_SURFACES];
	int n = 0;
	for (int i = 0; i < b->surface_count && n < BIND_MAX_SURFACES; i++)
		sids[n++] = b->surfaces[i].surface_id;

	for (int i = 0; i < n; i++) {
		facade_bind_close_surface(b, sids[i]);
		log_info("bind: reload closed surface %u", sids[i]);
	}

	int rc = facade_bind_register(b, bp_text);
	if (rc != 0)
		b->reloading = 0;
	return rc;
}

int facade_bind_set_surface(facade_bind_t *b, uint16_t surface_id) {
	if (!b) return FACADE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->send_lock);
	for (int i = 0; i < b->surface_count; i++) {
		if (b->surfaces[i].surface_id == surface_id) {
			b->active_surface_idx = i;
			pthread_mutex_unlock(&b->send_lock);
			return 0;
		}
	}
	pthread_mutex_unlock(&b->send_lock);
	return FACADE_BIND_ERR_CONN;
}

/* --- Callbacks --- */

int facade_bind_on_signal(facade_bind_t *b, const char *name,
                          facade_signal_fn fn, void *ud) {
	if (!b || !name || !fn) return FACADE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->recv_lock);
	if (b->signal_count >= BIND_MAX_SIGNALS) {
		pthread_mutex_unlock(&b->recv_lock);
		/* Silent drop here cost groucho its Network/Log tabs — always say so. */
		log_warn("bind: signal table full (%d), dropping '%s'",
		         BIND_MAX_SIGNALS, name);
		return FACADE_BIND_ERR_NOMEM;
	}

	bind_signal_entry_t *e = &b->signals[b->signal_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->fn = fn;
	e->ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_var(facade_bind_t *b, const char *name,
                       facade_var_fn fn, void *ud) {
	if (!b || !name || !fn) return FACADE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->recv_lock);
	if (b->var_count >= BIND_MAX_VARS) {
		pthread_mutex_unlock(&b->recv_lock);
		return FACADE_BIND_ERR_NOMEM;
	}

	bind_var_entry_t *e = &b->vars[b->var_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->fn = fn;
	e->ud = ud;
	e->is_catchall = 0;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_var_all(facade_bind_t *b, facade_var_fn fn, void *ud) {
	if (!b || !fn) return FACADE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->recv_lock);
	if (b->var_count >= BIND_MAX_VARS) {
		pthread_mutex_unlock(&b->recv_lock);
		return FACADE_BIND_ERR_NOMEM;
	}

	bind_var_entry_t *e = &b->vars[b->var_count++];
	e->name[0] = '\0';
	e->fn = fn;
	e->ud = ud;
	e->is_catchall = 1;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_face_crashed(facade_bind_t *b,
                                facade_face_crashed_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_face_crashed = fn;
	b->face_crashed_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_disconnected(facade_bind_t *b,
                                facade_disconnected_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_disconnected = fn;
	b->disconnected_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

/* Typed admin ACK/NACK (CMD_STATE_ACK). bind_recv dispatches here when
 * registered; otherwise the raw frame falls through to on_state. */
int facade_bind_on_ack(facade_bind_t *b, facade_ack_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_ack = fn;
	b->ack_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_state(facade_bind_t *b, facade_state_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_state = fn;
	b->state_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

/* --- Send to specific surface --- */

int bind_send_to_surface(facade_bind_t *b, uint16_t surface_id,
                         uint8_t cmd, const char *name,
                         uint8_t val_type, const void *val) {
	bind_surface_t *s = b ? bind_surface_find(b, surface_id) : NULL;
	if (!s) return FACADE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (bind_append_str(&extra, &extra_len, name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_u8(&extra, &extra_len, val_type) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (val && val_type != 0) {
		if (bind_append_value(&extra, &extra_len, val_type, val) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(cmd, b->session_id, (uint8_t)surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	/* N2 remote face: face_conn NULL → send on bind socket (facaded → peer).
	 * Gated-mirror (A1): with observers present, also copy to the broker so
	 * it can fan-out to observer FACE sockets. Seat path stays direct. */
	if (b) pthread_mutex_lock(&b->send_lock);
	int rc = 0;
	int sent = 0;
	if (s->face_conn) {
		rc = ipc_client_send(s->face_conn, msg, msg_len);
		sent = 1;
	}
	if (rc == 0 && b && b->conn && (!s->face_conn || s->observer_mirror)) {
		rc = ipc_client_send(b->conn, msg, msg_len);
		sent = 1;
	}
	if (b) pthread_mutex_unlock(&b->send_lock);
	free(msg);
	if (!sent) return FACADE_BIND_ERR_CONN;
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

int facade_bind_send_signal_to(facade_bind_t *b, uint16_t surface_id,
                                const char *name, uint8_t type, const void *val) {
	return bind_send_to_surface(b, surface_id, CMD_FACE_SIGNAL, name, type, val);
}

int facade_bind_send_var_to(facade_bind_t *b, uint16_t surface_id,
                             const char *name, uint8_t type, const void *val) {
	bind_surface_t *s = b ? bind_surface_find(b, surface_id) : NULL;
	if (s) bind_var_cache_update(s, name, type, val);
	int rc = bind_send_to_surface(b, surface_id, CMD_FACE_VAR, name, type, val);
	return rc;
}

/* --- Typed convenience wrappers --- */

int facade_bind_send_signal_string_to(facade_bind_t *b, uint16_t surface_id,
                                       const char *name, const char *val) {
	return facade_bind_send_signal_to(b, surface_id, name, TAG_STRING, val);
}

int facade_bind_send_signal_int_to(facade_bind_t *b, uint16_t surface_id,
                                    const char *name, int32_t val) {
	return facade_bind_send_signal_to(b, surface_id, name, TAG_INT, &val);
}

int facade_bind_send_signal_float_to(facade_bind_t *b, uint16_t surface_id,
                                      const char *name, double val) {
	return facade_bind_send_signal_to(b, surface_id, name, TAG_FLOAT, &val);
}

int facade_bind_send_signal_none_to(facade_bind_t *b, uint16_t surface_id,
                                     const char *name) {
	return facade_bind_send_signal_to(b, surface_id, name, 0, NULL);
}

int facade_bind_send_var_string_to(facade_bind_t *b, uint16_t surface_id,
                                    const char *name, const char *val) {
	return facade_bind_send_var_to(b, surface_id, name, TAG_STRING, val);
}

int facade_bind_send_var_int_to(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, int32_t val) {
	return facade_bind_send_var_to(b, surface_id, name, TAG_INT, &val);
}

int facade_bind_send_var_float_to(facade_bind_t *b, uint16_t surface_id,
                                   const char *name, double val) {
	return facade_bind_send_var_to(b, surface_id, name, TAG_FLOAT, &val);
}

int facade_bind_send_var_bool_to(facade_bind_t *b, uint16_t surface_id,
                                  const char *name, int val) {
	uint8_t bv = val ? 1 : 0;
	return facade_bind_send_var_to(b, surface_id, name, TAG_BOOL, &bv);
}

/* --- Shutdown request (for testing harness) --- */

int facade_bind_send_shutdown(facade_bind_t *b) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_SHUTDOWN, 0, 0, NULL, 0, &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

/* --- Quit session --- */

int facade_bind_quit(facade_bind_t *b) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_QUIT, 0, 0, NULL, 0, &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

/* --- Surface-closed callback --- */

int facade_bind_on_surface_closed(facade_bind_t *b, facade_surface_closed_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_surface_closed = fn;
	b->surface_closed_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_surface_ready(facade_bind_t *b, facade_surface_ready_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_surface_ready = fn;
	b->surface_ready_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_capture(facade_bind_t *b, facade_capture_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_capture = fn;
	b->capture_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_on_capture_text(facade_bind_t *b, facade_capture_text_fn fn, void *ud) {
	if (!b) return FACADE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_capture_text = fn;
	b->capture_text_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int facade_bind_capture_surface(facade_bind_t *b, uint16_t surface_id) {
	bind_surface_t *s = b ? bind_surface_find(b, surface_id) : NULL;
	if (!s || !s->face_conn) return FACADE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_CAPTURE_REQUEST, b->session_id, (uint8_t)surface_id,
	                             NULL, 0, &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	if (b) pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(s->face_conn, msg, msg_len);
	if (b) pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

int facade_bind_capture_text(facade_bind_t *b, uint16_t surface_id) {
	bind_surface_t *s = b ? bind_surface_find(b, surface_id) : NULL;
	if (!s || !s->face_conn) return FACADE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_CAPTURE_TEXT_REQUEST, b->session_id, (uint8_t)surface_id,
	                             NULL, 0, &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	if (b) pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(s->face_conn, msg, msg_len);
	if (b) pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

/* --- Event loop --- */

int facade_bind_poll(facade_bind_t *b, int timeout_ms) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;
	/* C2: no nested receive pump from a callback (checked before recv_lock
	 * so we fail cleanly instead of deadlocking on a non-recursive mutex). */
	if (b->in_drain) {
		log_error("bind: nested facade_bind_poll rejected");
		return FACADE_BIND_ERR_REENTRANT;
	}

	struct pollfd fds[1 + BIND_MAX_SURFACES];
	int nfds = 0;

	fds[nfds].fd = ipc_client_get_event_fd(b->conn);
	fds[nfds].events = POLLIN;
	nfds++;

	for (int i = 0; i < b->surface_count; i++) {
		if (b->surfaces[i].face_conn) {
			fds[nfds].fd = ipc_client_get_event_fd(b->surfaces[i].face_conn);
			fds[nfds].events = POLLIN;
			nfds++;
		}
	}

	int n = poll(fds, nfds, timeout_ms);
	if (n < 0) {
		if (errno == EINTR) return 0;
		return FACADE_BIND_ERR_RECV;
	}
	if (n == 0) return 0;

	int result = 0;

	pthread_mutex_lock(&b->recv_lock);
	b->in_drain = 1;

	if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
		int rc = bind_recv_one(b, b->conn);
		if (rc < 0) result = rc;
	}

	for (int i = 1; i < nfds; i++) {
		if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
			/* Find which surface this fd belongs to */
			for (int j = 0; j < b->surface_count; j++) {
				if (b->surfaces[j].face_conn &&
				    ipc_client_get_event_fd(b->surfaces[j].face_conn) == fds[i].fd) {
					int rc = bind_recv_one(b, b->surfaces[j].face_conn);
					if (rc < 0) result = rc;
					break;
				}
			}
		}
	}

	b->in_drain = 0;
	pthread_mutex_unlock(&b->recv_lock);
	return result;
}

/* --- Drain --- */

int facade_bind_drain(facade_bind_t *b) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;
	/* C2: nested drain from a callback — see facade_bind_poll */
	if (b->in_drain) {
		log_error("bind: nested facade_bind_drain rejected");
		return FACADE_BIND_ERR_REENTRANT;
	}

	int count = 0;
	int more = 1;

	pthread_mutex_lock(&b->recv_lock);
	b->in_drain = 1;

	while (more) {
		more = 0;

		struct pollfd pfd = { .fd = ipc_client_get_event_fd(b->conn), .events = POLLIN };
		while (poll(&pfd, 1, 0) > 0) {
			int rc = bind_recv_one(b, b->conn);
			if (rc < 0) {
				b->in_drain = 0;
				pthread_mutex_unlock(&b->recv_lock);
				return rc;
			}
			count++;
			more = 1;
		}

		for (int i = 0; i < b->surface_count; i++) {
			if (b->surfaces[i].face_conn) {
				struct pollfd pfd2 = { .fd = ipc_client_get_event_fd(b->surfaces[i].face_conn), .events = POLLIN };
				while (poll(&pfd2, 1, 0) > 0) {
					int rc = bind_recv_one(b, b->surfaces[i].face_conn);
					if (rc < 0) {
						b->in_drain = 0;
						pthread_mutex_unlock(&b->recv_lock);
						return rc;
					}
					count++;
					more = 1;
				}
			}
		}
	}

	b->in_drain = 0;
	pthread_mutex_unlock(&b->recv_lock);
	return count;
}

/* --- Error --- */

const char *facade_bind_error_string(int err) {
	switch (err) {
	case FACADE_BIND_ERR_CONN:      return "connection failed";
	case FACADE_BIND_ERR_SEND:      return "send failed";
	case FACADE_BIND_ERR_RECV:      return "recv failed";
	case FACADE_BIND_ERR_PROTO:     return "protocol error";
	case FACADE_BIND_ERR_NOMEM:     return "out of memory";
	case FACADE_BIND_ERR_REENTRANT: return "nested poll/drain from callback";
	default:                        return "unknown error";
	}
}
