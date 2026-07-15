/* face_data.c */
/* App channel: accept apps, recv signals/vars from apps */

#include "face_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Dispatch app messages --- */

static void dispatch_app(masque_face_conn_t *f, int client_handle,
                         const void *data, size_t len) {
	if (!data || len < WIRE_HEADER_SIZE) return;

	const uint8_t *p = (const uint8_t *)data;
	uint8_t type = p[0];
	int32_t session_id = (int32_t)((uint32_t)p[1] | ((uint32_t)p[2] << 8) |
	                                ((uint32_t)p[3] << 16) | ((uint32_t)p[4] << 24));
	int16_t surface_id = (int16_t)((uint16_t)p[5] | ((uint16_t)p[6] << 8));
	uint8_t sub = p[7];
	(void)session_id;
	const uint8_t *payload = p + WIRE_HEADER_SIZE;
	uint16_t payload_len = (uint16_t)(len - WIRE_HEADER_SIZE);

	switch (type) {
	case CMD_FACE:
	switch (sub) {
	case SUB_FACE_SIGNAL: {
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
			f->on_signal((uint32_t)surface_id, name, val_type, val, val_len, f->signal_ud);
		break;
	}
	case SUB_FACE_VAR: {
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

		/* Lookup binding by var name */
		uint32_t sid = (uint32_t)(surface_id > 0 ? surface_id : -surface_id);
		face_surface_t *s = face_surface_lookup(f, sid);
		if (s) {
			uint32_t h = var_hash_fn(name);
			uint32_t idx = s->var_hash_head[h];
			while (idx != UINT32_MAX) {
				if (strcmp(s->bindings[idx].var_name, name) == 0) {
					if (f->on_var) {
						f->on_var(sid, s->bindings[idx].node_id,
						          s->bindings[idx].prop_key, val_type,
						          val, val_len, f->var_ud);
					}
					return;
				}
				idx = s->var_hash_next[idx];
			}
			log_debug("face: var '%s' not bound (surface=%u, bindings=%u)",
			          name, sid, s->binding_count);
			break;
		}
		break;
	}
	default:
		log_debug("face: unknown CMD_FACE sub %d from client %d", sub, client_handle);
		break;
	}
	break;

	default:
		log_debug("face: unknown msg type %d sub %d from client %d len=%zu", type, sub, client_handle, len);
		break;
	}
}

/* --- Drain --- */

int drain_data(masque_face_conn_t *f) {
	int count = 0;
	struct pollfd pfd = { .fd = ipc_server_get_event_fd(f->app_srv), .events = POLLIN };
	while (poll(&pfd, 1, 0) > 0) {
		ipc_event_t *evt = ipc_server_read_event(f->app_srv);
		if (!evt) break;

		switch (evt->type) {
		case IPC_EVENT_CONNECT:
			log_debug("face: app %d connected", evt->client_handle);
			if (f->app_count < 64)
				f->app_handles[f->app_count++] = evt->client_handle;
			break;
		case IPC_EVENT_DISCONNECT:
			log_debug("face: app %d disconnected", evt->client_handle);
			for (int i = 0; i < f->app_count; i++) {
				if (f->app_handles[i] == evt->client_handle) {
					f->app_handles[i] = f->app_handles[--f->app_count];
					break;
				}
			}
			break;
		case IPC_EVENT_MSG:
			dispatch_app(f, evt->client_handle, evt->data, evt->len);
			break;
		}

		ipc_event_free(evt);
		count++;
	}
	return count;
}
