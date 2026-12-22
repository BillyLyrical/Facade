/* main.c */
/* visage — Facaded Face explorer: try faces live, commit choice to registry */

#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

#include <facade/bind.h>
#include <facade/wire.h>
#include <facade/log.h>
#include "../../facade/src/var_debug.h"

#define MAX_APPS   32
#define MAX_FACES  16
#define MAX_LOGICS 32
#define MAX_BPS    64

static facade_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;
static volatile int g_remaining = 1;

/* Parallel lists refreshed from STATE_* (ComboBox onchange sends an index). */
static char g_apps[MAX_APPS][64];
static int  g_app_count;
static char g_faces[MAX_FACES][64];
static int  g_face_count;
static char g_selected_app[64];
static char g_selected_face[64];

static char g_logic_name[MAX_LOGICS][64];
static char g_logic_bp[MAX_LOGICS][128];
static char g_logic_face[MAX_LOGICS][64];
static int  g_logic_count;

static char g_bp_logic[MAX_BPS][64];
static char g_bp_name[MAX_BPS][64];
static int  g_bp_count;

static void sighandler(int sig) { (void)sig; g_remaining = 0; }
static void update_registry_label(void);

static void status(const char *msg) {
	if (bind && g_surface_id)
		facade_bind_send_var_string_to(bind, g_surface_id, "status", msg);
}

static void set_var(const char *name, const char *val) {
	if (bind && g_surface_id)
		facade_bind_send_var_string_to(bind, g_surface_id, name, val);
}

static int read_wire_str(const uint8_t *payload, uint16_t len, uint16_t *off,
                         char *out, int out_cap) {
	if (*off + 2 > len) return -1;
	uint16_t slen = (uint16_t)payload[*off] | ((uint16_t)payload[*off + 1] << 8);
	*off += 2;
	if (*off + slen > len) return -1;
	int n = slen < (uint16_t)(out_cap - 1) ? slen : out_cap - 1;
	memcpy(out, payload + *off, n);
	out[n] = '\0';
	*off += slen;
	return 0;
}

/* Comma-join helper for ComboBox options / display labels. */
static void join_list(char *out, size_t out_cap,
                      char items[][64], int count, const char *sep) {
	size_t pos = 0;
	out[0] = '\0';
	for (int i = 0; i < count; i++) {
		int w = snprintf(out + pos, out_cap - pos, "%s%s",
		                 i ? sep : "", items[i]);
		if (w < 0 || (size_t)w >= out_cap - pos) {
			out[out_cap - 1] = '\0';
			return;
		}
		pos += (size_t)w;
	}
}

/* ComboBox onchange: veneer sends "0","1",…; accept bare name too. */
static int pick_from_list(const char *val, char items[][64], int count,
                          char *out, size_t out_cap) {
	if (!val || !*val || count <= 0) return -1;
	char *end = NULL;
	long idx = strtol(val, &end, 10);
	if (end && *end == '\0' && idx >= 0 && idx < count) {
		snprintf(out, out_cap, "%s", items[idx]);
		return 0;
	}
	/* Non-numeric: match exact name. */
	for (int i = 0; i < count; i++) {
		if (strcmp(items[i], val) == 0) {
			snprintf(out, out_cap, "%s", items[i]);
			return 0;
		}
	}
	return -1;
}

/* --- STATE handlers --- */

/* STATE_SESSIONS: u32 id, str name, str identity, u8 admin, u8 active */
static void handle_state_sessions(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	char names[MAX_APPS][64];
	int n = 0;

	for (uint16_t i = 0; i < count && off < len && n < MAX_APPS; i++) {
		char name[64], identity[64];
		if (off + 4 > len) break;
		off += 4;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (read_wire_str(payload, len, &off, identity, sizeof(identity)) < 0) break;
		if (off + 2 > len) break;
		off += 2; /* admin, active */

		int dup = 0;
		for (int j = 0; j < n; j++) {
			if (strcmp(names[j], name) == 0) { dup = 1; break; }
		}
		if (!dup && name[0]) {
			snprintf(names[n], sizeof(names[n]), "%s", name);
			n++;
		}
	}

	memcpy(g_apps, names, sizeof(names[0]) * (size_t)n);
	g_app_count = n;

	static char last_app_opts[1024];
	char opts[1024];
	join_list(opts, sizeof(opts), g_apps, g_app_count, ",");
	if (strcmp(opts, last_app_opts) != 0) {
		set_var("app_options", opts);
		snprintf(last_app_opts, sizeof(last_app_opts), "%s", opts);
	}

	char disp[1024];
	if (g_app_count == 0)
		snprintf(disp, sizeof(disp), "(none)");
	else
		join_list(disp, sizeof(disp), g_apps, g_app_count, " · ");
	set_var("apps", disp);

	/* Keep selection valid; default to first entry when nothing picked yet. */
	if (g_selected_app[0]) {
		int ok = 0;
		for (int i = 0; i < g_app_count; i++)
			if (strcmp(g_apps[i], g_selected_app) == 0) { ok = 1; break; }
		if (!ok) g_selected_app[0] = '\0';
	}
	if (!g_selected_app[0] && g_app_count > 0) {
		snprintf(g_selected_app, sizeof(g_selected_app), "%s", g_apps[0]);
		set_var("app_pick_label", g_selected_app);
	}
	log_info("visage: apps: %s", disp);
}

/* STATE_FACES: str id, str path, str name, u8 is_default */
static void handle_state_faces(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	int n = 0;

	for (uint16_t i = 0; i < count && off < len && n < MAX_FACES; i++) {
		char id[64], path[256], name[64];
		if (read_wire_str(payload, len, &off, id, sizeof(id)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (off + 1 > len) break;
		uint8_t is_default = payload[off++];
		(void)path; (void)name; (void)is_default;
		if (id[0]) {
			snprintf(g_faces[n], sizeof(g_faces[n]), "%s", id);
			n++;
		}
	}
	g_face_count = n;

	/* Only push options when the list actually changes — veneer rebuilds
	 * the combo on every set_var, which used to snap selection to 0. */
	static char last_face_opts[512];
	char opts[512];
	join_list(opts, sizeof(opts), g_faces, g_face_count, ",");
	if (strcmp(opts, last_face_opts) != 0) {
		set_var("face_options", opts);
		snprintf(last_face_opts, sizeof(last_face_opts), "%s", opts);
		vd("VISAGE push_face_options '%s'", opts);
	} else {
		vd("VISAGE skip_face_opts (unchanged) '%s'", opts);
	}

	char disp[512];
	if (g_face_count == 0)
		snprintf(disp, sizeof(disp), "(none — Scan in groucho?)");
	else
		join_list(disp, sizeof(disp), g_faces, g_face_count, " · ");
	set_var("faces", disp);

	if (g_selected_face[0]) {
		int ok = 0;
		for (int i = 0; i < g_face_count; i++)
			if (strcmp(g_faces[i], g_selected_face) == 0) { ok = 1; break; }
		if (!ok) g_selected_face[0] = '\0';
	}
	if (!g_selected_face[0] && g_face_count > 0) {
		snprintf(g_selected_face, sizeof(g_selected_face), "%s", g_faces[0]);
		set_var("face_pick_label", g_selected_face);
	}
	log_info("visage: faces: %s (sel=%s)", disp,
	         g_selected_face[0] ? g_selected_face : "-");
}

/* STATE_LOGICS: str logic, str bp, str face, u8 auto_launch */
static void handle_state_logics(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	int n = 0;

	for (uint16_t i = 0; i < count && off < len && n < MAX_LOGICS; i++) {
		char logic[64], bp[128], face[64];
		if (read_wire_str(payload, len, &off, logic, sizeof(logic)) < 0) break;
		if (read_wire_str(payload, len, &off, bp, sizeof(bp)) < 0) break;
		if (read_wire_str(payload, len, &off, face, sizeof(face)) < 0) break;
		if (off + 1 > len) break;
		off += 1; /* auto_launch */
		snprintf(g_logic_name[n], sizeof(g_logic_name[n]), "%s", logic);
		snprintf(g_logic_bp[n], sizeof(g_logic_bp[n]), "%s", bp);
		snprintf(g_logic_face[n], sizeof(g_logic_face[n]), "%s", face);
		n++;
	}
	g_logic_count = n;
	log_info("visage: logics: %d", g_logic_count);
	update_registry_label();
}

/* STATE_BLUEPRINTS: str logic, str name, str path */
static void handle_state_blueprints(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	int n = 0;

	for (uint16_t i = 0; i < count && off < len && n < MAX_BPS; i++) {
		char logic[64], name[64], path[256];
		if (read_wire_str(payload, len, &off, logic, sizeof(logic)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		snprintf(g_bp_logic[n], sizeof(g_bp_logic[n]), "%s", logic);
		snprintf(g_bp_name[n], sizeof(g_bp_name[n]), "%s", name);
		n++;
	}
	g_bp_count = n;
	log_info("visage: blueprints: %d", g_bp_count);
}

static int find_logic(const char *app) {
	for (int i = 0; i < g_logic_count; i++)
		if (strcmp(g_logic_name[i], app) == 0) return i;
	return -1;
}

static int find_bp_for_logic(const char *app, char *out, size_t out_cap) {
	for (int i = 0; i < g_bp_count; i++) {
		if (strcmp(g_bp_logic[i], app) == 0) {
			snprintf(out, out_cap, "%s", g_bp_name[i]);
			return 0;
		}
	}
	return -1;
}

static void update_registry_label(void) {
	char buf[256];
	if (!g_selected_app[0]) {
		snprintf(buf, sizeof(buf), "—");
	} else {
		int li = find_logic(g_selected_app);
		if (li >= 0 && g_logic_face[li][0])
			snprintf(buf, sizeof(buf), "%s → %s",
			         g_selected_app, g_logic_face[li]);
		else
			snprintf(buf, sizeof(buf), "%s → (not registered)",
			         g_selected_app);
	}
	set_var("registry", buf);
}

static void refresh_all(void) {
	if (!bind) return;
	facade_bind_cmd_query_sessions(bind);
	facade_bind_cmd_query_faces(bind);
	facade_bind_cmd_query_logics(bind);
	facade_bind_cmd_query_blueprints(bind);
}

/* --- Actions --- */

/* Try: live hot-swap only — does not write the registry. */
static void do_try(void) {
	char buf[160];
	if (!g_selected_face[0]) { status("Select a face first"); return; }
	if (!g_selected_app[0]) { status("Select an app first"); return; }
	log_info("visage: do_try app=%s face=%s",
	         g_selected_app, g_selected_face);

	int rc = facade_bind_cmd_switch_face(bind, g_selected_face, g_selected_app);
	if (rc == 0)
		snprintf(buf, sizeof(buf), "try: %s → %s…",
		         g_selected_app, g_selected_face);
	else
		snprintf(buf, sizeof(buf), "try failed: %s",
		         facade_bind_error_string(rc));
	status(buf);
	if (rc == 0)
		log_info("visage: try %s → %s", g_selected_app, g_selected_face);
	else
		log_error("visage: try failed: %s", facade_bind_error_string(rc));
}

/* Commit: persist face for this app in logic_registrations (next launch). */
static void do_commit(void) {
	char buf[192];
	char bp[128];
	char auto_launch = 0;

	if (!g_selected_face[0]) { status("Select a face first"); return; }
	if (!g_selected_app[0]) { status("Select an app first"); return; }

	int li = find_logic(g_selected_app);
	if (li >= 0) {
		snprintf(bp, sizeof(bp), "%s", g_logic_bp[li]);
		/* preserve auto_launch if we re-register — read from store via
		 * last STATE_LOGICS; we didn't keep the flag, default 0 is fine
		 * for face-only updates when bp already known. */
	} else if (find_bp_for_logic(g_selected_app, bp, sizeof(bp)) != 0) {
		snprintf(buf, sizeof(buf), "no blueprint for %s", g_selected_app);
		status(buf);
		log_error("visage: commit: %s", g_selected_app);
		return;
	}

	int rc = facade_bind_cmd_register_logic(bind, g_selected_app, bp,
	                                        g_selected_face, auto_launch);
	if (rc == 0) {
		snprintf(buf, sizeof(buf), "saved: %s → %s",
		         g_selected_app, g_selected_face);
		log_info("visage: registry %s → %s (bp=%s)",
		         g_selected_app, g_selected_face, bp);
	} else {
		snprintf(buf, sizeof(buf), "save failed: %s",
		         facade_bind_error_string(rc));
		log_error("visage: commit failed: %s",
		          facade_bind_error_string(rc));
	}
	status(buf);
	facade_bind_cmd_query_logics(bind);
	update_registry_label();
}

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val, uint16_t val_len, void *ud) {
	(void)b; (void)surface_id; (void)type; (void)ud;
	if (!name) return;
	log_info("visage: signal '%s'", name);

	if (strcmp(name, "app_pick") == 0 && val && type == TAG_STRING) {
		char tmp[64];
		int n = val_len < (int)sizeof(tmp) - 1 ? val_len : (int)sizeof(tmp) - 1;
		memcpy(tmp, val, n);
		tmp[n] = '\0';
		if (pick_from_list(tmp, g_apps, g_app_count,
		                   g_selected_app, sizeof(g_selected_app)) == 0) {
			char buf[128];
			snprintf(buf, sizeof(buf), "app: %s", g_selected_app);
			set_var("app_pick_label", g_selected_app);
			status(buf);
			update_registry_label();
		}
		return;
	}
	if (strcmp(name, "face_pick") == 0 && val && type == TAG_STRING) {
		char tmp[64];
		int n = val_len < (int)sizeof(tmp) - 1 ? val_len : (int)sizeof(tmp) - 1;
		memcpy(tmp, val, n);
		tmp[n] = '\0';
		if (pick_from_list(tmp, g_faces, g_face_count,
		                   g_selected_face, sizeof(g_selected_face)) == 0) {
			char buf[128];
			snprintf(buf, sizeof(buf), "face: %s", g_selected_face);
			set_var("face_pick_label", g_selected_face);
			status(buf);
		}
		return;
	}

	if (strcmp(name, "try_face") == 0) do_try();
	else if (strcmp(name, "commit_face") == 0) do_commit();
	else if (strcmp(name, "refresh") == 0) refresh_all();
	else if (strcmp(name, "exit") == 0) g_remaining = 0;
}

static void on_state(facade_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	switch (cmd) {
	case CMD_STATE_SESSIONS:   handle_state_sessions(payload, len);   break;
	case CMD_STATE_FACES:      handle_state_faces(payload, len);      break;
	case CMD_STATE_LOGICS:     handle_state_logics(payload, len);     break;
	case CMD_STATE_BLUEPRINTS: handle_state_blueprints(payload, len); break;
	default: break;
	}
}

static void on_ack(facade_bind_t *b, int ok, const char *msg, void *ud) {
	(void)b; (void)ud;
	log_info("visage: ACK %s: %s", ok ? "OK" : "FAIL", msg ? msg : "");
	if (!ok && msg && bind && g_surface_id) {
		char buf[160];
		snprintf(buf, sizeof(buf), "ack: %s", msg);
		status(buf);
	}
}

/* STATE_* change-gates options (combo rebuild cost; poll is 2.5s).
 * A reattached face never sees them that way: the list is unchanged and
 * bind's var cache may be empty. Re-push on every surface-ready. */
static void push_options(void) {
	if (g_app_count > 0) {
		char opts[1024];
		join_list(opts, sizeof(opts), g_apps, g_app_count, ",");
		set_var("app_options", opts);
		vd("VISAGE push_app_options (ready) '%s'", opts);
	}
	if (g_face_count > 0) {
		char opts[512];
		join_list(opts, sizeof(opts), g_faces, g_face_count, ",");
		set_var("face_options", opts);
		vd("VISAGE push_face_options (ready) '%s'", opts);
	}
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)b; (void)reason; (void)ud;
	g_surface_id = surface_id;
	log_info("visage: surface %u ready", surface_id);
	vd("VISAGE surface_ready sid=%u reason=%u", surface_id, reason);
	status("Ready");
	push_options();
	refresh_all();
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)reason; (void)text; (void)ud;
	log_info("visage: SURFACE_CLOSED sid=%u remaining=%u",
	         surface_id, remaining);
	if (remaining == 0) g_remaining = 0;
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("visage: disconnected");
	g_remaining = 0;
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri && argv[i][0] != '-')
			uri = argv[i];
	}

	const char *mh = getenv("FACADE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		mh = buf;
	}
	if (!uri) {
		static char buf[512];
		int rc = snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		if (rc < 0 || (size_t)rc >= sizeof(buf)) {
			log_error("FACADE_HOME path too long");
			return 1;
		}
		uri = buf;
	}

	char log_path[256];
	int lrc = snprintf(log_path, sizeof(log_path), "%s/log/visage.log", mh);
	if (lrc < 0 || (size_t)lrc >= sizeof(log_path)) {
		fprintf(stderr, "FACADE_HOME path too long for log\n");
		return 1;
	}
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);
	log_info("visage starting: uri=%s", uri);

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("connect failed: %s", uri);
		return 1;
	}

	facade_bind_on_signal(bind, "app_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "face_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "try_face", on_signal, NULL);
	facade_bind_on_signal(bind, "commit_face", on_signal, NULL);
	facade_bind_on_signal(bind, "refresh", on_signal, NULL);
	facade_bind_on_signal(bind, "exit", on_signal, NULL);
	facade_bind_on_state(bind, on_state, NULL);
	facade_bind_on_ack(bind, on_ack, NULL);
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);
	facade_bind_on_disconnected(bind, on_disconnected, NULL);

	/* Admin: SWITCH_FACE, STATE_*, REGISTER_LOGIC are admin-only. */
	int rc = facade_bind_hello(bind, "visage", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	int brc = snprintf(bp_path, sizeof(bp_path),
	                   "%s/apps/visage/visage.face", mh);
	if (brc < 0 || (size_t)brc >= sizeof(bp_path)) {
		log_error("FACADE_HOME path too long for blueprint");
		facade_bind_disconnect(bind);
		return 1;
	}
	FILE *f = fopen(bp_path, "r");
	if (!f) {
		log_error("blueprint not found: %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *bp = malloc((size_t)len + 1);
	if (!bp) { fclose(f); return 1; }
	size_t n = fread(bp, 1, (size_t)len, f);
	bp[n] = '\0';
	fclose(f);

	rc = facade_bind_register(bind, bp);
	free(bp);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}
	log_info("visage: waiting for tree...");

	int polls = 0;
	while (g_remaining) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", facade_bind_error_string(prc));
			break;
		}
		if (!g_surface_id) {
			g_surface_id = facade_bind_surface_id(bind);
			if (g_surface_id) {
				log_info("visage: surface %u ready", g_surface_id);
				status("Ready");
				refresh_all();
			}
		}
		if (g_surface_id && ++polls >= 25) {
			polls = 0;
			facade_bind_cmd_query_sessions(bind);
			facade_bind_cmd_query_faces(bind);
		}
	}

	facade_bind_disconnect(bind);
	log_info("visage exiting");
	log_close();
	return 0;
}
