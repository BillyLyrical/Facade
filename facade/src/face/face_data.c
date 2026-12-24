/* face_data.c */
/* App channel: accept apps, recv signals/vars from apps */

#include "face_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Dispatch app messages --- */

static void dispatch_app(facade_face_conn_t *f, int client_handle,
                         const void *data, size_t len) {
	if (!data || len < WIRE_HEADER_SIZE) return;

	const uint8_t *p = (const uint8_t *)data;
	uint8_t cmd = p[0];
	if (cmd == CMD_EXPANDED) {
		log_warn("face: expanded frame (sasquatch), not mine");
		return;
	}
	if (cmd == CMD_RELAY) {
		log_warn("face: relay frame (dexterity), not mine");
		return;
	}
	if (cmd >= 0xE0) {
		log_error("face: private/unassigned cmd 0x%02X "
		          "(zone 0xE0-0xFE is unowned)", cmd);
		return;
	}
	uint16_t session_id = (uint16_t)p[1] | ((uint16_t)p[2] << 8);
	uint8_t surface_id = p[3];
	(void)session_id;
	const uint8_t *payload = p + WIRE_HEADER_SIZE;
	uint16_t payload_len = (uint16_t)(len - WIRE_HEADER_SIZE);

	switch (cmd) {
	case CMD_FACE_SIGNAL: {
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
	case CMD_FACE_VAR: {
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

		/* Session-scoped fan-out — every binding of this var. */
		face_bind_dispatch_var(f, session_id, name, val_type, val, val_len);
		break;
	}
	case CMD_CAPTURE_REQUEST:
		/* App asks its face for pixels (acme screenshot / LLM look loop). */
		face_handle_capture_request(f, session_id, surface_id);
		break;
	case CMD_CAPTURE_TEXT_REQUEST:
		/* Same loop, text side — plain grid, no ANSI. */
		face_handle_capture_text_request(f, session_id, surface_id);
		break;
	default:
		log_debug("face: unknown cmd %d from client %d", cmd, client_handle);
		break;
	}
}

/* --- Drain --- */

int drain_data(facade_face_conn_t *f) {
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
			log_info("face: app %d disconnected, sm_state=%d", evt->client_handle, sm_state(&f->sm));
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
