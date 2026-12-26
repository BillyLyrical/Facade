/* facade-ctl.c */
/* Face-seat session inspector / driver: stdio JSON-lines over libfacade-face.
 * Discover (FACE_SESSIONS), take/release via attach API, dump tree, set/signal.
 * Never links libfacade-bind; no admin in the default path. */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <jansson.h>
#include <stdint.h>

#include <facade/face.h>
#include <facade/opcodes.h>
#include <facade/reverse_opcodes.h>
#include <facade/log.h>

#define LINE_MAX     65536
#define MAX_NODES    512
#define MAX_PROPS    16
#define MAX_CHILDREN 32
#define MAX_VARS     64
#define NAME_MAX     64
#define VAL_MAX      128

/* --- tree cache (one seat surface; rebuild on each NEW_SURFACE) --- */

typedef struct {
	int32_t  key;
	uint8_t  type;
	char     value[VAL_MAX];
} ctl_prop_t;

typedef struct {
	uint32_t id;
	int32_t  wtype;
	uint32_t parent;
	uint8_t  nchild;
	uint32_t child[MAX_CHILDREN];
	int      nprops;
	ctl_prop_t props[MAX_PROPS];
	char     bind_var[NAME_MAX];
} ctl_node_t;

typedef struct {
	char name[NAME_MAX];
	char value[VAL_MAX];
	uint8_t type;
} ctl_var_t;

/* Event ring for wait sink (until / silence / tail). Mirrors acme. */
#define EV_MAX 128
typedef struct {
	char type[16]; /* "signal" | "var" */
	char name[NAME_MAX];
	uint16_t surface;
	char payload[VAL_MAX];
	time_t t;
	uint64_t seq; /* monotonic; wait watermark */
} ctl_event_t;

typedef enum {
	UNTIL_NONE = 0,
	UNTIL_SURFACE,
	UNTIL_SIGNAL,
	UNTIL_VAR,
	UNTIL_AFTER,
	UNTIL_NEXT
} until_kind_t;

typedef struct {
	until_kind_t kind;
	char name[NAME_MAX];
	char eq[VAL_MAX];
	int has_eq;
	uint64_t after_seq;
} until_t;

static ctl_event_t g_ev[EV_MAX];
static int g_ev_head = 0;
static int g_ev_count = 0;
/* Total events ever. Survives any drain — wait {event_after}/next watermark. */
static uint64_t g_ev_seq = 0;

static facade_face_conn_t *g_face;
static volatile int g_running = 1;

static char g_face_uri[640];
static char g_listen_uri[256];
static int  g_connected;
static char g_face_type[NAME_MAX] = "facade-ctl";

/* Per-target attach state (multi-surface: one FACE conn serves many
 * (session, surface) pairs). mode is FACADE_FACE_ATTACH_*; wheel is the
 * split-seat write-wheel. Most recent target is the default for commands
 * that omit session/surface. */
#define MAX_TARGETS 8
typedef struct {
	uint32_t session;
	uint8_t  surface;
	uint8_t  mode;
	int      wheel;
} ctl_target_t;
static ctl_target_t g_targets[MAX_TARGETS];
static int g_ntargets;

static ctl_node_t g_nodes[MAX_NODES];
static int g_nnodes;
static int g_root_idx = -1;
static uint16_t g_tree_sid, g_tree_ssurf;
static int g_tree_valid;

static ctl_var_t g_vars[MAX_VARS];
static int g_nvars;

static volatile int g_tree_done;
static volatile int g_app_seen; /* any app-channel traffic */

static void sighandler(int sig) { (void)sig; g_running = 0; }

/* --- helpers --- */

static const char *facade_home(void) {
	static char buf[512];
	const char *h = getenv("FACADE_HOME");
	if (h && *h) return h;
	const char *home = getenv("HOME");
	snprintf(buf, sizeof(buf), "%s/.facade", home ? home : "/tmp");
	return buf;
}

static const char *default_face_uri(void) {
	static char buf[640];
	const char *u = getenv("FACADE_FACE_URI");
	if (u && *u) return u;
	snprintf(buf, sizeof(buf), "unix://%s/sock/face.sock", facade_home());
	return buf;
}

static void reply_json(json_t *o) {
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false,\"err\":\"dumps\"}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

static void reply_ok(const char *cmd) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string(cmd));
	reply_json(o);
}

static void reply_err(const char *cmd, const char *err) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_false());
	json_object_set_new(o, "cmd", json_string(cmd ? cmd : "?"));
	json_object_set_new(o, "err", json_string(err ? err : "error"));
	reply_json(o);
}

static const char *attach_status_str(int st) {
	switch (st) {
	case FACADE_FACE_ATTACH_OK:          return "ok";
	case FACADE_FACE_ATTACH_DENIED:      return "denied";
	case FACADE_FACE_ATTACH_NO_SESSION:  return "no_session";
	case FACADE_FACE_ATTACH_BUSY:        return "busy";
	case FACADE_FACE_ATTACH_UNSUPPORTED: return "unsupported";
	default:                             return facade_face_error_string(st);
	}
}

static const char *sm_state_str(uint8_t st) {
	/* Mirrors broker surface_state_t names (facaded.h). */
	static const char *names[] = {
		"INIT", "WAITING_FACE", "WAITING_READY", "RUNNING",
		"CLOSING", "REOPEN_PROMPT", "REPLACING", "DEAD"
	};
	if (st < sizeof(names) / sizeof(names[0])) return names[st];
	return "UNKNOWN";
}

static void payload_to_str(uint8_t type, const void *val, uint16_t val_len,
                           char *out, size_t cap) {
	out[0] = '\0';
	if (!val || cap == 0) return;
	switch (type) {
	case TAG_STRING: {
		size_t n = val_len;
		if (n > 0 && ((const char *)val)[n - 1] == '\0') n--;
		if (n >= cap) n = cap - 1;
		memcpy(out, val, n);
		out[n] = '\0';
		break;
	}
	case TAG_INT:
		if (val_len >= 8)
			snprintf(out, cap, "%lld", (long long)*(const int64_t *)val);
		else if (val_len >= 4)
			snprintf(out, cap, "%d", *(const int32_t *)val);
		break;
	case TAG_FLOAT:
		if (val_len >= 8)
			snprintf(out, cap, "%g", *(const double *)val);
		break;
	case TAG_BOOL:
		snprintf(out, cap, "%s", (*(const uint8_t *)val) ? "true" : "false");
		break;
	default:
		if (val_len && val_len < cap) {
			memcpy(out, val, val_len);
			out[val_len] = '\0';
		}
		break;
	}
}

static ctl_node_t *node_find(uint32_t id) {
	for (int i = 0; i < g_nnodes; i++)
		if (g_nodes[i].id == id) return &g_nodes[i];
	return NULL;
}

static ctl_node_t *node_ensure(uint32_t id) {
	ctl_node_t *n = node_find(id);
	if (n) return n;
	if (g_nnodes >= MAX_NODES) return NULL;
	n = &g_nodes[g_nnodes++];
	memset(n, 0, sizeof(*n));
	n->id = id;
	n->parent = UINT32_MAX;
	return n;
}

static void var_cache_set(const char *name, const char *value, uint8_t type) {
	if (!name || !name[0]) return;
	for (int i = 0; i < g_nvars; i++) {
		if (strcmp(g_vars[i].name, name) == 0) {
			snprintf(g_vars[i].value, sizeof(g_vars[i].value), "%s", value ? value : "");
			g_vars[i].type = type;
			return;
		}
	}
	if (g_nvars >= MAX_VARS) return;
	snprintf(g_vars[g_nvars].name, sizeof(g_vars[0].name), "%s", name);
	snprintf(g_vars[g_nvars].value, sizeof(g_vars[0].value), "%s", value ? value : "");
	g_vars[g_nvars].type = type;
	g_nvars++;
}

static const ctl_var_t *var_get(const char *name) {
	for (int i = 0; i < g_nvars; i++)
		if (strcmp(g_vars[i].name, name) == 0)
			return &g_vars[i];
	return NULL;
}

static void ev_push(const char *type, const char *name, uint16_t sid,
                    const char *payload) {
	if (g_ev_count >= EV_MAX) {
		g_ev_head = (g_ev_head + 1) % EV_MAX;
		g_ev_count--;
	}
	int idx = (g_ev_head + g_ev_count) % EV_MAX;
	ctl_event_t *e = &g_ev[idx];
	snprintf(e->type, sizeof(e->type), "%s", type);
	snprintf(e->name, sizeof(e->name), "%s", name ? name : "");
	e->surface = sid;
	snprintf(e->payload, sizeof(e->payload), "%s", payload ? payload : "");
	e->t = time(NULL);
	e->seq = ++g_ev_seq;
	g_ev_count++;
}

static json_t *ev_json(const ctl_event_t *e) {
	json_t *ev = json_object();
	json_object_set_new(ev, "t", json_integer((json_int_t)e->t));
	json_object_set_new(ev, "seq", json_integer((json_int_t)e->seq));
	json_object_set_new(ev, "type", json_string(e->type));
	json_object_set_new(ev, "name", json_string(e->name));
	json_object_set_new(ev, "surface", json_integer(e->surface));
	json_object_set_new(ev, "payload", json_string(e->payload));
	return ev;
}

static void tree_reset(void) {
	g_nnodes = 0;
	g_root_idx = -1;
	g_tree_valid = 0;
	g_tree_done = 0;
}

/* --- attach targets (multi-surface) --- */

static ctl_target_t *target_find(uint32_t session, uint8_t surface) {
	for (int i = 0; i < g_ntargets; i++)
		if (g_targets[i].session == session && g_targets[i].surface == surface)
			return &g_targets[i];
	return NULL;
}

static ctl_target_t *target_last(void) {
	return g_ntargets > 0 ? &g_targets[g_ntargets - 1] : NULL;
}

static ctl_target_t *target_add(uint32_t session, uint8_t surface, uint8_t mode) {
	ctl_target_t *t = target_find(session, surface);
	if (!t) {
		if (g_ntargets >= MAX_TARGETS) return NULL;
		t = &g_targets[g_ntargets++];
	}
	t->session = session;
	t->surface = surface;
	t->mode = mode;
	t->wheel = 0;
	return t;
}

static void target_remove(uint32_t session, uint8_t surface) {
	for (int i = 0; i < g_ntargets; i++) {
		if (g_targets[i].session != session || g_targets[i].surface != surface)
			continue;
		for (int j = i + 1; j < g_ntargets; j++)
			g_targets[j - 1] = g_targets[j];
		g_ntargets--;
		return;
	}
}

/* Optional session/surface in the request; default = most recent target. */
static ctl_target_t *resolve_target(json_t *obj, const char *cmd) {
	int have = 0;
	uint32_t sid = 0;
	uint8_t surf = 0;
	json_t *js = json_object_get(obj, "session");
	if (js && json_is_integer(js)) {
		sid = (uint32_t)json_integer_value(js);
		have = 1;
	}
	json_t *jf = json_object_get(obj, "surface");
	if (jf && json_is_integer(jf)) {
		surf = (uint8_t)json_integer_value(jf);
		have = 1;
	}
	ctl_target_t *t = have ? target_find(sid, surf) : target_last();
	if (!t) {
		reply_err(cmd, have ? "not attached to that surface"
		                    : "no attach — take or observe first");
		return NULL;
	}
	return t;
}

static int ensure_writeable(ctl_target_t *t, const char *cmd) {
	if (!g_face) {
		reply_err(cmd, "not connected");
		return -1;
	}
	if (t->mode != FACADE_FACE_ATTACH_TAKE &&
	    t->mode != FACADE_FACE_ATTACH_GIVEN && !t->wheel) {
		reply_err(cmd, "not seated or wheel — take or wheel first");
		return -1;
	}
	return 0;
}

static int target_is_seat(const ctl_target_t *t) {
	return t && (t->mode == FACADE_FACE_ATTACH_TAKE ||
	             t->mode == FACADE_FACE_ATTACH_GIVEN);
}

/* --- face callbacks --- */

static void on_widget(uint16_t sid, uint16_t surf, int32_t wtype, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
	(void)sid; (void)surf; (void)ud;
	ctl_node_t *n = node_ensure(nid);
	if (!n) return;
	n->wtype = wtype;
	if (g_root_idx < 0) g_root_idx = (int)(n - g_nodes);
	n->nchild = 0;
	if (child_ids) {
		uint8_t c = child_count < MAX_CHILDREN ? child_count : MAX_CHILDREN;
		for (uint8_t i = 0; i < c; i++) {
			n->child[i] = child_ids[i];
			ctl_node_t *ch = node_ensure(child_ids[i]);
			if (ch) ch->parent = nid;
		}
		n->nchild = c;
	}
}

static void on_prop(uint16_t sid, uint16_t surf, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t val_len, void *ud) {
	(void)sid; (void)surf; (void)ud;
	ctl_node_t *n = node_find(nid);
	if (!n) n = node_ensure(nid);
	if (!n) return;

	if (type == (uint8_t)TAG_BIND_STRING || type == (uint8_t)TAG_BIND_INT ||
	    type == (uint8_t)TAG_BIND_FLOAT || type == (uint8_t)TAG_BIND_BOOL) {
		/* Binding: val is var name (may not be NUL-terminated at val_len). */
		char name[NAME_MAX];
		size_t l = val_len < NAME_MAX - 1 ? val_len : NAME_MAX - 1;
		if (val && l) memcpy(name, val, l);
		name[l] = '\0';
		snprintf(n->bind_var, sizeof(n->bind_var), "%s", name);
		if (n->nprops < MAX_PROPS) {
			ctl_prop_t *p = &n->props[n->nprops++];
			p->key = pkey;
			p->type = type;
			snprintf(p->value, sizeof(p->value), "var=%s", name);
		}
		return;
	}

	if (n->nprops >= MAX_PROPS) return;
	ctl_prop_t *p = &n->props[n->nprops++];
	p->key = pkey;
	p->type = type;
	payload_to_str(type, val, val_len, p->value, sizeof(p->value));
}

static void on_bind(uint16_t sid, uint16_t surf, uint32_t nid, int32_t pkey,
                    uint8_t btype, const char *var_name, void *ud) {
	(void)sid; (void)surf; (void)pkey; (void)btype; (void)ud;
	ctl_node_t *n = node_find(nid);
	if (!n) n = node_ensure(nid);
	if (n && var_name)
		snprintf(n->bind_var, sizeof(n->bind_var), "%s", var_name);
}

static void on_done(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	g_tree_sid = sid;
	g_tree_ssurf = surf;
	g_tree_valid = 1;
	g_tree_done = 1;
	ev_push("signal", "_tree_done", surf, "");
	log_info("facade-ctl: tree done s%u/%u nodes=%d", sid, surf, g_nnodes);
	/* Broker waits for FACE_READY while REPLACING / WAITING_READY. */
	facade_face_ready(g_face, sid, surf);
}

static void on_var_named(uint16_t sid, uint16_t surf, uint32_t nid, int32_t pkey,
                         uint8_t type, const void *val, uint16_t val_len, void *ud) {
	(void)sid; (void)surf; (void)pkey; (void)ud;
	g_app_seen = 1;
	ctl_node_t *n = node_find(nid);
	char buf[VAL_MAX];
	payload_to_str(type, val, val_len, buf, sizeof(buf));
	if (n && n->bind_var[0]) {
		var_cache_set(n->bind_var, buf, type);
		ev_push("var", n->bind_var, surf, buf);
	}
	/* Also update matching prop value on the node. */
	if (n) {
		for (int i = 0; i < n->nprops; i++) {
			if (n->props[i].key == pkey) {
				snprintf(n->props[i].value, sizeof(n->props[i].value), "%s", buf);
				n->props[i].type = type;
			}
		}
	}
}

static void on_signal(uint16_t sid, uint16_t surf, const char *name, uint8_t type,
                      const void *val, uint16_t val_len, void *ud) {
	(void)sid; (void)ud;
	g_app_seen = 1;
	char buf[VAL_MAX];
	payload_to_str(type, val, val_len, buf, sizeof(buf));
	ev_push("signal", name ? name : "", surf, buf);
	log_info("facade-ctl: signal '%s' = '%s'", name ? name : "?", buf);
}

static void on_close(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	ev_push("signal", "_close", surf, "");
	log_info("facade-ctl: close s%u/%u", sid, surf);
	if (g_tree_sid == sid && g_tree_ssurf == surf)
		g_tree_valid = 0;
}

static void on_hide(uint16_t sid, uint16_t surf, uint8_t reason, void *ud) {
	(void)ud;
	log_info("facade-ctl: hide s%u/%u reason=%u", sid, surf, reason);
}

static void on_close_ack(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	log_info("facade-ctl: close_ack s%u/%u", sid, surf);
}

static void on_capture(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	/* Headless seat has no pixels — report unsupported. */
	facade_face_send_capture_image(g_face, sid, surf, NULL, 0);
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lv[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	fprintf(stderr, "[facade-ctl %s] %s\n",
	        (level >= 0 && level <= 3) ? lv[level] : "?", msg ? msg : "");
}

/* --- connection --- */

static void face_teardown(void) {
	if (g_face) {
		facade_face_disconnect(g_face);
		g_face = NULL;
	}
	g_connected = 0;
	g_ntargets = 0;
	tree_reset();
	g_nvars = 0;
	if (g_listen_uri[0]) {
		const char *p = g_listen_uri;
		if (strncmp(p, "unix://", 7) == 0) p += 7;
		unlink(p);
		g_listen_uri[0] = '\0';
	}
}

static int face_connect(uint32_t session_id) {
	face_teardown();
	g_face = facade_face_connect(g_face_uri, session_id);
	if (!g_face) return -1;

	facade_face_on_widget(g_face, on_widget, NULL);
	facade_face_on_prop(g_face, on_prop, NULL);
	facade_face_on_bind(g_face, on_bind, NULL);
	facade_face_on_done(g_face, on_done, NULL);
	facade_face_on_var(g_face, on_var_named, NULL);
	facade_face_on_signal(g_face, on_signal, NULL);
	facade_face_on_close(g_face, on_close, NULL);
	facade_face_on_hide(g_face, on_hide, NULL);
	facade_face_on_close_ack(g_face, on_close_ack, NULL);
	facade_face_on_capture(g_face, on_capture, NULL);
	facade_face_set_log(g_face, on_log, NULL);

	g_connected = 1;
	return 0;
}

/* Multi-surface: an observe of a second (session, surface) must NOT tear
 * down an existing conn (it may hold other attaches). TAKE reconnects via
 * face_connect because FACE_HELLO is session-bound. */
static int face_ensure_connected(uint32_t session_id) {
	if (g_connected && g_face) return 0;
	return face_connect(session_id);
}

/* Pump face until tree ready or timeout.
 * Do NOT clear g_tree_done here: OBSERVE may deliver NEW_SURFACE during
 * facade_face_attach's drain (reply wait also dispatches cmds). Clearing
 * would wipe a tree that already arrived. Callers start from tree_reset. */
static int wait_tree(int timeout_ms) {
	if (g_tree_done) return 1;
	int elapsed = 0;
	while (elapsed < timeout_ms && g_running) {
		if (facade_face_poll(g_face, 50) < 0)
			return FACADE_FACE_ERR_RECV;
		if (g_tree_done) return 1;
		elapsed += 50;
	}
	return g_tree_done ? 1 : 0;
}

/* Pump so the app can reconnect to our listen URI after OK_SURFACE. */
static void pump_apps(int timeout_ms) {
	int elapsed = 0;
	while (elapsed < timeout_ms && g_running) {
		if (facade_face_poll(g_face, 50) < 0) break;
		elapsed += 50;
	}
}

/* --- commands --- */

static void cmd_sessions(void) {
	if (!g_connected && face_connect(0) != 0) {
		reply_err("sessions", "connect failed");
		return;
	}

	facade_face_sessions_t sess;
	memset(&sess, 0, sizeof(sess));
	int st = facade_face_query_sessions(g_face, &sess);
	if (st < 0) {
		reply_err("sessions", facade_face_error_string(st));
		return;
	}
	if (st != FACADE_FACE_ATTACH_OK) {
		reply_err("sessions", attach_status_str(st));
		return;
	}

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("sessions"));
	json_t *arr = json_array();
	for (uint16_t i = 0; i < sess.count; i++) {
		facade_face_session_info_t *s = &sess.sessions[i];
		json_t *js = json_object();
		json_object_set_new(js, "id", json_integer(s->session_id));
		json_object_set_new(js, "app", json_string(s->app_name));
		json_object_set_new(js, "identity", json_string(s->app_identity));
		json_t *surfs = json_array();
		for (uint8_t j = 0; j < s->surface_count; j++) {
			facade_face_surface_info_t *sf = &s->surfaces[j];
			json_t *jw = json_object();
			json_object_set_new(jw, "id", json_integer(sf->id));
			json_object_set_new(jw, "face", json_string(sf->face_type));
			json_object_set_new(jw, "state", json_string(sm_state_str(sf->sm_state)));
			json_object_set_new(jw, "active", json_boolean(sf->active));
			json_object_set_new(jw, "title", json_string(sf->title));
			json_object_set_new(jw, "bp_name", json_string(sf->bp_name));
			json_array_append_new(surfs, jw);
		}
		json_object_set_new(js, "surfaces", surfs);
		json_array_append_new(arr, js);
	}
	json_object_set_new(o, "sessions", arr);
	json_object_set_new(o, "count", json_integer(sess.count));
	reply_json(o);
}

static void cmd_take(json_t *obj) {
	json_t *js = json_object_get(obj, "session");
	if (!js || !json_is_integer(js)) {
		reply_err("take", "need session (integer)");
		return;
	}
	uint32_t sid = (uint32_t)json_integer_value(js);
	uint8_t surface = 0;
	json_t *jf = json_object_get(obj, "surface");
	if (jf && json_is_integer(jf))
		surface = (uint8_t)json_integer_value(jf);

	if (target_last() && target_is_seat(target_last())) {
		reply_err("take", "already seated (release first)");
		return;
	}

	/* Reconnect bound to this session so FACE_HELLO carries it. */
	if (face_connect(sid) != 0) {
		reply_err("take", "connect failed");
		return;
	}

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_attach(g_face, FACADE_FACE_ATTACH_TAKE,
	                            sid, surface, g_face_type,
	                            &out_surf, &out_sid);
	if (st < 0) {
		reply_err("take", facade_face_error_string(st));
		return;
	}
	if (st != FACADE_FACE_ATTACH_OK) {
		reply_err("take", attach_status_str(st));
		return;
	}

	/* Compose policy URI under $FACADE_HOME/sock/ (keep path for JSON). */
	if (facade_face_listen_uri(g_listen_uri, sizeof(g_listen_uri),
	                           "facade-ctl", sid) != 0) {
		reply_err("take", "listen uri failed");
		return;
	}

	int rc = facade_face_hello(g_face, g_listen_uri);
	if (rc != 0) {
		reply_err("take", "hello failed");
		return;
	}

	rc = wait_tree(5000);
	if (rc <= 0) {
		reply_err("take", rc < 0 ? facade_face_error_string(rc) : "tree timeout");
		return;
	}

	/* Give the app a moment to reconnect to our listen URI. */
	pump_apps(400);

	ctl_target_t *t = target_add(out_sid ? out_sid : sid, out_surf,
	                             FACADE_FACE_ATTACH_TAKE);
	if (!t) {
		reply_err("take", "too many targets");
		return;
	}

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("take"));
	json_object_set_new(o, "session", json_integer(t->session));
	json_object_set_new(o, "surface", json_integer(t->surface));
	json_object_set_new(o, "face_type", json_string(g_face_type));
	json_object_set_new(o, "nodes", json_integer(g_nnodes));
	json_object_set_new(o, "listen", json_string(g_listen_uri));
	reply_json(o);
}

static void cmd_release(json_t *obj) {
	if (!g_connected || !g_face) {
		reply_err("release", "not connected");
		return;
	}
	ctl_target_t *t = resolve_target(obj, "release");
	if (!t) return;

	int was_seat = target_is_seat(t);
	uint32_t sid = t->session;
	uint8_t surf = t->surface;

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_release(g_face, sid, surf, &out_surf, &out_sid);
	if (st < 0) {
		reply_err("release", facade_face_error_string(st));
		return;
	}
	if (st != FACADE_FACE_ATTACH_OK) {
		reply_err("release", attach_status_str(st));
		return;
	}

	/* Broker drops a held wheel on observe release; seat release REPLACEs
	 * to prev face. Drop this target; teardown only when nothing remains
	 * (a seat owns the listen URI, so its conn goes with it). */
	target_remove(sid, surf);
	if (was_seat || g_ntargets == 0)
		face_teardown();

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("release"));
	json_object_set_new(o, "mode", json_string(was_seat ? "seat" : "observe"));
	json_object_set_new(o, "session", json_integer(out_sid ? out_sid : sid));
	json_object_set_new(o, "surface", json_integer(out_surf ? out_surf : surf));
	reply_json(o);
}

/* Multi-viewer OBSERVE: read-only tree fan-out, never takes the seat. */
static void cmd_observe(json_t *obj) {
	json_t *js = json_object_get(obj, "session");
	if (!js || !json_is_integer(js)) {
		reply_err("observe", "need session (integer)");
		return;
	}
	uint32_t sid = (uint32_t)json_integer_value(js);
	uint8_t surface = 0;
	json_t *jf = json_object_get(obj, "surface");
	if (jf && json_is_integer(jf))
		surface = (uint8_t)json_integer_value(jf);

	/* Multi-surface: observing another (session, surface) is fine even
	 * while seated on one — the conn serves many pairs. */
	if (target_find(sid, surface)) {
		reply_err("observe", "already attached to that surface");
		return;
	}

	if (face_ensure_connected(sid) != 0) {
		reply_err("observe", "connect failed");
		return;
	}

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_attach(g_face, FACADE_FACE_ATTACH_OBSERVE,
	                            sid, surface, g_face_type,
	                            &out_surf, &out_sid);
	if (st < 0) {
		reply_err("observe", facade_face_error_string(st));
		return;
	}
	if (st != FACADE_FACE_ATTACH_OK) {
		reply_err("observe", attach_status_str(st));
		return;
	}

	/* No FACE_HELLO — broker fans out NEW_SURFACE to this handle.
	 * Tree may already have arrived during attach's reply drain. */
	int rc = wait_tree(5000);
	if (rc <= 0) {
		reply_err("observe", rc < 0 ? facade_face_error_string(rc) : "tree timeout");
		return;
	}

	ctl_target_t *t = target_add(out_sid ? out_sid : sid, out_surf,
	                             FACADE_FACE_ATTACH_OBSERVE);
	if (!t) {
		reply_err("observe", "too many targets");
		return;
	}

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("observe"));
	json_object_set_new(o, "session", json_integer(t->session));
	json_object_set_new(o, "surface", json_integer(t->surface));
	json_object_set_new(o, "nodes", json_integer(g_nnodes));
	reply_json(o);
}

/* Split-seat write-wheel: requires OBSERVE first (broker denies a blind
 * writer). The holder's set/signal reach the app via facaded while the
 * human's GUI stays the display seat. */
static void cmd_wheel(json_t *obj) {
	if (!g_connected || !g_face) {
		reply_err("wheel", "not connected");
		return;
	}
	ctl_target_t *t = resolve_target(obj, "wheel");
	if (!t) return;
	if (t->mode != FACADE_FACE_ATTACH_OBSERVE) {
		reply_err("wheel", "observe first");
		return;
	}
	if (t->wheel) {
		reply_err("wheel", "already hold wheel");
		return;
	}

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_wheel_take(g_face, t->session, t->surface,
	                                &out_surf, &out_sid);
	if (st < 0) {
		reply_err("wheel", facade_face_error_string(st));
		return;
	}
	if (st != FACADE_FACE_ATTACH_OK) {
		reply_err("wheel", attach_status_str(st));
		return;
	}
	t->wheel = 1;

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("wheel"));
	json_object_set_new(o, "session", json_integer(out_sid ? out_sid : t->session));
	json_object_set_new(o, "surface", json_integer(out_surf ? out_surf : t->surface));
	reply_json(o);
}

static void cmd_wheel_release(json_t *obj) {
	if (!g_connected || !g_face) {
		reply_err("wheel-release", "not connected");
		return;
	}
	ctl_target_t *t = resolve_target(obj, "wheel-release");
	if (!t) return;
	if (!t->wheel) {
		reply_err("wheel-release", "wheel not held");
		return;
	}

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_wheel_release(g_face, t->session, t->surface,
	                                   &out_surf, &out_sid);
	if (st < 0) {
		reply_err("wheel-release", facade_face_error_string(st));
		return;
	}
	if (st != FACADE_FACE_ATTACH_OK) {
		reply_err("wheel-release", attach_status_str(st));
		return;
	}
	t->wheel = 0;

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("wheel-release"));
	json_object_set_new(o, "session", json_integer(out_sid ? out_sid : t->session));
	json_object_set_new(o, "surface", json_integer(out_surf ? out_surf : t->surface));
	reply_json(o);
}

/* Flat list in DFS order — LLM-friendly without nesting cost. */
static void tree_flat(json_t *arr, int idx) {
	if (idx < 0 || idx >= g_nnodes) return;
	ctl_node_t *n = &g_nodes[idx];
	json_t *jo = json_object();
	json_object_set_new(jo, "widget", json_string(widget_name(n->wtype)));
	json_object_set_new(jo, "id", json_integer(n->id));
	if (n->parent != UINT32_MAX)
		json_object_set_new(jo, "parent", json_integer(n->parent));
	if (n->bind_var[0])
		json_object_set_new(jo, "bind", json_string(n->bind_var));
	json_t *props = json_object();
	for (int i = 0; i < n->nprops; i++) {
		const char *pk = property_name(n->props[i].key);
		char keybuf[32];
		if (!pk || !pk[0] || strcmp(pk, "Unknown") == 0) {
			snprintf(keybuf, sizeof(keybuf), "p%d", n->props[i].key);
			pk = keybuf;
		}
		json_object_set_new(props, pk, json_string(n->props[i].value));
	}
	if (json_object_size(props) > 0)
		json_object_set_new(jo, "props", props);
	else
		json_decref(props);
	json_array_append_new(arr, jo);

	for (uint8_t c = 0; c < n->nchild; c++) {
		for (int i = 0; i < g_nnodes; i++) {
			if (g_nodes[i].id == n->child[c]) {
				tree_flat(arr, i);
				break;
			}
		}
	}
}

static void cmd_tree(json_t *obj) {
	if (!g_tree_valid || g_nnodes == 0) {
		reply_err("tree", g_ntargets ? "no tree (yet)"
		                             : "not attached — take or observe first");
		return;
	}
	/* Single tree cache (last NEW_SURFACE). An explicit target that is not
	 * the cached pair gets a clear mismatch — re-observe it to refresh. */
	ctl_target_t *t = resolve_target(obj, "tree");
	if (!t) return;
	if (t->session != g_tree_sid || t->surface != g_tree_ssurf) {
		reply_err("tree", "tree cache is for another surface — re-observe it");
		return;
	}
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("tree"));
	json_object_set_new(o, "session", json_integer(g_tree_sid));
	json_object_set_new(o, "surface", json_integer(g_tree_ssurf));
	json_object_set_new(o, "nodes", json_integer(g_nnodes));
	json_t *arr = json_array();
	tree_flat(arr, g_root_idx);
	json_object_set_new(o, "widgets", arr);
	reply_json(o);
}

static void cmd_vars(void) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("vars"));
	json_t *obj = json_object();
	for (int i = 0; i < g_nvars; i++)
		json_object_set_new(obj, g_vars[i].name, json_string(g_vars[i].value));
	json_object_set_new(o, "vars", obj);
	reply_json(o);
}

static void cmd_var(json_t *obj) {
	json_t *jn = json_object_get(obj, "name");
	if (!jn || !json_is_string(jn)) {
		reply_err("var", "need name");
		return;
	}
	const char *name = json_string_value(jn);
	for (int i = 0; i < g_nvars; i++) {
		if (strcmp(g_vars[i].name, name) == 0) {
			json_t *o = json_object();
			json_object_set_new(o, "ok", json_true());
			json_object_set_new(o, "cmd", json_string("var"));
			json_object_set_new(o, "name", json_string(name));
			json_object_set_new(o, "value", json_string(g_vars[i].value));
			reply_json(o);
			return;
		}
	}
	reply_err("var", "not found");
}

static void infer_value(const char *s, uint8_t *type, int32_t *ival,
                        double *fval, uint8_t *bval) {
	char *end = NULL;
	long long v = strtoll(s, &end, 10);
	if (end && *end == '\0' && end != s) {
		*type = TAG_INT;
		*ival = (int32_t)v;
		return;
	}
	double d = strtod(s, &end);
	if (end && *end == '\0' && end != s && strchr(s, '.')) {
		*type = TAG_FLOAT;
		*fval = d;
		return;
	}
	if (strcmp(s, "true") == 0 || strcmp(s, "false") == 0) {
		*type = TAG_BOOL;
		*bval = (s[0] == 't') ? 1 : 0;
		return;
	}
	*type = TAG_STRING;
}

static int send_var_with_retry(uint32_t sid, uint8_t surf,
                               const char *name, const char *value) {
	uint8_t type;
	int32_t ival = 0;
	double fval = 0;
	uint8_t bval = 0;
	infer_value(value, &type, &ival, &fval, &bval);

	for (int attempt = 0; attempt < 20; attempt++) {
		int rc;
		if (type == TAG_INT)
			rc = facade_face_send_var_int(g_face, sid, surf, name, ival);
		else if (type == TAG_FLOAT)
			rc = facade_face_send_var_float(g_face, sid, surf, name, fval);
		else if (type == TAG_BOOL)
			rc = facade_face_send_var_bool(g_face, sid, surf, name, bval);
		else
			rc = facade_face_send_var_string(g_face, sid, surf, name, value);
		if (rc == 0) {
			var_cache_set(name, value, type);
			return 0;
		}
		facade_face_poll(g_face, 50);
	}
	return -1;
}

static void cmd_set(json_t *obj) {
	ctl_target_t *t = resolve_target(obj, "set");
	if (!t) return;
	if (ensure_writeable(t, "set") != 0) return;

	json_t *jv = json_object_get(obj, "var");
	json_t *jval = json_object_get(obj, "value");
	if (!jv || !json_is_string(jv) || !json_string_value(jv)[0]) {
		reply_err("set", "need var");
		return;
	}
	const char *name = json_string_value(jv);

	char buf[VAL_MAX];
	if (!jval || json_is_null(jval))
		buf[0] = '\0';
	else if (json_is_string(jval))
		snprintf(buf, sizeof(buf), "%s", json_string_value(jval));
	else if (json_is_integer(jval))
		snprintf(buf, sizeof(buf), "%lld", (long long)json_integer_value(jval));
	else if (json_is_real(jval))
		snprintf(buf, sizeof(buf), "%g", json_real_value(jval));
	else if (json_is_boolean(jval))
		snprintf(buf, sizeof(buf), "%s", json_boolean_value(jval) ? "true" : "false");
	else {
		reply_err("set", "unsupported value type");
		return;
	}

	if (send_var_with_retry(t->session, t->surface, name, buf) != 0) {
		reply_err("set", "send failed (app not connected?)");
		return;
	}

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("set"));
	json_object_set_new(o, "session", json_integer(t->session));
	json_object_set_new(o, "surface", json_integer(t->surface));
	json_object_set_new(o, "var", json_string(name));
	json_object_set_new(o, "value", json_string(buf));
	reply_json(o);
}

static void cmd_signal(json_t *obj) {
	ctl_target_t *t = resolve_target(obj, "signal");
	if (!t) return;
	if (ensure_writeable(t, "signal") != 0) return;

	json_t *jn = json_object_get(obj, "name");
	if (!jn || !json_is_string(jn) || !json_string_value(jn)[0]) {
		reply_err("signal", "need name");
		return;
	}
	const char *name = json_string_value(jn);

	char buf[VAL_MAX];
	buf[0] = '\0';
	json_t *jp = json_object_get(obj, "payload");
	if (jp && json_is_string(jp))
		snprintf(buf, sizeof(buf), "%s", json_string_value(jp));
	else if (jp && json_is_integer(jp))
		snprintf(buf, sizeof(buf), "%lld", (long long)json_integer_value(jp));
	else if (jp && json_is_boolean(jp))
		snprintf(buf, sizeof(buf), "%s", json_boolean_value(jp) ? "true" : "false");

	for (int attempt = 0; attempt < 20; attempt++) {
		int rc;
		if (buf[0])
			rc = facade_face_send_signal_string(g_face, t->session, t->surface, name, buf);
		else
			rc = facade_face_send_signal_none(g_face, t->session, t->surface, name);
		if (rc == 0) {
			json_t *o = json_object();
			json_object_set_new(o, "ok", json_true());
			json_object_set_new(o, "cmd", json_string("signal"));
			json_object_set_new(o, "session", json_integer(t->session));
			json_object_set_new(o, "surface", json_integer(t->surface));
			json_object_set_new(o, "name", json_string(name));
			if (buf[0])
				json_object_set_new(o, "payload", json_string(buf));
			reply_json(o);
			return;
		}
		facade_face_poll(g_face, 50);
	}
	reply_err("signal", "send failed (app not connected?)");
}

static void cmd_screenshot(json_t *obj) {
	(void)obj;
	/* Headless: no pixel buffer. Capture request is answered unsupported. */
	reply_err("screenshot", "unsupported (headless seat)");
}

/* --- wait sink: block until predicate / silence / deadline --- */

static int until_parse(json_t *ju, until_t *u, char *err, size_t errcap) {
	memset(u, 0, sizeof(*u));
	u->kind = UNTIL_NONE;
	if (!ju || json_is_null(ju)) return 0;

	if (json_is_string(ju)) {
		const char *s = json_string_value(ju);
		if (strcmp(s, "surface") == 0) { u->kind = UNTIL_SURFACE; return 0; }
		if (strcmp(s, "next") == 0) { u->kind = UNTIL_NEXT; return 0; }
		if (strncmp(s, "signal:", 7) == 0) {
			u->kind = UNTIL_SIGNAL;
			snprintf(u->name, sizeof(u->name), "%s", s + 7);
			return 0;
		}
		if (strncmp(s, "var:", 4) == 0) {
			u->kind = UNTIL_VAR;
			const char *body = s + 4;
			const char *eq = strchr(body, '=');
			if (eq) {
				size_t n = (size_t)(eq - body);
				if (n >= sizeof(u->name)) n = sizeof(u->name) - 1;
				memcpy(u->name, body, n);
				u->name[n] = '\0';
				snprintf(u->eq, sizeof(u->eq), "%s", eq + 1);
				u->has_eq = 1;
			} else {
				snprintf(u->name, sizeof(u->name), "%s", body);
			}
			return 0;
		}
		snprintf(err, errcap, "until string must be next|surface|signal:NAME|var:NAME[=VAL]");
		return -1;
	}

	if (!json_is_object(ju)) {
		snprintf(err, errcap, "until must be object or string");
		return -1;
	}
	json_t *j;
	if ((j = json_object_get(ju, "surface")) && json_is_true(j)) {
		u->kind = UNTIL_SURFACE;
		return 0;
	}
	if ((j = json_object_get(ju, "next")) && json_is_true(j)) {
		u->kind = UNTIL_NEXT;
		return 0;
	}
	if ((j = json_object_get(ju, "signal")) && json_is_string(j)) {
		u->kind = UNTIL_SIGNAL;
		snprintf(u->name, sizeof(u->name), "%s", json_string_value(j));
		return 0;
	}
	if ((j = json_object_get(ju, "var")) && json_is_string(j)) {
		u->kind = UNTIL_VAR;
		snprintf(u->name, sizeof(u->name), "%s", json_string_value(j));
		if ((j = json_object_get(ju, "eq"))) {
			if (json_is_string(j)) {
				snprintf(u->eq, sizeof(u->eq), "%s", json_string_value(j));
				u->has_eq = 1;
			} else if (json_is_integer(j)) {
				snprintf(u->eq, sizeof(u->eq), "%lld",
				         (long long)json_integer_value(j));
				u->has_eq = 1;
			} else {
				snprintf(err, errcap, "until.eq must be string or int");
				return -1;
			}
		}
		return 0;
	}
	if ((j = json_object_get(ju, "event_after")) && json_is_integer(j)) {
		u->kind = UNTIL_AFTER;
		u->after_seq = (uint64_t)json_integer_value(j);
		return 0;
	}
	snprintf(err, errcap, "until needs surface|next|signal|var|event_after");
	return -1;
}

static int until_state_met(const until_t *u) {
	if (u->kind == UNTIL_SURFACE)
		return g_tree_done || g_tree_valid;
	if (u->kind == UNTIL_VAR && u->name[0]) {
		const ctl_var_t *v = var_get(u->name);
		if (!v) return 0;
		if (!u->has_eq) return 1;
		return strcmp(v->value, u->eq) == 0;
	}
	return 0;
}

static int until_event_met(const until_t *u, const ctl_event_t *e,
                           const char **kind_out) {
	if (!e) return 0;
	switch (u->kind) {
	case UNTIL_SIGNAL:
		if (strcmp(e->type, "signal") == 0 && strcmp(e->name, u->name) == 0) {
			*kind_out = "signal";
			return 1;
		}
		return 0;
	case UNTIL_VAR:
		if (strcmp(e->type, "var") == 0 && strcmp(e->name, u->name) == 0) {
			if (u->has_eq && strcmp(e->payload, u->eq) != 0) return 0;
			*kind_out = "var";
			return 1;
		}
		return 0;
	case UNTIL_AFTER:
		if (e->seq > u->after_seq) {
			*kind_out = "event";
			return 1;
		}
		return 0;
	case UNTIL_NEXT:
		*kind_out = "event";
		return 1;
	case UNTIL_SURFACE:
		if (strcmp(e->name, "_tree_done") == 0) {
			*kind_out = "surface";
			return 1;
		}
		return 0;
	default:
		return 0;
	}
}

static void cmd_wait(json_t *obj) {
	char err[128];
	until_t u;
	if (until_parse(json_object_get(obj, "until"), &u, err, sizeof(err)) != 0) {
		reply_err("wait", err);
		return;
	}

	long timeout_ms = (u.kind == UNTIL_NONE) ? 100 : 30000;
	json_t *jms = json_object_get(obj, "ms");
	if (!jms) jms = json_object_get(obj, "timeout_ms");
	if (json_is_integer(jms)) timeout_ms = (long)json_integer_value(jms);
	if (timeout_ms < 0) timeout_ms = 0;
	if (timeout_ms > 600000) timeout_ms = 600000;

	long silence_ms = 0;
	json_t *jsil = json_object_get(obj, "silence_ms");
	if (json_is_integer(jsil)) silence_ms = (long)json_integer_value(jsil);
	if (silence_ms < 0) silence_ms = 0;
	if (silence_ms > 600000) silence_ms = 600000;

	int tail_n = 0;
	json_t *jtail = json_object_get(obj, "tail");
	if (json_is_integer(jtail)) tail_n = (int)json_integer_value(jtail);
	if (tail_n < 0) tail_n = 0;
	if (tail_n > EV_MAX) tail_n = EV_MAX;

	uint64_t entry_seq = g_ev_seq;
	if (u.kind == UNTIL_NEXT || u.kind == UNTIL_NONE)
		u.after_seq = entry_seq;
	if (u.kind == UNTIL_NEXT) u.kind = UNTIL_AFTER;

	const char *match_kind = NULL;
	const ctl_event_t *match_ev = NULL;
	const char *why = NULL;
	long elapsed = 0;
	time_t last_ev_wall = time(NULL);

	if (until_state_met(&u)) {
		why = "match";
		match_kind = (u.kind == UNTIL_SURFACE) ? "surface" : "var";
	}
	/* event_after: N matches ring contents too (replay from watermark). */
	if (!why && u.kind == UNTIL_AFTER) {
		for (int i = 0; i < g_ev_count; i++) {
			const ctl_event_t *e = &g_ev[(g_ev_head + i) % EV_MAX];
			if (e->seq > u.after_seq) {
				match_ev = e;
				match_kind = "event";
				why = "match";
				break;
			}
		}
	}

	while (!why && g_running) {
		long slice = 50;
		if (timeout_ms > 0 && elapsed + slice > timeout_ms)
			slice = timeout_ms - elapsed;
		if (silence_ms > 0) {
			long quiet = (long)(time(NULL) - last_ev_wall) * 1000;
			long to_sil = silence_ms - quiet;
			if (to_sil < slice) slice = to_sil;
		}
		if (slice < 1) slice = 1;

		uint64_t before = g_ev_seq;
		if (!g_face || facade_face_poll(g_face, (int)slice) < 0) {
			reply_err("wait", "face poll failed");
			return;
		}
		elapsed += slice;

		if (g_ev_seq != before) {
			last_ev_wall = time(NULL);
			for (int i = g_ev_count - 1; i >= 0; i--) {
				const ctl_event_t *e = &g_ev[(g_ev_head + i) % EV_MAX];
				if (e->seq <= before) break;
				if (until_event_met(&u, e, &match_kind)) {
					match_ev = e;
					why = "match";
					break;
				}
			}
			if (!why && until_state_met(&u)) {
				why = "match";
				match_kind = (u.kind == UNTIL_SURFACE) ? "surface" : "var";
			}
		}

		if (!why && silence_ms > 0 &&
		    (long)(time(NULL) - last_ev_wall) * 1000 >= silence_ms)
			why = "silence";
		if (!why && timeout_ms > 0 && elapsed >= timeout_ms)
			why = "deadline";
		if (!why && timeout_ms == 0 && u.kind == UNTIL_NONE)
			why = "deadline";
	}
	if (!why) why = "deadline";

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("wait"));
	json_object_set_new(o, "why", json_string(why));
	if (match_kind)
		json_object_set_new(o, "match_kind", json_string(match_kind));
	json_object_set_new(o, "seq", json_integer((json_int_t)g_ev_seq));
	json_object_set_new(o, "ms", json_integer(elapsed));
	json_object_set_new(o, "nodes", json_integer(g_nnodes));
	json_object_set_new(o, "targets", json_integer(g_ntargets));
	if (match_ev)
		json_object_set_new(o, "event", ev_json(match_ev));

	if (tail_n > 0) {
		json_t *arr = json_array();
		int n = g_ev_count < tail_n ? g_ev_count : tail_n;
		for (int i = g_ev_count - n; i < g_ev_count; i++)
			json_array_append_new(arr, ev_json(&g_ev[(g_ev_head + i) % EV_MAX]));
		json_object_set_new(o, "tail", arr);
	}
	reply_json(o);
}

static void cmd_state(json_t *obj) {
	(void)obj;
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("state"));
	json_object_set_new(o, "connected", json_boolean(g_connected));
	json_object_set_new(o, "face_type", json_string(g_face_type));
	json_object_set_new(o, "tree", json_boolean(g_tree_valid));
	json_object_set_new(o, "nodes", json_integer(g_nnodes));
	json_object_set_new(o, "vars", json_integer(g_nvars));
	json_object_set_new(o, "face_uri", json_string(g_face_uri));
	if (g_listen_uri[0])
		json_object_set_new(o, "listen", json_string(g_listen_uri));
	/* All attach targets — one FACE conn serves many (session, surface). */
	int seated = 0, observing = 0, wheels = 0;
	json_t *arr = json_array();
	for (int i = 0; i < g_ntargets; i++) {
		ctl_target_t *t = &g_targets[i];
		if (target_is_seat(t)) seated++;
		else observing++;
		if (t->wheel) wheels++;
		json_t *jt = json_object();
		json_object_set_new(jt, "session", json_integer(t->session));
		json_object_set_new(jt, "surface", json_integer(t->surface));
		json_object_set_new(jt, "mode", json_string(target_is_seat(t) ? "seat" : "observe"));
		json_object_set_new(jt, "wheel", json_boolean(t->wheel));
		json_array_append_new(arr, jt);
	}
	json_object_set_new(o, "seated", json_boolean(seated > 0));
	json_object_set_new(o, "observing", json_boolean(observing > 0));
	json_object_set_new(o, "wheel", json_boolean(wheels > 0));
	json_object_set_new(o, "targets", arr);
	/* Most recent target (default for commands that omit ids). */
	ctl_target_t *last = target_last();
	json_object_set_new(o, "session", json_integer(last ? last->session : 0));
	json_object_set_new(o, "surface", json_integer(last ? last->surface : 0));
	reply_json(o);
}

static void handle_line(const char *line) {
	json_error_t jerr;
	json_t *obj = json_loads(line, 0, &jerr);
	if (!obj || !json_is_object(obj)) {
		reply_err("?", "invalid JSON object");
		json_decref(obj);
		return;
	}
	json_t *jcmd = json_object_get(obj, "cmd");
	if (!json_is_string(jcmd)) {
		reply_err("?", "need cmd");
		json_decref(obj);
		return;
	}
	const char *cmd = json_string_value(jcmd);

	if (strcmp(cmd, "sessions") == 0) cmd_sessions();
	else if (strcmp(cmd, "take") == 0) cmd_take(obj);
	else if (strcmp(cmd, "observe") == 0) cmd_observe(obj);
	else if (strcmp(cmd, "wheel") == 0) cmd_wheel(obj);
	else if (strcmp(cmd, "wheel-release") == 0) cmd_wheel_release(obj);
	else if (strcmp(cmd, "release") == 0) cmd_release(obj);
	else if (strcmp(cmd, "tree") == 0) cmd_tree(obj);
	else if (strcmp(cmd, "vars") == 0) cmd_vars();
	else if (strcmp(cmd, "var") == 0) cmd_var(obj);
	else if (strcmp(cmd, "set") == 0) cmd_set(obj);
	else if (strcmp(cmd, "signal") == 0) cmd_signal(obj);
	else if (strcmp(cmd, "screenshot") == 0) cmd_screenshot(obj);
	else if (strcmp(cmd, "wait") == 0) cmd_wait(obj);
	else if (strcmp(cmd, "state") == 0) cmd_state(obj);
	else if (strcmp(cmd, "quit") == 0) {
		reply_ok("quit");
		g_running = 0;
	} else {
		reply_err(cmd, "unknown cmd");
	}
	json_decref(obj);
}

static int read_stdin_line(char *buf, size_t cap) {
	size_t n = 0;
	while (n + 1 < cap) {
		char c;
		ssize_t r = read(STDIN_FILENO, &c, 1);
		if (r < 0) {
			if (errno == EAGAIN || errno == EWOULDBLOCK) break;
			return -1;
		}
		if (r == 0) {
			if (n == 0) return -1;
			break;
		}
		buf[n++] = c;
		if (c == '\n') break;
	}
	buf[n] = '\0';
	return (int)n;
}

static void print_usage(void) {
	fprintf(stderr,
	        "facade-ctl — face-seat session inspector (JSON-lines on stdin)\n"
	        "\n"
	        "Usage:\n"
	        "  facade-ctl [--facaded-socket URI] [--face-type NAME]\n"
	        "      REPL: one JSON object per line on stdin\n"
	        "  facade-ctl sessions\n"
	        "      one-shot FACE_SESSIONS dump\n"
	        "\n"
	        "Commands (JSON): sessions, take, observe, release, tree, vars, var,\n"
	        "  set, signal, screenshot, wait, state, quit\n"
	        "\n"
	        "FACE socket default: unix://$FACADE_HOME/sock/face.sock\n"
	        "No bind link. No --admin on the default path.\n");
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	int one_shot_sessions = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
			print_usage();
			return 0;
		} else if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc) {
			uri = argv[++i]; /* same flag faces get; points at FACE sock */
		} else if (strcmp(argv[i], "--face-type") == 0 && i + 1 < argc) {
			snprintf(g_face_type, sizeof(g_face_type), "%s", argv[++i]);
		} else if (strcmp(argv[i], "sessions") == 0) {
			one_shot_sessions = 1;
		} else if (!uri && argv[i][0] != '-') {
			uri = argv[i];
		}
	}

	if (!uri) uri = default_face_uri();
	snprintf(g_face_uri, sizeof(g_face_uri), "%s", uri);

	/* CLI tool: no log_init — stderr only (logging.md). */

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("facade-ctl starting: face=%s type=%s", g_face_uri, g_face_type);

	if (one_shot_sessions) {
		cmd_sessions();
		/* sessions does not need a long-lived loop */
		face_teardown();
		log_close();
		return 0;
	}

	/* Ready banner (matches facade-acme shape). */
	{
		json_t *o = json_object();
		json_object_set_new(o, "ok", json_true());
		json_object_set_new(o, "cmd", json_string("ready"));
		json_object_set_new(o, "face_uri", json_string(g_face_uri));
		json_object_set_new(o, "face_type", json_string(g_face_type));
		reply_json(o);
	}

	int fl = fcntl(STDIN_FILENO, F_GETFL, 0);
	if (fl >= 0)
		fcntl(STDIN_FILENO, F_SETFL, fl | O_NONBLOCK);

	char line[LINE_MAX];
	while (g_running) {
		struct pollfd fds[1];
		fds[0].fd = STDIN_FILENO;
		fds[0].events = POLLIN;

		int pr = poll(fds, 1, 50);
		if (pr < 0) {
			if (errno == EINTR) continue;
			break;
		}

		/* Always drain face events — facade_face_fd only returns f->conn,
		 * so app_srv connects would never wake the poll above. */
		if (g_face) {
			int frc = facade_face_drain(g_face);
			if (frc < 0) {
				log_warn("face drain: disconnect");
				/* Keep seat flag — user must release or quit; broker
				 * recovers via FACE_DISCONNECT if the socket drops. */
				g_connected = 0;
			}
		}

		if (fds[0].revents & (POLLIN | POLLHUP)) {
			int n = read_stdin_line(line, sizeof(line));
			if (n < 0) {
				log_info("stdin EOF, quitting");
				break;
			}
			if (n > 0)
				handle_line(line);
		}
	}

	face_teardown();
	log_info("facade-ctl exiting");
	log_close();
	return 0;
}
