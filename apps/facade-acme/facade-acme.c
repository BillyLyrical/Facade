/* facade-acme.c */
/* LLM-puppetable Blueprint host: stdio JSON-lines over libfacade-bind.
 * Signal names come from the supplied blueprint (onclick/onchange) —
 * same contract as every other app. Uses jansson for the control line. */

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

#include <facade/bind.h>
#include <facade/log.h>

#define EV_MAX 128
#define VAR_MAX 64
#define NAME_MAX 64
#define BP_MAX 65536
#define LINE_MAX 65536

typedef struct {
	char type[16]; /* "signal" | "var" */
	char name[NAME_MAX];
	uint16_t surface;
	char payload[256];
	time_t t;
	uint64_t seq; /* monotonic; survives signals clear (wait watermark) */
} acme_event_t;

typedef struct {
	char name[NAME_MAX];
	char value[256];
	uint8_t vtype;
	uint8_t from_app; /* set by acme `set` — re-published on surface ready */
} acme_var_t;

/* Wait predicate (until) — one of these. String sugar accepted too:
 * "next" | "surface" | "signal:NAME" | "var:NAME=VAL" */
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
	char eq[256];
	int has_eq;
	uint64_t after_seq;
} until_t;

static facade_bind_t *g_bind = NULL;
static volatile int g_running = 1;
static int g_registered = 0;
static char *g_bp = NULL;
static size_t g_bp_len = 0;
static char g_last_err[256] = "";

static acme_event_t g_ev[EV_MAX];
static int g_ev_head = 0;
static int g_ev_count = 0;
/* Total events ever. NOT reset by signals clear — wait {event_after}/next
 * watermark. Cleared ring + zeroed count makes "the next one" ambiguous. */
static uint64_t g_ev_seq = 0;

static acme_var_t g_vars[VAR_MAX];
static int g_var_count = 0;

static char g_sig_names[64][NAME_MAX];
static int g_sig_name_count = 0;

static volatile int g_cap_done = 0;
static volatile int g_cap_ok = 0;
static uint8_t *g_cap_png = NULL;
static uint32_t g_cap_len = 0;
static uint16_t g_cap_sid = 0;

static void sighandler(int sig) { (void)sig; g_running = 0; }

static void set_err(const char *msg) {
	snprintf(g_last_err, sizeof(g_last_err), "%s", msg ? msg : "");
}

static void reply_ok(const char *cmd) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string(cmd));
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

static void reply_err(const char *cmd, const char *err) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_false());
	json_object_set_new(o, "cmd", json_string(cmd ? cmd : "?"));
	json_object_set_new(o, "err", json_string(err ? err : "error"));
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

/* --- event ring --- */

static void ev_push(const char *type, const char *name, uint16_t sid,
                    const char *payload) {
	if (g_ev_count >= EV_MAX) {
		g_ev_head = (g_ev_head + 1) % EV_MAX;
		g_ev_count--;
	}
	int idx = (g_ev_head + g_ev_count) % EV_MAX;
	acme_event_t *e = &g_ev[idx];
	snprintf(e->type, sizeof(e->type), "%s", type);
	snprintf(e->name, sizeof(e->name), "%s", name ? name : "");
	e->surface = sid;
	snprintf(e->payload, sizeof(e->payload), "%s", payload ? payload : "");
	e->t = time(NULL);
	e->seq = ++g_ev_seq;
	g_ev_count++;
}

static json_t *ev_json(const acme_event_t *e) {
	json_t *ev = json_object();
	json_object_set_new(ev, "t", json_integer((json_int_t)e->t));
	json_object_set_new(ev, "seq", json_integer((json_int_t)e->seq));
	json_object_set_new(ev, "type", json_string(e->type));
	json_object_set_new(ev, "name", json_string(e->name));
	json_object_set_new(ev, "surface", json_integer(e->surface));
	json_object_set_new(ev, "payload", json_string(e->payload));
	return ev;
}

static void payload_to_str(uint8_t type, const void *val, uint16_t val_len,
                           char *out, size_t cap) {
	out[0] = '\0';
	if (!val) return;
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
		snprintf(out, cap, "%d", *(const int32_t *)val);
		break;
	case TAG_FLOAT:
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

static void var_set_cache(const char *name, const char *value, uint8_t vtype,
                          uint8_t from_app) {
	for (int i = 0; i < g_var_count; i++) {
		if (strcmp(g_vars[i].name, name) == 0) {
			snprintf(g_vars[i].value, sizeof(g_vars[i].value), "%s", value);
			g_vars[i].vtype = vtype;
			g_vars[i].from_app = from_app;
			return;
		}
	}
	if (g_var_count >= VAR_MAX) return;
	snprintf(g_vars[g_var_count].name, sizeof(g_vars[0].name), "%s", name);
	snprintf(g_vars[g_var_count].value, sizeof(g_vars[0].value), "%s", value);
	g_vars[g_var_count].vtype = vtype;
	g_vars[g_var_count].from_app = from_app;
	g_var_count++;
}

static const acme_var_t *var_get(const char *name) {
	for (int i = 0; i < g_var_count; i++)
		if (strcmp(g_vars[i].name, name) == 0)
			return &g_vars[i];
	return NULL;
}

/* --- callbacks --- */

static void on_acme_signal(facade_bind_t *b, uint16_t surface_id,
                           const char *name, uint8_t type,
                           const void *val, uint16_t val_len, void *ud) {
	(void)b; (void)ud;
	char payload[256];
	payload_to_str(type, val, val_len, payload, sizeof(payload));
	ev_push("signal", name, surface_id, payload);
	log_info("facade-acme: signal '%s' sid=%u payload='%s'",
	         name, surface_id, payload);
}

static void on_acme_var(facade_bind_t *b, uint16_t surface_id,
                        const char *name, uint8_t type,
                        const void *val, uint16_t val_len, void *ud) {
	(void)b; (void)ud;
	char payload[256];
	payload_to_str(type, val, val_len, payload, sizeof(payload));
	var_set_cache(name, payload, type, 0);
	ev_push("var", name, surface_id, payload);
}

static void on_capture(facade_bind_t *b, uint16_t surface_id,
                       const uint8_t *png, uint32_t png_len, void *ud) {
	(void)b; (void)ud;
	g_cap_sid = surface_id;
	g_cap_ok = (png && png_len > 0);
	g_cap_len = png_len;
	free(g_cap_png);
	g_cap_png = NULL;
	if (g_cap_ok) {
		g_cap_png = malloc(png_len);
		if (g_cap_png) memcpy(g_cap_png, png, png_len);
		else g_cap_ok = 0;
	}
	g_cap_done = 1;
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_info("facade-acme: disconnected");
	g_running = 0;
}

static void on_face_crashed(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("facade-acme: face crashed");
	ev_push("signal", "_face_crashed", 0, "");
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)text; (void)ud;
	char p[64];
	snprintf(p, sizeof(p), "reason=%u remaining=%u", reason, remaining);
	ev_push("signal", "_surface_closed", surface_id, p);
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)reason; (void)ud;
	ev_push("signal", "_surface_ready", surface_id, "");
	/* Fresh seat — re-publish what acme set (face-originated vars stay). */
	for (int i = 0; i < g_var_count; i++) {
		acme_var_t *v = &g_vars[i];
		if (!v->from_app) continue;
		switch (v->vtype) {
		case TAG_INT:
			facade_bind_send_var_int_to(b, surface_id, v->name,
			                           (int32_t)strtol(v->value, NULL, 10));
			break;
		case TAG_FLOAT:
			facade_bind_send_var_float_to(b, surface_id, v->name,
			                             strtod(v->value, NULL));
			break;
		case TAG_BOOL:
			facade_bind_send_var_bool_to(b, surface_id, v->name,
			                             strcmp(v->value, "true") == 0 ||
			                             strcmp(v->value, "1") == 0);
			break;
		default:
			facade_bind_send_var_string_to(b, surface_id, v->name, v->value);
			break;
		}
	}
}

/* --- blueprint → signal names (from the bp we were given) --- */

static void register_signals_from_bp(const char *bp) {
	const char *keys[] = { "onclick(", "onchange(", NULL };
	for (int k = 0; keys[k]; k++) {
		const char *p = bp;
		size_t klen = strlen(keys[k]);
		while ((p = strstr(p, keys[k])) != NULL) {
			p += klen;
			if (*p != '"') continue;
			p++;
			char name[NAME_MAX];
			size_t n = 0;
			while (*p && *p != '"' && n + 1 < sizeof(name))
				name[n++] = *p++;
			name[n] = '\0';
			if (*p == '"') p++;
			if (!name[0]) continue;

			int seen = 0;
			for (int i = 0; i < g_sig_name_count; i++) {
				if (strcmp(g_sig_names[i], name) == 0) { seen = 1; break; }
			}
			if (seen) continue;
			if (g_sig_name_count >= (int)(sizeof(g_sig_names) / sizeof(g_sig_names[0])))
				break;
			if (facade_bind_on_signal(g_bind, name, on_acme_signal, NULL) != 0) {
				log_warn("facade-acme: on_signal(%s) failed", name);
				continue;
			}
			snprintf(g_sig_names[g_sig_name_count], NAME_MAX, "%s", name);
			g_sig_name_count++;
			log_info("facade-acme: registered signal '%s'", name);
		}
	}
}

/* --- load / reload --- */

static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) { fclose(f); return NULL; }
	char *buf = malloc((size_t)len + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, (size_t)len, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static int do_load(const char *bp_text, int is_reload) {
	if (!bp_text || !*bp_text) {
		set_err("empty blueprint");
		return -1;
	}
	free(g_bp);
	g_bp = strdup(bp_text);
	if (!g_bp) {
		set_err("oom");
		return -1;
	}
	g_bp_len = strlen(g_bp);

	register_signals_from_bp(g_bp);

	int rc;
	if (!g_registered || !is_reload) {
		rc = facade_bind_register(g_bind, g_bp);
		if (rc == 0) g_registered = 1;
	} else {
		rc = facade_bind_reload(g_bind, g_bp);
	}
	if (rc != 0) {
		set_err(facade_bind_error_string(rc));
		return -1;
	}
	set_err("");
	return 0;
}

/* --- set helpers --- */

typedef struct {
	const char *var;
	const char *sval;
	long ival;
	double fval;
	int bval;
	int kind; /* jv */
	int rc;
} set_ctx_t;

enum { JV_STR = 0, JV_INT, JV_FLOAT, JV_BOOL };

static void set_on_surface(facade_bind_t *b, uint16_t sid, void *ud) {
	set_ctx_t *c = ud;
	int rc = 0;
	switch (c->kind) {
	case JV_STR:
		rc = facade_bind_send_var_string_to(b, sid, c->var, c->sval);
		break;
	case JV_INT:
		rc = facade_bind_send_var_int_to(b, sid, c->var, (int32_t)c->ival);
		break;
	case JV_FLOAT:
		rc = facade_bind_send_var_float_to(b, sid, c->var, c->fval);
		break;
	case JV_BOOL:
		rc = facade_bind_send_var_bool_to(b, sid, c->var, c->bval);
		break;
	default:
		rc = -1;
		break;
	}
	if (rc != 0) c->rc = rc;
}

static void for_each_surface(void (*fn)(facade_bind_t *, uint16_t, void *),
                             void *ud) {
	uint32_t n = facade_bind_surface_count(g_bind);
	for (uint32_t i = 0; i < n; i++) {
		uint16_t sid = facade_bind_surface_at(g_bind, (int)i);
		if (sid) fn(g_bind, sid, ud);
	}
}

/* --- commands --- */

static void cmd_load(json_t *obj, int is_reload) {
	const char *cmd = is_reload ? "reload" : "load";
	json_t *jbp = json_object_get(obj, "bp");
	json_t *jpath = json_object_get(obj, "path");
	char *text = NULL;
	int free_text = 0;

	if (json_is_string(jbp)) {
		text = (char *)json_string_value(jbp);
	} else if (json_is_string(jpath)) {
		text = read_file(json_string_value(jpath));
		free_text = 1;
		if (!text) {
			reply_err(cmd, "cannot read path");
			return;
		}
	} else {
		reply_err(cmd, "need bp or path");
		return;
	}

	int rc = do_load(text, is_reload);
	if (free_text) free(text);
	if (rc != 0) {
		reply_err(cmd, g_last_err);
		return;
	}

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string(cmd));
	json_object_set_new(o, "bp_len", json_integer((json_int_t)g_bp_len));
	json_object_set_new(o, "signals", json_integer(g_sig_name_count));
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

static void cmd_set(json_t *obj) {
	json_t *jvar = json_object_get(obj, "var");
	json_t *jval = json_object_get(obj, "value");
	if (!json_is_string(jvar) || !json_string_value(jvar)[0]) {
		reply_err("set", "need var");
		return;
	}
	if (!jval || json_is_null(jval)) {
		reply_err("set", "need value");
		return;
	}
	const char *var = json_string_value(jvar);

	set_ctx_t c;
	memset(&c, 0, sizeof(c));
	c.var = var;
	char cache[256];
	cache[0] = '\0';

	if (json_is_string(jval)) {
		c.kind = JV_STR;
		c.sval = json_string_value(jval);
		snprintf(cache, sizeof(cache), "%s", c.sval);
	} else if (json_is_boolean(jval)) {
		c.kind = JV_BOOL;
		c.bval = json_boolean_value(jval);
		snprintf(cache, sizeof(cache), "%s", c.bval ? "true" : "false");
	} else if (json_is_integer(jval)) {
		c.kind = JV_INT;
		c.ival = (long)json_integer_value(jval);
		snprintf(cache, sizeof(cache), "%ld", c.ival);
	} else if (json_is_real(jval)) {
		c.kind = JV_FLOAT;
		c.fval = json_real_value(jval);
		snprintf(cache, sizeof(cache), "%g", c.fval);
	} else {
		reply_err("set", "unsupported value type");
		return;
	}

	var_set_cache(var, cache,
	              c.kind == JV_STR ? TAG_STRING :
	              c.kind == JV_INT ? TAG_INT :
	              c.kind == JV_FLOAT ? TAG_FLOAT : TAG_BOOL, 1);

	json_t *jsid = json_object_get(obj, "surface");
	if (json_is_integer(jsid)) {
		set_on_surface(g_bind, (uint16_t)json_integer_value(jsid), &c);
	} else {
		if (facade_bind_surface_count(g_bind) == 0) {
			reply_err("set", "no surfaces");
			return;
		}
		for_each_surface(set_on_surface, &c);
	}
	if (c.rc != 0) {
		reply_err("set", facade_bind_error_string(c.rc));
		return;
	}
	reply_ok("set");
}

static void cmd_get(json_t *obj) {
	json_t *jvar = json_object_get(obj, "var");
	if (!json_is_string(jvar) || !json_string_value(jvar)[0]) {
		reply_err("get", "need var");
		return;
	}
	const char *var = json_string_value(jvar);
	for (int i = 0; i < g_var_count; i++) {
		if (strcmp(g_vars[i].name, var) == 0) {
			json_t *o = json_object();
			json_object_set_new(o, "ok", json_true());
			json_object_set_new(o, "cmd", json_string("get"));
			json_object_set_new(o, "var", json_string(var));
			json_object_set_new(o, "value", json_string(g_vars[i].value));
			char *s = json_dumps(o, JSON_COMPACT);
			printf("%s\n", s ? s : "{\"ok\":false}");
			free(s);
			json_decref(o);
			fflush(stdout);
			return;
		}
	}
	reply_err("get", "unknown var");
}

static void cmd_state(void) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("state"));
	json_object_set_new(o, "registered", json_boolean(g_registered));
	json_object_set_new(o, "bp_len", json_integer((json_int_t)g_bp_len));
	json_object_set_new(o, "signals", json_integer(g_sig_name_count));
	json_object_set_new(o, "events", json_integer(g_ev_count));
	json_object_set_new(o, "last_err", json_string(g_last_err));

	json_t *surfs = json_array();
	uint32_t n = facade_bind_surface_count(g_bind);
	for (uint32_t i = 0; i < n; i++)
		json_array_append_new(surfs, json_integer(facade_bind_surface_at(g_bind, (int)i)));
	json_object_set_new(o, "surfaces", surfs);

	json_t *vars = json_object();
	for (int i = 0; i < g_var_count; i++)
		json_object_set_new(vars, g_vars[i].name, json_string(g_vars[i].value));
	json_object_set_new(o, "vars", vars);

	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

static void cmd_signals(json_t *obj) {
	int clear = 0;
	json_t *jc = json_object_get(obj, "clear");
	if (json_is_boolean(jc)) clear = json_boolean_value(jc);

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("signals"));
	json_object_set_new(o, "seq", json_integer((json_int_t)g_ev_seq));
	json_t *arr = json_array();
	for (int i = 0; i < g_ev_count; i++)
		json_array_append_new(arr, ev_json(&g_ev[(g_ev_head + i) % EV_MAX]));
	json_object_set_new(o, "events", arr);
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);

	if (clear) {
		g_ev_head = 0;
		g_ev_count = 0;
	}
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
	snprintf(err, errcap,
	         "until needs surface|next|signal|var|event_after");
	return -1;
}

/* State predicates: true now, no event required. */
static int until_state_met(const until_t *u) {
	if (u->kind == UNTIL_SURFACE)
		return facade_bind_surface_count(g_bind) > 0;
	if (u->kind == UNTIL_VAR && u->name[0]) {
		const acme_var_t *v = var_get(u->name);
		if (!v) return 0;
		if (!u->has_eq) return 1;
		return strcmp(v->value, u->eq) == 0;
	}
	return 0;
}

/* Event predicates: does this event satisfy until?
 * kind_out receives "signal"|"var"|"event"|"surface". */
static int until_event_met(const until_t *u, const acme_event_t *e,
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
		/* surface is state, but its ready event is a valid wake */
		if (strcmp(e->name, "_surface_ready") == 0) {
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

	/* ms = timeout_ms (legacy name). Defaults: predicate → 30s hard cap,
	 * bare wait → 100ms pump (legacy). */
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
		u.after_seq = entry_seq; /* NEXT = anything after entry */
	if (u.kind == UNTIL_NEXT) u.kind = UNTIL_AFTER;

	const char *match_kind = NULL;
	const acme_event_t *match_ev = NULL;
	const char *why = NULL;
	long elapsed = 0;
	time_t last_ev_wall = time(NULL);

	/* Already-true state predicates return immediately (var eq set). */
	if (until_state_met(&u)) {
		why = "match";
		match_kind = (u.kind == UNTIL_SURFACE) ? "surface" : "var";
	}
	/* event_after: N also matches events already in the ring (replay
	 * from watermark). NEXT was rewritten to AFTER with entry_seq, so
	 * it only sees events that arrive during the wait. */
	if (!why && u.kind == UNTIL_AFTER) {
		for (int i = 0; i < g_ev_count; i++) {
			const acme_event_t *e = &g_ev[(g_ev_head + i) % EV_MAX];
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
		int rc = facade_bind_poll(g_bind, (int)slice);
		if (rc < 0) {
			reply_err("wait", facade_bind_error_string(rc));
			return;
		}
		elapsed += slice;

		if (g_ev_seq != before) {
			last_ev_wall = time(NULL);
			/* Scan the tail of the ring for a matching new event. */
			for (int i = g_ev_count - 1; i >= 0; i--) {
				const acme_event_t *e = &g_ev[(g_ev_head + i) % EV_MAX];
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
			why = "deadline"; /* bare wait, no clocks → single pump slice */
	}
	if (!why) why = "deadline"; /* stopped / not running */

	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("wait"));
	json_object_set_new(o, "why", json_string(why));
	if (match_kind)
		json_object_set_new(o, "match_kind", json_string(match_kind));
	json_object_set_new(o, "seq", json_integer((json_int_t)g_ev_seq));
	json_object_set_new(o, "ms", json_integer(elapsed));
	json_object_set_new(o, "events", json_integer(g_ev_count));
	json_object_set_new(o, "surfaces",
	                    json_integer((json_int_t)facade_bind_surface_count(g_bind)));
	if (match_ev)
		json_object_set_new(o, "event", ev_json(match_ev));

	if (tail_n > 0) {
		json_t *arr = json_array();
		int n = g_ev_count < tail_n ? g_ev_count : tail_n;
		for (int i = g_ev_count - n; i < g_ev_count; i++)
			json_array_append_new(arr, ev_json(&g_ev[(g_ev_head + i) % EV_MAX]));
		json_object_set_new(o, "tail", arr);
	}

	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

/* PNG IHDR: sig(8) + len(4) + "IHDR"(4) + width(4) + height(4) */
static void png_size(const uint8_t *png, uint32_t len, int *w, int *h) {
	*w = *h = 0;
	if (!png || len < 24) return;
	if (png[12] != 'I' || png[13] != 'H' || png[14] != 'D' || png[15] != 'R')
		return;
	*w = (png[16] << 24) | (png[17] << 16) | (png[18] << 8) | png[19];
	*h = (png[20] << 24) | (png[21] << 16) | (png[22] << 8) | png[23];
}

/* Capture one surface via the face toolkit (never X11 root).
 * Writes PNG to `path`. Fills out_w/out_h. Returns 0 or -1.
 */
static int capture_one(uint16_t sid, const char *path,
                       int timeout_ms, int *out_w, int *out_h) {
	g_cap_done = 0;
	g_cap_ok = 0;
	g_cap_len = 0;

	int rc = facade_bind_capture_surface(g_bind, sid);
	if (rc != 0) return -1;
	int polls = timeout_ms / 50;
	if (polls < 1) polls = 1;
	for (int i = 0; i < polls && !g_cap_done && g_running; i++)
		facade_bind_poll(g_bind, 50);
	if (!g_cap_done || !g_cap_ok || !g_cap_png) return -1;

	if (path && path[0]) {
		FILE *f = fopen(path, "wb");
		if (!f) return -1;
		size_t w = fwrite(g_cap_png, 1, g_cap_len, f);
		fclose(f);
		if (w != g_cap_len) return -1;
	}
	png_size(g_cap_png, g_cap_len, out_w, out_h);
	return 0;
}

/* base64 (RFC 4648) — used when screenshot has no `path` */
static char *b64_encode(const uint8_t *in, size_t n) {
	static const char tab[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t out_n = 4 * ((n + 2) / 3);
	char *out = malloc(out_n + 1);
	if (!out) return NULL;
	size_t o = 0;
	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)in[i] << 16;
		if (i + 1 < n) v |= (uint32_t)in[i + 1] << 8;
		if (i + 2 < n) v |= in[i + 2];
		out[o++] = tab[(v >> 18) & 63];
		out[o++] = tab[(v >> 12) & 63];
		out[o++] = (i + 1 < n) ? tab[(v >> 6) & 63] : '=';
		out[o++] = (i + 2 < n) ? tab[v & 63] : '=';
	}
	out[o] = '\0';
	return out;
}

static void cmd_screenshot(json_t *obj) {
	/* path is optional — omit it and the PNG comes back as png_b64. */
	json_t *jpath = json_object_get(obj, "path");
	const char *path = (json_is_string(jpath) && json_string_value(jpath)[0])
	                   ? json_string_value(jpath) : NULL;

	int timeout_ms = 3000;
	json_t *jto = json_object_get(obj, "timeout_ms");
	if (json_is_integer(jto)) {
		long v = (long)json_integer_value(jto);
		if (v > 0 && v < 60000) timeout_ms = (int)v;
	}

	int capture_all = json_is_true(json_object_get(obj, "all"));

	uint16_t sid = 0;
	json_t *jsid = json_object_get(obj, "surface");
	if (json_is_integer(jsid)) {
		sid = (uint16_t)json_integer_value(jsid);
		capture_all = 0;
	} else if (!capture_all) {
		if (facade_bind_surface_count(g_bind) == 0) {
			reply_err("screenshot", "no surfaces");
			return;
		}
		sid = facade_bind_surface_at(g_bind, 0);
	}

	if (capture_all) {
		uint32_t n = facade_bind_surface_count(g_bind);
		if (n == 0) {
			reply_err("screenshot", "no surfaces");
			return;
		}
		json_t *arr = json_array();
		uint32_t ok = 0;
		for (uint32_t i = 0; i < n; i++) {
			uint16_t s = facade_bind_surface_at(g_bind, (int)i);
			char p[2048];
			p[0] = '\0';
			const char *dot = path ? strrchr(path, '.') : NULL;
			if (path) {
				if (dot && dot != path) {
					size_t stem = (size_t)(dot - path);
					if (stem >= sizeof(p) - 32) stem = sizeof(p) - 32;
					snprintf(p, sizeof(p), "%.*s-%u%s", (int)stem, path, s, dot);
				} else {
					snprintf(p, sizeof(p), "%s-%u", path, s);
				}
			}
			int w = 0, h = 0;
			const char *use_p = path ? p : NULL;
			if (capture_one(s, use_p, timeout_ms, &w, &h) != 0) continue;
			json_t *e = json_object();
			json_object_set_new(e, "surface", json_integer(s));
			if (use_p)
				json_object_set_new(e, "path", json_string(p));
			json_object_set_new(e, "width", json_integer(w));
			json_object_set_new(e, "height", json_integer(h));
			if (g_cap_png) {
				char *b64 = b64_encode(g_cap_png, g_cap_len);
				if (b64) {
					json_object_set_new(e, "png_b64", json_string(b64));
					free(b64);
				}
			}
			json_array_append_new(arr, e);
			ok++;
		}
		if (ok == 0) {
			json_decref(arr);
			reply_err("screenshot", "capture failed or unsupported");
			return;
		}
		json_t *o = json_object();
		json_object_set_new(o, "ok", json_true());
		json_object_set_new(o, "cmd", json_string("screenshot"));
		json_object_set_new(o, "all", json_true());
		json_object_set_new(o, "shots", arr);
		char *s = json_dumps(o, JSON_COMPACT);
		printf("%s\n", s ? s : "{\"ok\":false}");
		free(s);
		json_decref(o);
		fflush(stdout);
		return;
	}

	int w = 0, h = 0;
	if (capture_one(sid, path, timeout_ms, &w, &h) != 0) {
		if (!g_cap_done)
			reply_err("screenshot", "timeout");
		else
			reply_err("screenshot", "capture failed or unsupported");
		return;
	}
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("screenshot"));
	if (path)
		json_object_set_new(o, "path", json_string(path));
	json_object_set_new(o, "bytes", json_integer((json_int_t)g_cap_len));
	json_object_set_new(o, "surface", json_integer(g_cap_sid));
	json_object_set_new(o, "width", json_integer(w));
	json_object_set_new(o, "height", json_integer(h));
	/* Inline is the agent path — always include png_b64. */
	{
		char *b64 = b64_encode(g_cap_png, g_cap_len);
		if (b64) {
			json_object_set_new(o, "png_b64", json_string(b64));
			free(b64);
		}
	}
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
}

static void cmd_surfaces(void) {
	json_t *o = json_object();
	json_object_set_new(o, "ok", json_true());
	json_object_set_new(o, "cmd", json_string("surfaces"));
	json_t *arr = json_array();
	uint32_t n = facade_bind_surface_count(g_bind);
	for (uint32_t i = 0; i < n; i++)
		json_array_append_new(arr, json_integer(facade_bind_surface_at(g_bind, (int)i)));
	json_object_set_new(o, "surfaces", arr);
	char *s = json_dumps(o, JSON_COMPACT);
	printf("%s\n", s ? s : "{\"ok\":false}");
	free(s);
	json_decref(o);
	fflush(stdout);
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

	if (strcmp(cmd, "load") == 0) cmd_load(obj, 0);
	else if (strcmp(cmd, "reload") == 0) cmd_load(obj, 1);
	else if (strcmp(cmd, "set") == 0) cmd_set(obj);
	else if (strcmp(cmd, "get") == 0) cmd_get(obj);
	else if (strcmp(cmd, "state") == 0) cmd_state();
	else if (strcmp(cmd, "signals") == 0) cmd_signals(obj);
	else if (strcmp(cmd, "wait") == 0) cmd_wait(obj);
	else if (strcmp(cmd, "screenshot") == 0) cmd_screenshot(obj);
	else if (strcmp(cmd, "surfaces") == 0) cmd_surfaces();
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

int main(int argc, char **argv) {
	const char *uri = NULL;
	const char *bp_file = NULL;
	const char *bp_text = NULL;
	const char *app_name = "facade-acme";

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--bp") == 0 && i + 1 < argc)
			bp_file = argv[++i];
		else if (strcmp(argv[i], "--bp-text") == 0 && i + 1 < argc)
			bp_text = argv[++i];
		else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc)
			app_name = argv[++i];
		else if (!uri && argv[i][0] != '-')
			uri = argv[i];
	}

	const char *mh = getenv("FACADE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char mbuf[512];
		snprintf(mbuf, sizeof(mbuf), "%s/.facade", h ? h : "/tmp");
		mh = mbuf;
	}
	if (!uri)
		uri = getenv("FACADE_BROKER_URI");
	if (!uri) {
		static char buf[640];
		snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		uri = buf;
	}

	char log_path[640];
	snprintf(log_path, sizeof(log_path), "%s/log/facade-acme.log", mh);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("facade-acme starting: uri=%s name=%s", uri, app_name);

	g_bind = facade_bind_connect(uri);
	if (!g_bind) {
		reply_err("connect", "connect failed");
		log_error("connect to %s failed", uri);
		return 1;
	}

	facade_bind_on_var_all(g_bind, on_acme_var, NULL);
	facade_bind_on_face_crashed(g_bind, on_face_crashed, NULL);
	facade_bind_on_disconnected(g_bind, on_disconnected, NULL);
	facade_bind_on_surface_closed(g_bind, on_surface_closed, NULL);
	facade_bind_on_surface_ready(g_bind, on_surface_ready, NULL);
	facade_bind_on_capture(g_bind, on_capture, NULL);

	int rc = facade_bind_hello(g_bind, app_name, 0);
	if (rc != 0) {
		reply_err("hello", facade_bind_error_string(rc));
		facade_bind_disconnect(g_bind);
		return 1;
	}

	if (bp_text) {
		if (do_load(bp_text, 0) != 0)
			log_error("initial bp-text failed: %s", g_last_err);
	} else if (bp_file) {
		char *t = read_file(bp_file);
		if (!t) {
			reply_err("load", "cannot read bp");
			facade_bind_disconnect(g_bind);
			return 1;
		}
		int lrc = do_load(t, 0);
		free(t);
		if (lrc != 0)
			log_error("initial bp failed: %s", g_last_err);
	}

	{
		json_t *o = json_object();
		json_object_set_new(o, "ok", json_true());
		json_object_set_new(o, "cmd", json_string("ready"));
		json_object_set_new(o, "registered", json_boolean(g_registered));
		char *s = json_dumps(o, JSON_COMPACT);
		printf("%s\n", s ? s : "{\"ok\":false}");
		free(s);
		json_decref(o);
		fflush(stdout);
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

		/* Always drain bind events — facade_bind_fd returns only one fd
		 * (face_conn or b->conn), so events on the other are missed. */
		int brc = facade_bind_drain(g_bind);
		if (brc < 0) {
			log_error("bind drain: %s", facade_bind_error_string(brc));
			break;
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

	if (g_registered)
		facade_bind_quit(g_bind);
	facade_bind_disconnect(g_bind);
	free(g_bp);
	free(g_cap_png);
	log_info("facade-acme exiting");
	log_close();
	return 0;
}
