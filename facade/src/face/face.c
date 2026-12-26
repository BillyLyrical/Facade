/* face.c */
/* Core: connect, poll, drain, surface mgmt, send, binding table */

#define _POSIX_C_SOURCE 200809L
#include "face_internal.h"
#include "../log.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static size_t value_size(uint8_t type, const void *val) {
	switch (type) {
	case TAG_INT:    return 8;
	case TAG_FLOAT:  return 8;
	case TAG_BOOL:   return 1;
	case TAG_STRING: return val ? strlen((const char *)val) + 1 : 1;
	default: return 0;
	}
}

static void pack_value(uint8_t *buf, uint8_t type, const void *val) {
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

static int append_str(uint8_t **buf, uint32_t *len, const char *s) {
	uint16_t slen = s ? (uint16_t)strlen(s) : 0;
	uint8_t *tmp = realloc(*buf, *len + 2 + slen);
	if (!tmp) return -1;
	pack_u16(tmp + *len, slen);
	if (slen > 0)
		memcpy(tmp + *len + 2, s, slen);
	*buf = tmp;
	*len += 2 + slen;
	return 0;
}

static int append_u8(uint8_t **buf, uint32_t *len, uint8_t val) {
	uint8_t *tmp = realloc(*buf, *len + 1);
	if (!tmp) return -1;
	tmp[*len] = val;
	*buf = tmp;
	(*len)++;
	return 0;
}

static int append_value(uint8_t **buf, uint32_t *len,
                        uint8_t type, const void *val) {
	size_t vlen = value_size(type, val);
	if (vlen == 0) return -1;
	uint8_t *tmp = realloc(*buf, *len + vlen);
	if (!tmp) return -1;
	pack_value(tmp + *len, type, val);
	*buf = tmp;
	*len += vlen;
	return 0;
}

static uint8_t *build_msg(uint8_t cmd, uint16_t session,
                          uint8_t surface,
                          const void *extra, uint32_t extra_len,
                          uint32_t *out_len) {
	uint32_t len = WIRE_HEADER_SMALL + extra_len;
	uint8_t *buf = malloc(len);
	if (!buf) { *out_len = 0; return NULL; }
	buf[0] = cmd;
	pack_u16(buf + 1, session);
	buf[3] = surface;
	if (extra && extra_len > 0)
		memcpy(buf + WIRE_HEADER_SMALL, extra, extra_len);
	*out_len = len;
	return buf;
}

/* --- Connection --- */

facade_face_conn_t *facade_face_connect(const char *facaded_uri, uint32_t session_id) {
	if (!facaded_uri) return NULL;

	facade_face_conn_t *f = calloc(1, sizeof(*f));
	if (!f) return NULL;

	f->conn = ipc_client_connect(facaded_uri);
	if (!f->conn) { free(f); return NULL; }

	f->session_id = session_id;
	pthread_mutex_init(&f->send_lock, NULL);
	pthread_mutex_init(&f->recv_lock, NULL);

	/* Initialize state machine — start at WAITING since connection is established */
	sm_init_at(&f->sm, &face_sm_table[0][0],
	           FACE_SM_STATE_COUNT, FACE_SM_EV_COUNT, f, FACE_SM_WAITING);
	sm_set_names(&f->sm, face_state_names, face_event_names);

	for (uint32_t i = 0; i < FACE_SURFACE_HASH_SIZE; i++)
		f->surface_hash[i] = NULL;

	log_info("face: connected to %s, session=%u", facaded_uri, session_id);
	return f;
}

void facade_face_disconnect(facade_face_conn_t *f) {
	if (!f) return;
	if (f->app_srv) ipc_server_destroy(f->app_srv);
	if (f->conn) ipc_client_destroy(f->conn);
	pthread_mutex_destroy(&f->send_lock);
	pthread_mutex_destroy(&f->recv_lock);
	free(f->listen_uri);
	free(f->cap_widgets);
	free(f->cap_props);
	free(f);
	log_info("face: disconnected");
}

int facade_face_fd(const facade_face_conn_t *f) {
	return f && f->conn ? ipc_client_get_event_fd(f->conn) : -1;
}

/* --- Lifecycle --- */

/* --- Socket home policy (P1-P6): $FACADE_HOME/sock/ --- */
/* Local copy of the home rule (face lib does not link admin/config). */
static const char *face_home(void) {
	const char *h = getenv("FACADE_HOME");
	if (h && *h) return h;
	const char *home = getenv("HOME");
	static char buf[512];
	snprintf(buf, sizeof(buf), "%s/.facade", home ? home : "/tmp");
	return buf;
}

static unsigned face_nonce(void) {
	unsigned n = 0;
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd >= 0) {
		unsigned char b[2];
		if (read(fd, b, 2) == 2)
			n = ((unsigned)b[0] << 8) | b[1];
		close(fd);
	}
	if (!n) {
		static unsigned seq;
		n = (unsigned)getpid() ^ (unsigned)time(NULL) ^ (seq += 0x9E37u);
	}
	return n & 0xFFFFu;
}

/* Last app-channel path (fs, no scheme). Tied to process lifetime so a
 * normal exit (atexit) still unlinks even if disconnect was skipped.
 * SIGKILL cannot run this — facaded sweeps stale socks on startup. */
static char face_listen_fs[512];

static void face_listen_atexit(void) {
	if (face_listen_fs[0]) {
		unlink(face_listen_fs);
		face_listen_fs[0] = '\0';
	}
}

int facade_face_listen_uri(char *buf, size_t cap,
                           const char *stem, uint32_t session_id) {
	if (!buf || cap < 16) return -1;
	if (!stem || !*stem) stem = "face";

	char sockdir[512];
	snprintf(sockdir, sizeof(sockdir), "%s/sock", face_home());
	/* P5: sock dir is user-only. Create if needed; do not widen. */
	if (mkdir(sockdir, 0700) != 0 && errno != EEXIST) {
		log_error("face: cannot mkdir %s: %s", sockdir, strerror(errno));
		return -1;
	}

	int n = snprintf(buf, cap, "unix://%s/%s-%u-%04x.sock",
	                 sockdir, stem, (unsigned)session_id, face_nonce());
	if (n < 0 || (size_t)n >= cap) return -1;
	return 0;
}

int facade_face_hello(facade_face_conn_t *f, const char *listen_uri_or_stem) {
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;

	char composed[512];
	const char *listen_uri = listen_uri_or_stem;
	if (!listen_uri || !strchr(listen_uri, ':')) {
		/* Bare stem (or NULL) — compose under $FACADE_HOME/sock/. */
		if (facade_face_listen_uri(composed, sizeof(composed),
		                           listen_uri_or_stem, f->session_id) != 0)
			return FACADE_FACE_ERR_CONN;
		listen_uri = composed;
	}

	/* Create app listener */
	f->app_srv = ipc_server_init(listen_uri, 0);
	if (!f->app_srv) return FACADE_FACE_ERR_CONN;

	/* Track fs path for atexit tidy-up (covers exit without disconnect). */
	if (!strncmp(listen_uri, "unix://", 7))
		snprintf(face_listen_fs, sizeof(face_listen_fs), "%s", listen_uri + 7);
	else
		face_listen_fs[0] = '\0';
	atexit(face_listen_atexit);

	f->listen_uri = strdup(listen_uri);

	/* Send FACE_HELLO: session_id + URI */
	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	uint8_t *tmp = malloc(4);
	if (!tmp) return FACADE_FACE_ERR_NOMEM;
	pack_u32(tmp, f->session_id);
	extra = tmp;
	extra_len = 4;

	if (append_str(&extra, &extra_len, listen_uri) < 0) { free(extra); return FACADE_FACE_ERR_NOMEM; }

	/* Append style dialect priorities */
	if (append_u8(&extra, &extra_len, f->style_dialect_count) < 0) { free(extra); return FACADE_FACE_ERR_NOMEM; }
	for (uint8_t i = 0; i < f->style_dialect_count; i++) {
		if (append_u8(&extra, &extra_len, f->style_dialects[i]) < 0) { free(extra); return FACADE_FACE_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_FACE_HELLO, 0, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	if (rc == 0)
		log_info("face: FACE_HELLO sent, uri='%s'", listen_uri);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

/* --- Per-surface attach table (multi-surface) ---
 * A single FACE connection serves many (session, surface) pairs. The old
 * scalar `observing` flag was wrong whenever a conn observed one surface and
 * seated another. Keyed by the pair; FACE_READY gate looks up the message. */

static int face_attach_find(facade_face_conn_t *f, uint32_t session_id,
                            uint8_t surface_id)
{
	if (!f) return -1;
	for (uint8_t i = 0; i < f->attach_count; i++)
		if (f->attaches[i].session_id == session_id &&
		    f->attaches[i].surface_id == surface_id)
			return (int)i;
	return -1;
}

static void face_attach_set(facade_face_conn_t *f, uint32_t session_id,
                            uint8_t surface_id, uint8_t mode)
{
	if (!f) return;
	int i = face_attach_find(f, session_id, surface_id);
	if (i < 0) {
		if (f->attach_count >= FACE_MAX_ATTACHES) {
			log_warn("face: attach table full (max %d) s%u/%u",
			         FACE_MAX_ATTACHES, session_id, surface_id);
			return;
		}
		i = (int)f->attach_count++;
	}
	f->attaches[i].session_id = session_id;
	f->attaches[i].surface_id = surface_id;
	f->attaches[i].mode = mode;
}

static void face_attach_clear(facade_face_conn_t *f, uint32_t session_id,
                              uint8_t surface_id)
{
	int i = face_attach_find(f, session_id, surface_id);
	if (i < 0) return;
	for (uint8_t j = (uint8_t)i + 1; j < f->attach_count; j++)
		f->attaches[j - 1] = f->attaches[j];
	f->attach_count--;
}

static int face_attach_is_observer(facade_face_conn_t *f, uint32_t session_id,
                                   uint8_t surface_id)
{
	int i = face_attach_find(f, session_id, surface_id);
	return i >= 0 && f->attaches[i].mode == FACADE_FACE_ATTACH_OBSERVE;
}

int facade_face_ready(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	/* Per-surface: only swallow FACE_READY when THIS pair is an OBSERVE
	 * attach. Observers must not complete seat REPLACE / re-OK a RUNNING
	 * surface — but a seat attach on another pair must proceed. */
	if (f && face_attach_is_observer(f, session_id, (uint8_t)surface_id))
		return 0;
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;

	uint32_t msg_len = 0;
	/* Topology A: both session and surface go on the wire. */
	uint8_t *msg = build_msg(CMD_FACE_READY, session_id, (uint8_t)surface_id, NULL, 0, &msg_len);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

/* send_to_apps lives further down (Send section). */
static int send_to_apps(facade_face_conn_t *f, uint8_t cmd,
                        uint16_t session_id, uint16_t surface_id,
                        const char *name, uint8_t val_type, const void *val);

/* --- Binding initial paint: live ?? default -----------------------
 * Face gets on_var for both (paint). The app value space gets a seed
 * only for defaults, tagged TAG_FLAG_DEFAULT so bind_recv caches it
 * without firing app on_var — a default is not a change. */
void face_apply_initial_values(facade_face_conn_t *f,
                               uint32_t session_id, uint32_t surface_id)
{
	face_bind_session_t *bs = face_bind_session_lookup(f, session_id);
	if (!bs) return;

	for (uint32_t i = 0; i < bs->binding_count; i++) {
		struct face_binding *b = &bs->bindings[i];
		if (b->surface_id != surface_id) continue;

		face_var_val_t *live = face_var_last_find(bs, b->var_name);
		if (live) {
			if (f->on_var)
				f->on_var(session_id, surface_id, b->node_id, b->prop_key,
				          live->type, live->val, live->val_len, f->var_ud);
			continue;
		}
		if (!b->has_default) continue;

		uint8_t type = b->val_type;
		const void *val;
		uint16_t len;
		int32_t i32;
		if (type == (uint8_t)TAG_STRING) {
			val = b->default_str;
			len = (uint16_t)strlen(b->default_str);
		} else if (type == (uint8_t)TAG_BOOL) {
			val = &b->default_val.b;
			len = 1;
		} else if (type == (uint8_t)TAG_FLOAT) {
			val = &b->default_val.f;
			len = 8;
		} else {
			/* pack_value reads TAG_INT as int32_t (historical wire). */
			i32 = (int32_t)b->default_val.i;
			val = &i32;
			len = 8;
		}

		if (f->on_var)
			f->on_var(session_id, surface_id, b->node_id, b->prop_key,
			          type, val, len, f->var_ud);

		send_to_apps(f, CMD_FACE_VAR, session_id, surface_id,
		             b->var_name, (uint8_t)(type | TAG_FLAG_DEFAULT), val);
	}
}

/* --- H1 var stash: hold bound vars until the face has widgets --- */

static void face_var_stash_clear(face_surface_t *s)
{
	if (!s) return;
	for (int i = 0; i < FACE_VAR_STASH; i++) {
		free(s->stash[i].val);
		s->stash[i].val = NULL;
		s->stash[i].used = 0;
	}
}

void face_var_stash_put(face_surface_t *s, const char *name, uint8_t type,
                        const void *val, uint16_t val_len)
{
	if (!s || !name) return;
	face_var_stash_t *slot = NULL;
	for (int i = 0; i < FACE_VAR_STASH; i++) {
		if (s->stash[i].used && strcmp(s->stash[i].name, name) == 0) {
			slot = &s->stash[i];
			break;
		}
		if (!s->stash[i].used && !slot)
			slot = &s->stash[i];
	}
	if (!slot) return;
	free(slot->val);
	slot->val = NULL;
	slot->used = 1;
	snprintf(slot->name, sizeof(slot->name), "%s", name);
	slot->type = type;
	slot->val_len = val_len;
	if (val && val_len) {
		slot->val = malloc(val_len);
		if (slot->val)
			memcpy(slot->val, val, val_len);
	}
}

void facade_face_surface_mark_unbuilt(facade_face_conn_t *f,
                                      uint32_t session_id, uint32_t surface_id)
{
	face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
	if (!s) return;
	s->built = 0;
	log_debug("face: mark_unbuilt s%u/%u", session_id, surface_id);
}

void facade_face_surface_mark_built(facade_face_conn_t *f,
                                    uint32_t session_id, uint32_t surface_id)
{
	face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
	if (!s) return;
	s->built = 1;
	/* Flush stash first (dispatch sees built=1 → live on_var). */
	for (int i = 0; i < FACE_VAR_STASH; i++) {
		if (!s->stash[i].used) continue;
		face_var_stash_t *e = &s->stash[i];
		log_info("face: flush stashed var '%s' s%u/%u", e->name,
		         session_id, surface_id);
		face_bind_dispatch_var(f, session_id, e->name, e->type,
		                      e->val, e->val_len);
	}
	face_var_stash_clear(s);
	/* Rebuild/late surface: repaint live ?? default. Stash flush already
	 * delivered live values; this fills any binding that still has none. */
	face_apply_initial_values(f, session_id, surface_id);
	log_debug("face: mark_built s%u/%u", session_id, surface_id);
}

void face_var_stash_drop(facade_face_conn_t *f, uint32_t session_id,
                         uint32_t surface_id)
{
	face_surface_t *s = face_surface_lookup(f, session_id, surface_id);
	if (!s) return;
	face_var_stash_clear(s);
	s->built = 1;
}

int facade_face_close_with_reason(facade_face_conn_t *f, uint16_t session_id,
                                  uint16_t surface_id, uint8_t reason) {
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;

	uint8_t extra[1] = { reason };
	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_CLOSE, session_id, (uint8_t)surface_id,
	                        extra, 1, &msg_len);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

int facade_face_close(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	/* User dismissed a window — desktop close button. */
	return facade_face_close_with_reason(f, session_id, surface_id, REASON_USER_CLOSED);
}

static int face_send_reopen_result(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                   uint8_t result)
{
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;
	uint8_t extra[1] = { result };
	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_REOPEN_RESULT, session_id, (uint8_t)surface_id,
	                        extra, 1, &msg_len);
	if (!msg) return FACADE_FACE_ERR_NOMEM;
	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

int facade_face_reopen_ok(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	return face_send_reopen_result(f, session_id, surface_id, REOPEN_OK);
}

int facade_face_force_close(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	return face_send_reopen_result(f, session_id, surface_id, REOPEN_FORCE_CLOSE);
}

/* --- Capabilities --- */

int facade_face_set_capabilities(facade_face_conn_t *f,
                                   const uint32_t *widgets, uint32_t widget_count,
                                   const uint32_t *props, uint32_t prop_count) {
	if (!f) return FACADE_FACE_ERR_CONN;

	pthread_mutex_lock(&f->send_lock);
	free(f->cap_widgets);
	free(f->cap_props);

	f->cap_widget_count = widget_count;
	f->cap_widgets = widget_count > 0 ? malloc(widget_count * sizeof(uint32_t)) : NULL;
	if (widget_count > 0 && !f->cap_widgets) { pthread_mutex_unlock(&f->send_lock); return FACADE_FACE_ERR_NOMEM; }
	if (f->cap_widgets) memcpy(f->cap_widgets, widgets, widget_count * sizeof(uint32_t));

	f->cap_prop_count = prop_count;
	f->cap_props = prop_count > 0 ? malloc(prop_count * sizeof(uint32_t)) : NULL;
	if (prop_count > 0 && !f->cap_props) { pthread_mutex_unlock(&f->send_lock); return FACADE_FACE_ERR_NOMEM; }
	if (f->cap_props) memcpy(f->cap_props, props, prop_count * sizeof(uint32_t));
	pthread_mutex_unlock(&f->send_lock);

	return 0;
}

/* --- Style dialect priorities --- */

int facade_face_set_style_dialects(facade_face_conn_t *f,
                                   const uint8_t *dialects, uint8_t count) {
	if (!f) return FACADE_FACE_ERR_CONN;
	if (count > STYLE_DIALECT_COUNT) count = STYLE_DIALECT_COUNT;

	f->style_dialect_count = count;
	for (uint8_t i = 0; i < count; i++)
		f->style_dialects[i] = dialects[i];

	return 0;
}

/* --- Surface info --- */

void *facade_face_surface_data(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	if (!f) return NULL;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_surface_t *s = face_surface_lookup((facade_face_conn_t *)f, session_id, surface_id);
	void *ud = s ? s->user_data : NULL;
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return ud;
}

int facade_face_surface_active(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	if (!f) return 0;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_surface_t *s = face_surface_lookup((facade_face_conn_t *)f, session_id, surface_id);
	int active = s ? s->active : 0;
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return active;
}

/* --- Callbacks --- */

int facade_face_on_widget(facade_face_conn_t *f, face_widget_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_widget = fn;
	f->widget_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_prop(facade_face_conn_t *f, face_prop_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_prop = fn;
	f->prop_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_bind(facade_face_conn_t *f, face_bind_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_bind = fn;
	f->bind_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_done(facade_face_conn_t *f, face_done_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_done = fn;
	f->done_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_var(facade_face_conn_t *f, face_var_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_var = fn;
	f->var_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_signal(facade_face_conn_t *f, face_signal_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_signal = fn;
	f->signal_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_set_log(facade_face_conn_t *f, face_log_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_log = fn;
	f->log_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_config(facade_face_conn_t *f, face_config_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_config = fn;
	f->config_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_close = fn;
	f->close_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_close_ack(facade_face_conn_t *f,
                              void (*fn)(uint16_t session_id, uint16_t surface_id, void *ud),
                              void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_close_ack = fn;
	f->close_ack_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_prompt_reopen(facade_face_conn_t *f,
                                 face_prompt_reopen_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_prompt_reopen = fn;
	f->prompt_reopen_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_hide(facade_face_conn_t *f, face_hide_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_hide = fn;
	f->hide_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_capture(facade_face_conn_t *f, face_capture_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_capture = fn;
	f->capture_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_on_capture_text(facade_face_conn_t *f, face_capture_fn fn, void *ud) {
	if (!f) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_capture_text = fn;
	f->capture_text_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

/* CAPTURE_REQUEST arrives on the direct app channel (dispatch_app) and may
 * also come via the broker channel; both land here. No callback → empty
 * PNG reply so the requester learns "unsupported" instead of timing out. */
void face_handle_capture_request(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	log_info("face: CAPTURE_REQUEST for s%u/%u", session_id, surface_id);
	if (f->on_capture)
		f->on_capture(session_id, surface_id, f->capture_ud);
	else
		facade_face_send_capture_image(f, session_id, surface_id, NULL, 0);
}

void face_handle_capture_text_request(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	log_info("face: CAPTURE_TEXT_REQUEST for s%u/%u", session_id, surface_id);
	if (f->on_capture_text)
		f->on_capture_text(session_id, surface_id, f->capture_text_ud);
	else
		facade_face_send_capture_text(f, session_id, surface_id, NULL, 0);
}

/* --- Send --- */

static int face_send_facaded(facade_face_conn_t *f, uint8_t cmd,
                             uint16_t session_id, uint8_t surface_id,
                             const void *extra, uint32_t extra_len);
static int send_to_apps(facade_face_conn_t *f, uint8_t cmd,
                        uint16_t session_id, uint16_t surface_id,
                        const char *name, uint8_t val_type, const void *val);

/* Fan out one wire message to every connected app (send_lock held inside). */
static int send_raw_to_apps(facade_face_conn_t *f, const uint8_t *msg, uint32_t msg_len) {
	if (!f || !f->app_srv || f->app_count == 0) return FACADE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->send_lock);
	int last_rc = FACADE_FACE_ERR_CONN;
	for (int i = 0; i < f->app_count; i++) {
		int rc = ipc_server_send(f->app_srv, f->app_handles[i], msg, msg_len);
		log_debug("send_raw_to_apps[%d] handle=%d rc=%d", i, f->app_handles[i], rc);
		if (rc == 0) last_rc = 0;
	}
	pthread_mutex_unlock(&f->send_lock);
	return last_rc;
}

static int send_to_apps(facade_face_conn_t *f, uint8_t cmd,
                         uint16_t session_id, uint16_t surface_id,
                         const char *name, uint8_t val_type, const void *val) {
	if (!f) return FACADE_FACE_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return FACADE_FACE_ERR_NOMEM; }
	/* Wire type keeps TAG_FLAG_DEFAULT; pack with the clean tag. */
	if (append_u8(&extra, &extra_len, val_type) < 0) { free(extra); return FACADE_FACE_ERR_NOMEM; }
	if (val && (val_type & 0x7F) != 0) {
		if (append_value(&extra, &extra_len, val_type & 0x7F, val) < 0) {
			free(extra);
			return FACADE_FACE_ERR_NOMEM;
		}
	}

	/* Wheel-first split-seat: an observing wheel holder has no direct app
	 * connection (only the seat FACE_HELLOs). Same cmd + payload on the
	 * facaded channel — the broker delivers it on the bind socket, where
	 * bind_recv already accepts it. Wire contract is path-invariant. */
	if (!f->app_srv || f->app_count == 0) {
		if (!f->conn) {
			log_info("SEND_TO_APPS: no apps and no broker conn");
			free(extra);
			return FACADE_FACE_ERR_CONN;
		}
		log_info("SEND_TO_APPS: via broker cmd=0x%02x sid=%u name='%s'",
		         cmd, surface_id, name ? name : "?");
		int rc = face_send_facaded(f, cmd, session_id, surface_id,
		                           extra, extra_len);
		free(extra);
		return rc;
	}

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(cmd, session_id, (uint8_t)surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	log_info("send_to_apps cmd=0x%02x sid=%u name='%s' apps=%d",
	         cmd, surface_id, name ? name : "?", f->app_count);
	int last_rc = send_raw_to_apps(f, msg, msg_len);
	free(msg);
	return last_rc;
}

int facade_face_send_var(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val) {
	return send_to_apps(f, CMD_FACE_VAR, session_id, surface_id, name, type, val);
}

int facade_face_send_signal(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                             const char *name, uint8_t type, const void *val) {
	log_info("SIGNAL_OUT: face sending signal='%s' type=%d to %d apps", name, type, f ? f->app_count : 0);
	return send_to_apps(f, CMD_FACE_SIGNAL, session_id, surface_id, name, type, val);
}

int facade_face_send_var_string(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                const char *name, const char *val) {
	return facade_face_send_var(f, session_id, surface_id, name, TAG_STRING, val);
}

int facade_face_send_var_int(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                             const char *name, int32_t val) {
	return facade_face_send_var(f, session_id, surface_id, name, TAG_INT, &val);
}

int facade_face_send_var_float(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                               const char *name, double val) {
	return facade_face_send_var(f, session_id, surface_id, name, TAG_FLOAT, &val);
}

int facade_face_send_var_bool(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                              const char *name, int val) {
	uint8_t bv = val ? 1 : 0;
	return facade_face_send_var(f, session_id, surface_id, name, TAG_BOOL, &bv);
}

int facade_face_send_signal_string(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                   const char *name, const char *val) {
	return facade_face_send_signal(f, session_id, surface_id, name, TAG_STRING, val);
}

int facade_face_send_signal_int(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                const char *name, int32_t val) {
	return facade_face_send_signal(f, session_id, surface_id, name, TAG_INT, &val);
}

int facade_face_send_signal_none(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                 const char *name) {
	return facade_face_send_signal(f, session_id, surface_id, name, 0, NULL);
}

int facade_face_send_capture_image(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                   const uint8_t *png, uint32_t png_len) {
	if (!f) return FACADE_FACE_ERR_CONN;

	uint32_t extra_len = 4 + png_len;
	uint8_t *extra = malloc(extra_len);
	if (!extra) return FACADE_FACE_ERR_NOMEM;
	pack_u32(extra, png_len);
	if (png && png_len > 0)
		memcpy(extra + 4, png, png_len);

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_CAPTURE_IMAGE, session_id, (uint8_t)surface_id,
	                         extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	/* Reply on the direct app channel — bind_recv expects it there. */
	int rc = send_raw_to_apps(f, msg, msg_len);
	free(msg);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

int facade_face_send_capture_text(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                  const char *text, uint32_t text_len) {
	if (!f) return FACADE_FACE_ERR_CONN;

	uint32_t extra_len = 4 + text_len;
	uint8_t *extra = malloc(extra_len);
	if (!extra) return FACADE_FACE_ERR_NOMEM;
	pack_u32(extra, text_len);
	if (text && text_len > 0)
		memcpy(extra + 4, text, text_len);

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_CAPTURE_TEXT, session_id, (uint8_t)surface_id,
	                         extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	/* Same channel as CAPTURE_IMAGE — bind_recv expects replies there. */
	int rc = send_raw_to_apps(f, msg, msg_len);
	free(msg);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

/* --- Attach API (option B) --- */

/* Drain the FACE command channel until an attach reply for `cmd` arrives.
 * Other cmds (NEW_SURFACE, …) still dispatch normally during the wait. */
static int face_wait_attach_reply(facade_face_conn_t *f, uint8_t cmd,
                                  int timeout_ms)
{
	int elapsed = 0;
	const int step = 10;

	while (elapsed < timeout_ms) {
		int n = facade_face_drain(f);
		if (n < 0) return FACADE_FACE_ERR_RECV;
		if (f->attach_reply_cmd == cmd)
			return (int)f->attach_reply_status;
		poll(NULL, 0, step);
		elapsed += step;
	}
	return FACADE_FACE_ERR_RECV;
}

static int face_send_facaded(facade_face_conn_t *f, uint8_t cmd,
                             uint16_t session_id, uint8_t surface_id,
                             const void *extra, uint32_t extra_len)
{
	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(cmd, session_id, surface_id,
	                         extra, extra_len, &msg_len);
	if (!msg) return FACADE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_FACE_ERR_SEND;
}

int facade_face_query_sessions(facade_face_conn_t *f,
                               facade_face_sessions_t *out) {
	if (!f || !f->conn || !out) return FACADE_FACE_ERR_CONN;

	f->attach_expect_cmd = CMD_FACE_SESSIONS;
	f->attach_reply_cmd = 0;
	memset(&f->attach_sessions, 0, sizeof(f->attach_sessions));

	int rc = face_send_facaded(f, CMD_FACE_SESSIONS, 0, 0, NULL, 0);
	if (rc < 0) {
		f->attach_expect_cmd = 0;
		return rc;
	}

	rc = face_wait_attach_reply(f, CMD_FACE_SESSIONS, 3000);
	f->attach_expect_cmd = 0;
	if (rc < 0) return rc;

	*out = f->attach_sessions;
	return (int)out->status;
}

int facade_face_attach(facade_face_conn_t *f, uint8_t mode,
                       uint32_t session_id, uint8_t surface_id,
                       const char *face_type,
                       uint8_t *out_surface_id,
                       uint32_t *out_session_id) {
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;

	/* payload: mode:u8 session:u32 surface:u8 face_type:str */
	uint8_t fixed[6];
	fixed[0] = mode;
	pack_u32(fixed + 1, session_id);
	fixed[5] = surface_id;

	uint32_t extra_len = sizeof(fixed);
	uint8_t *extra = malloc(extra_len);
	if (!extra) return FACADE_FACE_ERR_NOMEM;
	memcpy(extra, fixed, sizeof(fixed));

	if (append_str(&extra, &extra_len, face_type ? face_type : "") < 0) {
		free(extra);
		return FACADE_FACE_ERR_NOMEM;
	}

	f->attach_expect_cmd = CMD_FACE_ATTACH;
	f->attach_reply_cmd = 0;

	int rc = face_send_facaded(f, CMD_FACE_ATTACH,
	                           (uint16_t)session_id, surface_id,
	                           extra, (uint16_t)extra_len);
	free(extra);
	if (rc < 0) {
		f->attach_expect_cmd = 0;
		return rc;
	}

	rc = face_wait_attach_reply(f, CMD_FACE_ATTACH, 3000);
	f->attach_expect_cmd = 0;
	if (rc < 0) return rc;

	if (out_surface_id) *out_surface_id = f->attach_reply_surface;
	if (out_session_id) *out_session_id = f->attach_reply_session;

	/* Track multi-viewer vs seat so ready()/hello stay correct. */
	if (f->attach_reply_status == FACADE_FACE_ATTACH_OK) {
		/* Record by the *resolved* pair (surface_id 0 = first/only). */
		face_attach_set(f, f->attach_reply_session, f->attach_reply_surface,
		                mode);
	}
	return (int)f->attach_reply_status;
}

int facade_face_release(facade_face_conn_t *f,
                        uint32_t session_id, uint8_t surface_id,
                        uint8_t *out_surface_id,
                        uint32_t *out_session_id) {
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;

	uint8_t extra[5];
	pack_u32(extra, session_id);
	extra[4] = surface_id;

	f->attach_expect_cmd = CMD_FACE_RELEASE;
	f->attach_reply_cmd = 0;

	int rc = face_send_facaded(f, CMD_FACE_RELEASE,
	                           (uint16_t)session_id, surface_id,
	                           extra, sizeof(extra));
	if (rc < 0) {
		f->attach_expect_cmd = 0;
		return rc;
	}

	rc = face_wait_attach_reply(f, CMD_FACE_RELEASE, 3000);
	f->attach_expect_cmd = 0;
	if (rc < 0) return rc;

	if (out_surface_id) *out_surface_id = f->attach_reply_surface;
	if (out_session_id) *out_session_id = f->attach_reply_session;
	if (f->attach_reply_status == FACADE_FACE_ATTACH_OK)
		face_attach_clear(f, f->attach_reply_session, f->attach_reply_surface);
	return (int)f->attach_reply_status;
}

/* WHEEL_TAKE / WHEEL_RELEASE — same payload as RELEASE, same-cmd status
 * reply. Wheel is orthogonal to the attach: it does not touch the attach
 * table (the holder stays observing). */
static int face_wheel_op(facade_face_conn_t *f, uint8_t cmd,
                         uint32_t session_id, uint8_t surface_id,
                         uint8_t *out_surface_id, uint32_t *out_session_id)
{
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;

	uint8_t extra[5];
	pack_u32(extra, session_id);
	extra[4] = surface_id;

	f->attach_expect_cmd = cmd;
	f->attach_reply_cmd = 0;

	int rc = face_send_facaded(f, cmd, (uint16_t)session_id, surface_id,
	                           extra, sizeof(extra));
	if (rc < 0) {
		f->attach_expect_cmd = 0;
		return rc;
	}

	rc = face_wait_attach_reply(f, cmd, 3000);
	f->attach_expect_cmd = 0;
	if (rc < 0) return rc;

	if (out_surface_id) *out_surface_id = f->attach_reply_surface;
	if (out_session_id) *out_session_id = f->attach_reply_session;
	return (int)f->attach_reply_status;
}

int facade_face_wheel_take(facade_face_conn_t *f,
                           uint32_t session_id, uint8_t surface_id,
                           uint8_t *out_surface_id,
                           uint32_t *out_session_id)
{
	return face_wheel_op(f, CMD_WHEEL_TAKE, session_id, surface_id,
	                     out_surface_id, out_session_id);
}

int facade_face_wheel_release(facade_face_conn_t *f,
                              uint32_t session_id, uint8_t surface_id,
                              uint8_t *out_surface_id,
                              uint32_t *out_session_id)
{
	return face_wheel_op(f, CMD_WHEEL_RELEASE, session_id, surface_id,
	                     out_surface_id, out_session_id);
}

/* --- App connections --- */

int facade_face_accept_app(facade_face_conn_t *f) {
	if (!f || !f->app_srv) return -1;

	pthread_mutex_lock(&f->recv_lock);
	ipc_event_t *evt = ipc_server_read_event(f->app_srv);
	if (!evt) { pthread_mutex_unlock(&f->recv_lock); return 0; }

	if (evt->type == IPC_EVENT_CONNECT) {
		int handle = evt->client_handle;
		ipc_event_free(evt);
		pthread_mutex_unlock(&f->recv_lock);
		return handle;
	}

	ipc_event_free(evt);
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int facade_face_app_fd(facade_face_conn_t *f) {
	if (!f || !f->app_srv) return -1;
	return ipc_server_get_event_fd(f->app_srv);
}

/* --- Event loop --- */

int facade_face_poll(facade_face_conn_t *f, int timeout_ms) {
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;
	/* C2: no nested receive pump from a callback (checked before recv_lock
	 * so we fail cleanly instead of deadlocking on a non-recursive mutex). */
	if (f->in_drain) {
		log_error("face: nested facade_face_poll rejected");
		return FACADE_FACE_ERR_REENTRANT;
	}

	struct pollfd fds[2];
	int nfds = 0;

	fds[nfds].fd = ipc_client_get_event_fd(f->conn);
	fds[nfds].events = POLLIN;
	nfds++;

	if (f->app_srv) {
		fds[nfds].fd = ipc_server_get_event_fd(f->app_srv);
		fds[nfds].events = POLLIN;
		nfds++;
	}

	int n = poll(fds, nfds, timeout_ms);
	if (n <= 0) return n;

	pthread_mutex_lock(&f->recv_lock);
	f->in_drain = 1;
	int count = drain_cmd(f);
	if (count >= 0) {
		int m = drain_data(f);
		if (m >= 0) count += m;
	}
	f->in_drain = 0;
	pthread_mutex_unlock(&f->recv_lock);
	return count;
}

int facade_face_drain(facade_face_conn_t *f) {
	if (!f || !f->conn) return FACADE_FACE_ERR_CONN;
	/* C2: nested drain from a callback — see facade_face_poll */
	if (f->in_drain) {
		log_error("face: nested facade_face_drain rejected");
		return FACADE_FACE_ERR_REENTRANT;
	}

	pthread_mutex_lock(&f->recv_lock);
	f->in_drain = 1;
	int count = 0;
	int more = 1;
	while (more) {
		more = 0;
		int n = drain_cmd(f);
		if (n < 0) {
			f->in_drain = 0;
			pthread_mutex_unlock(&f->recv_lock);
			return n;
		}
		count += n;
		int m = drain_data(f);
		if (m < 0) {
			f->in_drain = 0;
			pthread_mutex_unlock(&f->recv_lock);
			return m;
		}
		count += m;
		if (n > 0 || m > 0) more = 1;
	}
	f->in_drain = 0;
	pthread_mutex_unlock(&f->recv_lock);
	return count;
}

int facade_face_wait_for_tree(facade_face_conn_t *f, int timeout_ms) {
	if (!f) return FACADE_FACE_ERR_CONN;

	f->tree_received = 0;
	int elapsed = 0;
	int step = 10;

	while (elapsed < timeout_ms) {
		int n = facade_face_drain(f);
		if (n < 0) return n;
		if (f->tree_received) return 1;
		poll(NULL, 0, step);
		elapsed += step;
	}

	return 0;
}

/* --- Binding introspection ---
 * API still takes surface_id: count/at return only that surface's rows
 * from the session-scoped registry. */

uint32_t face_binding_count(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id) {
	if (!f) return 0;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_bind_session_t *bs = face_bind_session_lookup((facade_face_conn_t *)f, session_id);
	uint32_t count = 0;
	if (bs) {
		for (uint32_t i = 0; i < bs->binding_count; i++)
			if (bs->bindings[i].surface_id == surface_id)
				count++;
	}
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return count;
}

face_binding_t *face_binding_at(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id, uint32_t idx) {
	if (!f) return NULL;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_bind_session_t *bs = face_bind_session_lookup((facade_face_conn_t *)f, session_id);
	face_binding_t *b = NULL;
	if (bs) {
		uint32_t seen = 0;
		for (uint32_t i = 0; i < bs->binding_count; i++) {
			if (bs->bindings[i].surface_id != surface_id) continue;
			if (seen == idx) { b = &bs->bindings[i]; break; }
			seen++;
		}
	}
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return b;
}

const char *face_binding_var_name(const face_binding_t *b) {
	return b ? b->var_name : NULL;
}

uint32_t face_binding_node_id(const face_binding_t *b) {
	return b ? b->node_id : 0;
}

int32_t face_binding_prop_key(const face_binding_t *b) {
	return b ? b->prop_key : 0;
}

uint8_t face_binding_val_type(const face_binding_t *b) {
	return b ? b->val_type : 0;
}

int face_binding_has_default(const face_binding_t *b) {
	return b ? b->has_default : 0;
}

const void *face_binding_default(const face_binding_t *b) {
	if (!b || !b->has_default) return NULL;
	/* Tricky: face_tree stores val_type as the absolute tag (TAG_BIND_STRING
	 * -1 → TAG_STRING 1), not the TAG_BIND_* itself. Comparing against
	 * (uint8_t)TAG_BIND_STRING (255) never matches, so string defaults
	 * used to fall through to the numeric union. */
	if (b->val_type == (uint8_t)TAG_STRING)
		return b->default_str;
	return &b->default_val;
}

/* --- Error --- */

const char *facade_face_error_string(int err) {
	switch (err) {
	case FACADE_FACE_ERR_CONN:      return "connection failed";
	case FACADE_FACE_ERR_SEND:      return "send failed";
	case FACADE_FACE_ERR_RECV:      return "recv failed";
	case FACADE_FACE_ERR_PROTO:     return "protocol error";
	case FACADE_FACE_ERR_NOMEM:     return "out of memory";
	case FACADE_FACE_ERR_TREE:      return "tree parse error";
	case FACADE_FACE_ERR_REENTRANT: return "nested poll/drain from callback";
	default:                        return "unknown error";
	}
}
