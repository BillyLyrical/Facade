/* broker.c */
/* Public facade_broker_* API over the reference broker implementation.
 * Mechanism lives here + session/lifecycle/parse; policy (store, config,
 * blueprint resolution, admin) is supplied by the host. See broker.h
 * and facade/doc/abi.md. */

#define _POSIX_C_SOURCE 200809L
#include "broker.h"
#include "facaded.h"
#include <string.h>
#include <stdio.h>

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
