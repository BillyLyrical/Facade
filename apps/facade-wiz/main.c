/* main.c */
/* facade-wiz — optional first-boot wizard under squiz (no facaded).
 *
 * Batch truth is tools/setup.sh. This app only:
 *   1) ensures setup has run,
 *   2) collects default face / font_size / style / i18n import,
 *   3) writes config + face seed the same way setup does,
 *   4) exits so the user can enable facaded.
 * Ongoing admin stays in groucho. Do not grow a second setup stack here.
 *

 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/wait.h>

#include <facade/bind.h>
#include <facade/wire.h>
#include <facade/log.h>

static facade_bind_t *bind = NULL;
static volatile int g_running = 1;
static uint16_t g_surface_id = 0;

static char g_status[256] = "Ready.";
static char g_face_list[512] = "";
static char g_style_list[512] = "";
static char g_face_pick[128] = "";
static char g_font_size[32] = "";
static char g_style_pick[256] = "";

/* Same face ids tools/setup.sh seeds from ~/bin. */
static const char *const KNOWN_FACES[] = {
	"veneer", "flintlock", "dandy", "trinket", "pewter", NULL
};

/* Parallel arrays for ComboBox picks (veneer sends index as decimal string). */
#define WIZ_LIST_MAX 32
static char g_faces_found[WIZ_LIST_MAX][64];
static int  g_faces_found_n = 0;
static char g_styles_found[WIZ_LIST_MAX][128];
static int  g_styles_found_n = 0;

static int wiz_pick_face(const char *val, char *out, size_t out_cap) {
	/* g_faces_found rows are 64 wide; adapt via temp when count known */
	if (!val || !*val || g_faces_found_n <= 0) return -1;
	char *end = NULL;
	long idx = strtol(val, &end, 10);
	if (end && *end == '\0' && idx >= 0 && idx < g_faces_found_n) {
		snprintf(out, out_cap, "%s", g_faces_found[idx]);
		return 0;
	}
	for (int i = 0; i < g_faces_found_n; i++) {
		if (strcmp(g_faces_found[i], val) == 0) {
			snprintf(out, out_cap, "%s", g_faces_found[i]);
			return 0;
		}
	}
	return -1;
}

static int wiz_pick_style(const char *val, char *out, size_t out_cap) {
	if (!val || !*val || g_styles_found_n <= 0) return -1;
	char *end = NULL;
	long idx = strtol(val, &end, 10);
	if (end && *end == '\0' && idx >= 0 && idx < g_styles_found_n) {
		snprintf(out, out_cap, "%s", g_styles_found[idx]);
		return 0;
	}
	for (int i = 0; i < g_styles_found_n; i++) {
		if (strcmp(g_styles_found[i], val) == 0) {
			snprintf(out, out_cap, "%s", g_styles_found[i]);
			return 0;
		}
	}
	return -1;
}

static void sighandler(int sig) { (void)sig; g_running = 0; }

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

/* fork+execvp — no shell, no injection surface. */
static int run_exec(char *const argv[], const char *env_key,
                    const char *env_val) {
	pid_t pid = fork();
	if (pid < 0) return -1;
	if (pid == 0) {
		if (env_key && env_val)
			setenv(env_key, env_val, 1);
		execvp(argv[0], argv);
		_exit(127);
	}
	int status;
	if (waitpid(pid, &status, 0) < 0) return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static const char *facade_home(void) {
	static char buf[512];
	const char *mh = getenv("FACADE_HOME");
	if (mh && *mh) return mh;
	const char *h = getenv("HOME");
	snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
	return buf;
}

static void set_status(const char *msg) {
	snprintf(g_status, sizeof(g_status), "%s", msg);
	if (g_surface_id)
		facade_bind_send_var_string_to(bind, g_surface_id, "status", g_status);
	log_info("wiz: %s", msg);
}

static void push_lists(void) {
	if (!g_surface_id) return;
	facade_bind_send_var_string_to(bind, g_surface_id, "face_list", g_face_list);
	facade_bind_send_var_string_to(bind, g_surface_id, "style_list", g_style_list);
	facade_bind_send_var_string_to(bind, g_surface_id, "summary",
		"Apply writes [face] default/font_size and re-seeds faces from ~/bin.");
	facade_bind_send_var_string_to(bind, g_surface_id, "status", g_status);
}

static int find_setup_sh(char *out, size_t out_sz) {
	const char *home = getenv("HOME") ? getenv("HOME") : "";
	char repo[512], home_repo[512];
	const char *cands[3];
	int n = 0;

	if (getenv("REPO") && *getenv("REPO")) {
		snprintf(repo, sizeof(repo), "%s/tools/setup.sh", getenv("REPO"));
		cands[n++] = repo;
	}
	snprintf(home_repo, sizeof(home_repo), "%s/dev/Facade/Facade/tools/setup.sh", home);
	cands[n++] = home_repo;
	cands[n++] = "tools/setup.sh";

	for (int i = 0; i < n; i++) {
		if (access(cands[i], R_OK) == 0) {
			snprintf(out, out_sz, "%s", cands[i]);
			return 0;
		}
	}
	return -1;
}

static int home_looks_set_up(const char *mh) {
	char path[600];
	snprintf(path, sizeof(path), "%s/config", mh);
	if (access(path, R_OK) != 0) return 0;
	snprintf(path, sizeof(path), "%s/db/facade.db", mh);
	return access(path, R_OK) == 0;
}

static int ensure_setup(void) {
	const char *mh = facade_home();
	if (home_looks_set_up(mh)) {
		set_status("Existing $FACADE_HOME detected — setup skipped.");
		return 0;
	}
	char setup[512];
	if (find_setup_sh(setup, sizeof(setup)) != 0) {
		set_status("Home incomplete and tools/setup.sh not found.");
		return -1;
	}
	set_status("Running tools/setup.sh …");
	char *args[] = { setup, NULL };
	int rc = run_exec(args, "FACADE_HOME", mh);
	if (rc != 0) {
		set_status("tools/setup.sh failed — check output.");
		return -1;
	}
	set_status("setup.sh done.");
	return 0;
}

static void scan_faces(void) {
	const char *home = getenv("HOME") ? getenv("HOME") : "";
	g_face_list[0] = '\0';
	g_faces_found_n = 0;
	for (int i = 0; KNOWN_FACES[i]; i++) {
		char path[600];
		snprintf(path, sizeof(path), "%s/bin/%s", home, KNOWN_FACES[i]);
		if (access(path, X_OK) != 0) continue;
		if (g_face_list[0])
			strncat(g_face_list, ",", sizeof(g_face_list) - strlen(g_face_list) - 1);
		strncat(g_face_list, KNOWN_FACES[i],
		        sizeof(g_face_list) - strlen(g_face_list) - 1);
		if (g_faces_found_n < WIZ_LIST_MAX) {
			snprintf(g_faces_found[g_faces_found_n], sizeof(g_faces_found[0]),
			         "%s", KNOWN_FACES[i]);
			g_faces_found_n++;
		}
	}
	if (!g_face_list[0]) {
		snprintf(g_face_list, sizeof(g_face_list), "veneer");
		if (g_faces_found_n < WIZ_LIST_MAX) {
			snprintf(g_faces_found[g_faces_found_n], sizeof(g_faces_found[0]),
			         "veneer");
			g_faces_found_n++;
		}
	}
	if (!g_face_pick[0] && g_faces_found_n > 0)
		snprintf(g_face_pick, sizeof(g_face_pick), "%s", g_faces_found[0]);
}

static void scan_styles(void) {
	const char *mh = facade_home();
	char dir[600];
	/* Face package styles dir — the one styles dir, user-edited in place. */
	snprintf(dir, sizeof(dir), "%s/faces/%s/styles", mh, g_face_pick);
	g_style_list[0] = '\0';
	g_styles_found_n = 0;
	DIR *d = opendir(dir);
	if (!d) return;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		size_t n = strlen(ent->d_name);
		if (n < 4 || ent->d_name[0] == '.') continue;
		if (strcmp(ent->d_name + n - 4, ".kv") != 0 &&
		    strcmp(ent->d_name + n - 4, ".css") != 0)
			continue;
		if (g_style_list[0])
			strncat(g_style_list, ",", sizeof(g_style_list) - strlen(g_style_list) - 1);
		strncat(g_style_list, ent->d_name,
		        sizeof(g_style_list) - strlen(g_style_list) - 1);
		if (g_styles_found_n < WIZ_LIST_MAX) {
			snprintf(g_styles_found[g_styles_found_n], sizeof(g_styles_found[0]),
			         "%s", ent->d_name);
			g_styles_found_n++;
		}
	}
	closedir(d);
}

static int seed_faces_sqlite(void) {
	const char *mh = facade_home();
	char db[600];
	snprintf(db, sizeof(db), "%s/db/facade.db", mh);
	if (access(db, W_OK) != 0) return -1;

	const char *home = getenv("HOME") ? getenv("HOME") : "";
	int seeded = 0;
	for (int i = 0; KNOWN_FACES[i]; i++) {
		char bin[300], sql[1400];
		snprintf(bin, sizeof(bin), "%s/bin/%s", home, KNOWN_FACES[i]);
		if (access(bin, X_OK) != 0) continue;
		snprintf(sql, sizeof(sql),
		         "INSERT OR IGNORE INTO faces (id, path, name, is_default) "
		         "VALUES ('%s', '%s', '%s', 0);",
		         KNOWN_FACES[i], bin, KNOWN_FACES[i]);
		char *args[] = { "sqlite3", db, sql, NULL };
		if (run_exec(args, NULL, NULL) == 0) seeded++;
	}
	return seeded > 0 ? 0 : -1;
}

static int apply_config(void) {
	const char *mh = facade_home();
	char cfg[600];
	snprintf(cfg, sizeof(cfg), "%s/config", mh);
	if (access(cfg, W_OK) != 0) {
		set_status("No config — run tools/setup.sh first.");
		return -1;
	}

	if (g_face_pick[0]) {
		char expr[512];
		snprintf(expr, sizeof(expr), "s|^default =.*|default = %s|", g_face_pick);
		char *args[] = { "sed", "-i", expr, cfg, NULL };
		if (run_exec(args, NULL, NULL) != 0) {
			set_status("Failed to write [face] default.");
			return -1;
		}
	}

	if (g_font_size[0]) {
		int ok = 1;
		for (const char *p = g_font_size; *p; p++) {
			if (*p < '0' || *p > '9') { ok = 0; break; }
		}
		if (ok && atoi(g_font_size) > 0 && atoi(g_font_size) < 400) {
			char expr[512];
			snprintf(expr, sizeof(expr),
			         "s|^font_size =.*|font_size = %s|", g_font_size);
			char *args[] = { "sed", "-i", expr, cfg, NULL };
			if (run_exec(args, NULL, NULL) != 0)
				set_status("default face saved; font_size failed.");
		}
	}
	return 0;
}

static int import_i18n(void) {
	char script[512];
	const char *env = getenv("REPO");
	if (env && *env)
		snprintf(script, sizeof(script), "%s/tools/i18n.sh", env);
	else
		snprintf(script, sizeof(script), "%s/dev/Facade/Facade/tools/i18n.sh",
		         getenv("HOME") ? getenv("HOME") : "");
	if (access(script, X_OK) != 0) {
		set_status("tools/i18n.sh not found — import skipped.");
		return -1;
	}
	set_status("Importing language packs …");
	char *args[] = { script, "import-all", NULL };
	int rc = run_exec(args, NULL, NULL);
	set_status(rc == 0 ? "Language packs imported." : "i18n import failed.");
	return rc == 0 ? 0 : -1;
}

static void apply_style_note(void) {
	/* style_prefs binding is CMD_SET_STYLE under facaded (groucho).
	 * Wizard only verifies the file so the user knows what to pick later. */
	if (!g_style_pick[0] || !g_face_pick[0]) return;
	const char *mh = facade_home();
	char path[768];
	snprintf(path, sizeof(path), "%s/faces/%s/styles/%s", mh, g_face_pick, g_style_pick);
	if (access(path, R_OK) != 0) {
		set_status("Style file missing — left unchanged.");
		return;
	}
	log_info("wiz: style candidate %s (bind via groucho CMD_SET_STYLE)", path);
}

static void capture_str(const char *name, uint8_t type, const void *val,
                        uint16_t val_len, char *dst, size_t dst_sz) {
	if (!name || !val || type != TAG_STRING) return;
	size_t n = val_len < dst_sz - 1 ? val_len : dst_sz - 1;
	memcpy(dst, val, n);
	dst[n] = '\0';
}

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	(void)ud;
	if (!name) return;

	if (strcmp(name, "face_pick") == 0) {
		if (wiz_pick_face((const char *)val, g_face_pick, sizeof(g_face_pick)) != 0)
			capture_str(name, type, val, val_len, g_face_pick, sizeof(g_face_pick));
		scan_styles();	/* skins are per-face (package styles/) */
		push_lists();
		return;
	}
	if (strcmp(name, "font_size") == 0) {
		capture_str(name, type, val, val_len, g_font_size, sizeof(g_font_size));
		return;
	}
	if (strcmp(name, "style_pick") == 0) {
		if (wiz_pick_style((const char *)val, g_style_pick, sizeof(g_style_pick)) != 0)
			capture_str(name, type, val, val_len, g_style_pick, sizeof(g_style_pick));
		return;
	}

	if (strcmp(name, "rescan_faces") == 0) {
		scan_faces();
		seed_faces_sqlite();
		push_lists();
		set_status("Rescanned ~/bin faces (INSERT OR IGNORE).");
	} else if (strcmp(name, "import_i18n") == 0) {
		import_i18n();
	} else if (strcmp(name, "finish") == 0) {
		if (ensure_setup() != 0) return;
		if (apply_config() != 0) return;
		seed_faces_sqlite();
		apply_style_note();
		set_status("Applied. Exit squiz, then: systemctl --user enable --now facaded");
		if (g_surface_id) {
			facade_bind_send_var_string_to(bind, g_surface_id, "status", g_status);
			facade_bind_poll(b, 50);
		}
		g_running = 0;
	} else if (strcmp(name, "quit") == 0) {
		set_status("Quit without apply (home still valid if setup ran).");
		g_running = 0;
	}
	(void)surface_id;
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)reason; (void)ud;
	g_surface_id = surface_id;
	scan_faces();
	scan_styles();
	push_lists();
	set_status("Wizard ready — apply writes config only.");
	(void)b;
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)reason; (void)text; (void)ud;
	log_info("wiz: SURFACE_CLOSED sid=%u remaining=%u",
	         surface_id, remaining);
	if (remaining == 0)
		g_running = 0;
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	const char *bp_path = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--blueprint") == 0 && i + 1 < argc)
			bp_path = argv[++i];
		else if (!uri && argv[i][0] != '-')
			uri = argv[i];
	}

	const char *mh = facade_home();
	log_init(NULL);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	if (!uri)
		uri = getenv("FACADE_BROKER_URI");
	if (!uri) {
		static char buf[512];
		snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		uri = buf;
	}

	log_info("facade-wiz starting: uri=%s home=%s", uri, mh);

	ensure_setup();

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	facade_bind_on_signal(bind, "rescan_faces", on_signal, NULL);
	facade_bind_on_signal(bind, "import_i18n", on_signal, NULL);
	facade_bind_on_signal(bind, "finish", on_signal, NULL);
	facade_bind_on_signal(bind, "quit", on_signal, NULL);
	facade_bind_on_signal(bind, "face_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "font_size", on_signal, NULL);
	facade_bind_on_signal(bind, "style_pick", on_signal, NULL);
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);

	/* is_admin=0: writes are local file/sqlite, not CMD_* against facaded. */
	int rc = facade_bind_hello(bind, "facade-wiz", 0);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char default_bp[600];
	if (!bp_path) {
		snprintf(default_bp, sizeof(default_bp),
		         "%s/apps/facade-wiz/facade-wiz.face", mh);
		bp_path = default_bp;
	}
	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("cannot read blueprint %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}
	rc = facade_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	while (g_running) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) break;
	}

	facade_bind_disconnect(bind);
	log_info("facade-wiz exiting");
	log_close();
	return 0;
}
