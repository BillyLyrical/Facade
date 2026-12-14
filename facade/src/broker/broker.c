/* broker.c */
/* Public facade_broker_* API over the reference broker implementation.
 * Mechanism lives here + session/lifecycle/parse; policy (store, config,
 * blueprint resolution, admin) is supplied by the host. See broker.h
 * and facade/doc/abi.md. */

#define _POSIX_C_SOURCE 200809L
#include "broker.h"
#include "facaded.h"
#include "session/session.h"
#include "lifecycle/teardown.h"
#include "../com/message.h"
#include "../log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

unsigned facade_broker_spec_year(void) {
	return FACADE_BROKER_SPEC_YEAR;
}

/* facaded_create wants bare socket paths (no scheme). */
static const char *strip_unix(const char *uri, char *buf, size_t n) {
	if (uri && strncmp(uri, "unix://", 7) == 0) {
		snprintf(buf, n, "%s", uri + 7);
		return buf;
	}
	return uri;
}

facade_broker_t *facade_broker_create(const facade_broker_config_t *cfg) {
	/* Single ABI version today: require the full struct. On the first
	 * spec-year growth this becomes "accept any cb_size >= known prefix". */
	if (!cfg || cfg->cb_size < sizeof(facade_broker_config_t))
		return NULL;
	if (!cfg->bind_uri || !cfg->face_uri)
		return NULL;

	char bind_path[512], face_path[512];
	const char *bp = strip_unix(cfg->bind_uri, bind_path, sizeof(bind_path));
	const char *fp = strip_unix(cfg->face_uri, face_path, sizeof(face_path));

	facaded_t *m = facaded_create(bp, fp);
	if (!m) return NULL;

	m->ops = cfg->ops;
	m->close_grace_ms = cfg->close_grace_ms;
	m->prompt_grace_ms = cfg->prompt_grace_ms;
	m->face_kill_ms = cfg->face_kill_ms;
	return (facade_broker_t *)m;
}

int facade_broker_start(facade_broker_t *b) {
	return facaded_start((facaded_t *)b);
}

int facade_broker_poll(facade_broker_t *b, int timeout_ms) {
	return facaded_poll((facaded_t *)b, timeout_ms);
}

void facade_broker_stop(facade_broker_t *b) {
	facaded_stop((facaded_t *)b);
}

void facade_broker_free(facade_broker_t *b) {
	facaded_free((facaded_t *)b);
}

int facade_broker_bind_fd(const facade_broker_t *b) {
	return facaded_bind_fd((const facaded_t *)b);
}

int facade_broker_face_fd(const facade_broker_t *b) {
	return facaded_face_fd((const facaded_t *)b);
}

/* --- Host support (policy callbacks) --- */

int facade_broker_send(facade_broker_t *b, int handle,
                       const void *frame, uint16_t len) {
	facaded_t *m = (facaded_t *)b;
	if (!m || !m->bind_srv || !frame) return -1;
	return ipc_server_send(m->bind_srv, handle, frame, len);
}

int facade_broker_client_is_admin(const facade_broker_t *b, int handle) {
	const facaded_t *m = (const facaded_t *)b;
	if (!m) return 0;
	for (uint32_t i = 0; i < m->session_count; i++)
		if (m->sessions[i].app_handle == handle && handle != 0)
			return m->sessions[i].is_admin;
	return 0;
}

int facade_broker_switch_face(facade_broker_t *b, const char *face_type,
                              const char *app_filter) {
	return session_switch_face((facaded_t *)b, face_type, app_filter);
}

int facade_broker_reload_surface(facade_broker_t *b, uint32_t session_id,
                                 uint32_t surface_id) {
	facaded_t *m = (facaded_t *)b;
	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf || sm_state(&surf->sm) != SURFACE_RUNNING) return -1;
	if (!face_find(m, surf->face_type)) return -1;
	surf->replace_reason = REASON_HOT_RELOAD;
	free(surf->switch_face_type);
	surf->switch_face_type = NULL; /* same face */
	return sm_run(&surf->sm, SURFACE_EV_REPLACE);
}

int facade_broker_close_surface(facade_broker_t *b, uint32_t session_id,
                                uint32_t surface_id, uint8_t reason) {
	facaded_t *m = (facaded_t *)b;
	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf) return -1;

	facade_session_t *s = surf->session;
	surf->close_reason = reason;
	lifecycle_surface_teardown(m, s, surf, TEARDOWN_ADMIN_CLOSE);

	/* Preserve existing app-visible behaviour for admin close. */
	if (s) {
		msg_buf_t msg = msg_begin(CMD_FACE_CRASHED, 0, 0);
		msg_send(m->bind_srv, s->app_handle, &msg);
	}
	return 0;
}

int facade_broker_declare_vars(facade_broker_t *b, int handle,
                               const uint8_t *payload, uint16_t len,
                               int is_exposed) {
	return facaded_handle_declare_vars((facaded_t *)b, handle,
	                                   payload, len, is_exposed);
}

void facade_broker_style_push(facade_broker_t *b, const char *face_id,
                              const char *app_identity) {
	surface_style_push_matching((facaded_t *)b, face_id, app_identity);
}
