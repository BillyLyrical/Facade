/* main.c */
/* fonzie — font selection app */

#define MASQUE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>

#include "../../masque/src/bind/bind.h"
#include "../../masque/src/com/wire.h"
#include "../../masque/src/log.h"

static masque_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;

/* Font type names matching the 9 standard types */
static const char *FONT_TYPES[] = {
    "sans", "serif", "mono", "display", "small",
    "cursive", "led", "pixel", "system"
};
#define FONT_TYPE_COUNT 9

/* Current selections (from ComboBox signals) */
static char g_selected_type[32] = "";
static char g_selected_font[256] = "";

/* Font directory management */
static char g_font_dir_add[512] = "";
static char g_font_dir_selected[512] = "";

/* State: comma-separated "type|path|name,..." from DB */
static char g_font_state[8192] = "";

static volatile int g_running = 1;
static void sighandler(int sig) { (void)sig; g_running = 0; }

/* --- Helpers --- */

static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) { fclose(f); return NULL; }
	char *buf = malloc(len + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, len, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static char *xdg_config_home(void) {
	const char *dir = getenv("XDG_CONFIG_HOME");
	if (dir && *dir) return strdup(dir);
	const char *home = getenv("HOME");
	static char buf[512];
	snprintf(buf, sizeof(buf), "%s/.config", home ? home : "/tmp");
	return strdup(buf);
}

static void ensure_dir(const char *path) {
	char cmd[600];
	snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", path);
	system(cmd);
}

static char *get_font_dirs_path(void) {
	char *base = xdg_config_home();
	static char path[600];
	snprintf(path, sizeof(path), "%s/fonzie/font_dirs", base);
	free(base);
	return path;
}

static void load_font_dirs(void) {
	char *path = get_font_dirs_path();
	FILE *f = fopen(path, "r");
	if (!f) return;

	char line[512];
	int pos = 0;
	while (fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r'))
			line[--len] = '\0';
		if (len == 0) continue;
		int w = snprintf(g_font_state + pos, sizeof(g_font_state) - pos, "%s,", line);
		if (w > 0 && pos + w < (int)sizeof(g_font_state)) pos += w;
	}
	fclose(f);

	/* Send dir list to UI */
	if (pos > 0) {
		char opts[4096];
		strncpy(opts, g_font_state, sizeof(opts) - 1);
		opts[sizeof(opts) - 1] = '\0';
		size_t olen = strlen(opts);
		if (olen > 0 && opts[olen-1] == ',') opts[olen-1] = '\0';
		if (g_surface_id && bind)
			masque_bind_send_var_string(bind, "font_dir_list", opts);
	}
}

static void save_font_dir(const char *dir) {
	char *path = get_font_dirs_path();
	ensure_dir(path);
	/* Remove filename to get directory */
	char *slash = strrchr(path, '/');
	if (slash) *slash = '\0';
	ensure_dir(path);
	/* Reconstruct with filename */
	snprintf(path + strlen(path), 600 - strlen(path), "/font_dirs");

	FILE *f = fopen(path, "a");
	if (f) {
		fprintf(f, "%s\n", dir);
		fclose(f);
	}
}

static void remove_font_dir(const char *dir) {
	char *path = get_font_dirs_path();
	char tmp[600];
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *fin = fopen(path, "r");
	FILE *fout = fopen(tmp, "w");
	if (!fin || !fout) { if (fin) fclose(fin); if (fout) fclose(fout); return; }

	char line[512];
	while (fgets(line, sizeof(line), fin)) {
		size_t len = strlen(line);
		while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r'))
			line[--len] = '\0';
		if (len > 0 && strcmp(line, dir) != 0)
			fprintf(fout, "%s\n", line);
	}
	fclose(fin);
	fclose(fout);
	rename(tmp, path);
}

/* --- Signal handler --- */

static void on_signal(masque_bind_t *b, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
	(void)type; (void)ud;

	/* Capture entry values */
	#define CAPTURE(n, buf) do { \
		if (strcmp(name, n) == 0 && val && type == TAG_STRING) { \
			int _n = val_len < (int)sizeof(buf) - 1 ? val_len : (int)sizeof(buf) - 1; \
			memcpy(buf, val, _n); buf[_n] = '\0'; return; \
		} \
	} while(0)

	CAPTURE("font_dir_add", g_font_dir_add);

	#undef CAPTURE

	/* ComboBox selections for font types */
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char vname[64];
		snprintf(vname, sizeof(vname), "font_%s", FONT_TYPES[i]);
		if (strcmp(name, vname) == 0 && val && type == TAG_STRING) {
			strncpy(g_selected_type, FONT_TYPES[i], sizeof(g_selected_type) - 1);
			int n = val_len < (int)sizeof(g_selected_font) - 1 ? val_len : (int)sizeof(g_selected_font) - 1;
			memcpy(g_selected_font, val, n);
			g_selected_font[n] = '\0';

			/* Update preview */
			if (g_surface_id && bind) {
				char prev_name[256];
				snprintf(prev_name, sizeof(prev_name), "%s (%s)", g_selected_font, g_selected_type);
				masque_bind_send_var_string(b, "preview_name", prev_name);
			}
			return;
		}
	}

	/* Font dir ComboBox selection */
	if (strcmp(name, "font_dir_list") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_font_dir_selected) - 1 ? val_len : (int)sizeof(g_font_dir_selected) - 1;
		memcpy(g_font_dir_selected, val, n);
		g_font_dir_selected[n] = '\0';
		return;
	}

	/* Button clicks */
	if (strcmp(name, "font_dir_add") == 0) {
		if (!*g_font_dir_add) {
			if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "Enter a directory path first");
			return;
		}
		save_font_dir(g_font_dir_add);
		if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "directory added — click Rescan");
		g_font_dir_add[0] = '\0';
	} else if (strcmp(name, "font_dir_remove") == 0) {
		if (!*g_font_dir_selected) {
			if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "Select a directory first");
			return;
		}
		remove_font_dir(g_font_dir_selected);
		g_font_dir_selected[0] = '\0';
		if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "directory removed");
	} else if (strcmp(name, "font_rescan") == 0) {
		if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "rescan not yet implemented");
	} else if (strcmp(name, "font_apply") == 0) {
		if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "apply not yet implemented — need font scan");
	} else if (strcmp(name, "font_reset") == 0) {
		if (g_surface_id && bind) masque_bind_send_var_string(b, "status", "reset not yet implemented");
	} else if (strcmp(name, "exit") == 0) {
		g_running = 0;
	}
}

/* --- Lifecycle callbacks --- */

static void on_face_crashed(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("fonzie: FACE disconnected");
	g_running = 0;
}

static void on_disconnected(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("fonzie: disconnected from masqued");
}

/* --- Main --- */

int main(int argc, char **argv) {
	const char *uri = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--masqued-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri)
			uri = argv[i];
	}

	if (!uri) {
		const char *mh = getenv("MASQUE_HOME");
		if (!mh || !*mh) {
			const char *h = getenv("HOME");
			static char mbuf[512];
			snprintf(mbuf, sizeof(mbuf), "%s/.masque", h ? h : "/tmp");
			mh = mbuf;
		}
		static char buf[512];
		snprintf(buf, sizeof(buf), "unix://%s/sock/masqued.sock", mh);
		uri = buf;
	}

	char log_path[256];
	const char *mh2 = getenv("MASQUE_HOME");
	if (!mh2 || !*mh2) {
		const char *h = getenv("HOME");
		static char mbuf[512];
		snprintf(mbuf, sizeof(mbuf), "%s/.masque", h ? h : "/tmp");
		mh2 = mbuf;
	}
	snprintf(log_path, sizeof(log_path), "%s/log/fonzie.log", mh2);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("fonzie starting: uri=%s", uri);

	bind = masque_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	masque_bind_on_face_crashed(bind, on_face_crashed, NULL);
	masque_bind_on_disconnected(bind, on_disconnected, NULL);

	/* Register signal handlers */
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char vname[64];
		snprintf(vname, sizeof(vname), "font_%s", FONT_TYPES[i]);
		masque_bind_on_signal(bind, vname, on_signal, NULL);
	}
	masque_bind_on_signal(bind, "font_dir_list", on_signal, NULL);
	masque_bind_on_signal(bind, "font_dir_add", on_signal, NULL);
	masque_bind_on_signal(bind, "font_dir_remove", on_signal, NULL);
	masque_bind_on_signal(bind, "font_rescan", on_signal, NULL);
	masque_bind_on_signal(bind, "font_apply", on_signal, NULL);
	masque_bind_on_signal(bind, "font_reset", on_signal, NULL);
	masque_bind_on_signal(bind, "exit", on_signal, NULL);

	int rc = masque_bind_hello(bind, "fonzie", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	const char *bp_file = "fonzie.blueprint";
	const char *mh3 = getenv("MASQUE_HOME");
	if (!mh3 || !*mh3) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.masque", h ? h : "/tmp");
		mh3 = buf;
	}
	snprintf(bp_path, sizeof(bp_path), "%s/blueprints/%s", mh3, bp_file);

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		masque_bind_disconnect(bind);
		return 1;
	}
	log_info("fonzie: loaded blueprint (%zu bytes)", strlen(bp_text));

	rc = masque_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	log_info("fonzie: waiting for tree...");

	while (g_running) {
		int prc = masque_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", masque_bind_error_string(prc));
			break;
		}

		if (g_surface_id == 0) {
			g_surface_id = masque_bind_surface_id(bind);
			if (g_surface_id) {
				log_info("fonzie: surface %u ready", g_surface_id);
				load_font_dirs();
			}
		}
	}

	masque_bind_disconnect(bind);
	log_info("fonzie exiting");
	log_close();
	return 0;
}
