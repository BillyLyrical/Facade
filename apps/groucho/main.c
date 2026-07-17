/* main.c */
/* groucho — masque admin app, v0.3 */

#define _DEFAULT_SOURCE
#define MASQUE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>
#include <sys/time.h>

#include "../../masque/src/bind/bind.h"
#include "../../masque/src/com/wire.h"
#include "../../masque/src/log.h"

static masque_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;

/* --- Stored entry values (from onchange signals) --- */
static char g_bp_logic[128] = "";
static char g_bp_name[128] = "";
static char g_bp_path[512] = "";
static char g_bp_selected[256] = "";

static char g_fac_id[128] = "";
static char g_fac_path[512] = "";
static char g_fac_name[128] = "";
static char g_fac_selected[128] = "";

static char g_logic_name[128] = "";
static char g_logic_bp[128] = "";
static char g_logic_fac[128] = "";
static char g_logic_selected[128] = "";

static char g_pref_font[512] = "";
static char g_pref_font_size[32] = "";
static char g_pref_fallback[512] = "";

static char g_i18n_src[256] = "";
static char g_i18n_dst[256] = "";
static char g_i18n_lang[32] = "";
static char g_i18n_app_select[256] = "";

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

static int read_wire_str(const uint8_t *payload, uint16_t len, uint16_t *off,
                         char *out, int out_cap) {
	if (*off + 2 > len) return -1;
	uint16_t slen = (uint16_t)payload[*off] | ((uint16_t)payload[*off+1] << 8);
	*off += 2;
	if (*off + slen > len) return -1;
	int n = slen < (uint16_t)(out_cap - 1) ? slen : out_cap - 1;
	memcpy(out, payload + *off, n);
	out[n] = '\0';
	*off += slen;
	return 0;
}

static struct timeval g_status_time = {0, 0};

static void status(masque_bind_t *b, const char *msg) {
	if (g_surface_id) {
		masque_bind_send_var_string_to(b, g_surface_id, "status", msg);
		gettimeofday(&g_status_time, NULL);
	}
}

static void status_check_expire(masque_bind_t *b) {
	if (g_status_time.tv_sec == 0) return;
	struct timeval now;
	gettimeofday(&now, NULL);
	long elapsed = (now.tv_sec - g_status_time.tv_sec) * 1000
	             + (now.tv_usec - g_status_time.tv_usec) / 1000;
	if (elapsed >= 5000) {
		masque_bind_send_var_string_to(b, g_surface_id, "status", "");
		g_status_time.tv_sec = 0;
	}
}

/* --- STATE handlers --- */

static void handle_state_blueprints(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char logic[128], name[128], path[512];
		if (read_wire_str(payload, len, &off, logic, sizeof(logic)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s/%s,", logic, name);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) masque_bind_send_var_string_to(bind, g_surface_id, "bp_select", options);
}

static void handle_state_facades(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char id[128], path[512], name[128];
		if (read_wire_str(payload, len, &off, id, sizeof(id)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (off + 1 > len) break; off += 1;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", id);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) {
		masque_bind_send_var_string_to(bind, g_surface_id, "fac_select", options);
		masque_bind_send_var_string_to(bind, g_surface_id, "fac_list", options);
	}
}

static void handle_state_logics(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char logic[128], bp[128], fac[128];
		if (read_wire_str(payload, len, &off, logic, sizeof(logic)) < 0) break;
		if (read_wire_str(payload, len, &off, bp, sizeof(bp)) < 0) break;
		if (read_wire_str(payload, len, &off, fac, sizeof(fac)) < 0) break;
		if (off + 1 > len) break; off += 1;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", logic);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) masque_bind_send_var_string_to(bind, g_surface_id, "logic_select", options);
}

static void handle_state_languages(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char lang[128];
		if (read_wire_str(payload, len, &off, lang, sizeof(lang)) < 0) break;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", lang);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) {
		masque_bind_send_var_string_to(bind, g_surface_id, "i18n_lang_select", options);
		masque_bind_send_var_string_to(bind, g_surface_id, "i18n_lang_select2", options);
	}
}

static void handle_state_translations(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[8192]; int pos = 0; uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char src_lang[128], dst_lang[128], src[256], dst[256];
		if (read_wire_str(payload, len, &off, src_lang, sizeof(src_lang)) < 0) break;
		if (read_wire_str(payload, len, &off, dst_lang, sizeof(dst_lang)) < 0) break;
		if (read_wire_str(payload, len, &off, src, sizeof(src)) < 0) break;
		if (read_wire_str(payload, len, &off, dst, sizeof(dst)) < 0) break;
		int w = snprintf(options + pos, sizeof(options) - pos,
		                 "[%s→%s] %s = %s,",
		                 src_lang, dst_lang, src, dst);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) masque_bind_send_var_string_to(bind, g_surface_id, "trans_list", options);
}

static void on_state(masque_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	switch (cmd) {
	case CMD_STATE_BLUEPRINTS:   handle_state_blueprints(payload, len);   break;
	case CMD_STATE_FACADES:      handle_state_facades(payload, len);      break;
	case CMD_STATE_LOGICS:       handle_state_logics(payload, len);       break;
	case CMD_STATE_LANGUAGES:    handle_state_languages(payload, len);    break;
	case CMD_STATE_TRANSLATIONS: handle_state_translations(payload, len); break;
	default: break;
	}
}

static void on_ack(masque_bind_t *b, int ok, const char *msg, void *ud) {
	(void)b; (void)ud;
	log_info("groucho: ACK %s: %s", ok ? "OK" : "FAIL", msg);
}

/* --- Refresh --- */

static void refresh_blueprints(void)   { if (bind) masque_bind_cmd_query_blueprints(bind); }
static void refresh_facades(void)      { if (bind) masque_bind_cmd_query_facades(bind); }
static void refresh_logics(void)       { if (bind) masque_bind_cmd_query_logics(bind); }
static void refresh_languages(void)    { if (bind) masque_bind_cmd_query_languages(bind); }
static void refresh_translations(void) { if (bind) masque_bind_cmd_query_translations(bind); }

static void refresh_all(void) {
	refresh_blueprints();
	refresh_facades();
	refresh_logics();
	refresh_languages();
	refresh_translations();
}

/* --- Signal handler --- */

static void on_signal(masque_bind_t *b, uint16_t surface_id, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
	(void)surface_id; (void)type; (void)ud;

	/* --- Entry onchange: capture values --- */

	#define CAPTURE(n, buf) do { \
		if (strcmp(name, n) == 0 && val && type == TAG_STRING) { \
			int _n = val_len < (int)sizeof(buf) - 1 ? val_len : (int)sizeof(buf) - 1; \
			memcpy(buf, val, _n); buf[_n] = '\0'; return; \
		} \
	} while(0)

	CAPTURE("bp_logic",    g_bp_logic);
	CAPTURE("bp_name",     g_bp_name);
	CAPTURE("bp_path",     g_bp_path);
	CAPTURE("bp_select",   g_bp_selected);
	CAPTURE("fac_id",      g_fac_id);
	CAPTURE("fac_path",    g_fac_path);
	CAPTURE("fac_name",    g_fac_name);
	CAPTURE("fac_select",  g_fac_selected);
	CAPTURE("fac_list",    g_fac_selected);
	CAPTURE("logic_name",  g_logic_name);
	CAPTURE("logic_bp",    g_logic_bp);
	CAPTURE("logic_fac",   g_logic_fac);
	CAPTURE("logic_select", g_logic_selected);
	CAPTURE("pref_font",   g_pref_font);
	CAPTURE("pref_font_size", g_pref_font_size);
	CAPTURE("pref_fallback", g_pref_fallback);
	CAPTURE("i18n_src",    g_i18n_src);
	CAPTURE("i18n_dst",    g_i18n_dst);
	CAPTURE("i18n_lang",   g_i18n_lang);
	CAPTURE("i18n_app_select", g_i18n_app_select);

	#undef CAPTURE

	/* Language ComboBox → fill the Entry + second ComboBox */
	if (strcmp(name, "i18n_lang_select") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_i18n_lang) - 1 ? val_len : (int)sizeof(g_i18n_lang) - 1;
		memcpy(g_i18n_lang, val, n); g_i18n_lang[n] = '\0';
		if (g_surface_id && bind) masque_bind_send_var_string_to(bind, g_surface_id, "i18n_lang", g_i18n_lang);
		return;
	}
	if (strcmp(name, "i18n_lang_select2") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_i18n_lang) - 1 ? val_len : (int)sizeof(g_i18n_lang) - 1;
		memcpy(g_i18n_lang, val, n); g_i18n_lang[n] = '\0';
		if (g_surface_id && bind) masque_bind_send_var_string_to(bind, g_surface_id, "i18n_lang", g_i18n_lang);
		return;
	}

	(void)val_len;

	/* --- Button clicks --- */

	if (strcmp(name, "bp_refresh") == 0) {
		refresh_blueprints();
	} else if (strcmp(name, "bp_add") == 0) {
		if (!*g_bp_logic || !*g_bp_name || !*g_bp_path) {
			status(b, "Fill logic, name, path first");
			return;
		}
		masque_bind_cmd_add_blueprint(bind, g_bp_logic, g_bp_name, g_bp_path);
		status(b, "blueprint added");
		refresh_blueprints();
	} else if (strcmp(name, "bp_remove") == 0) {
		if (!*g_bp_selected) { status(b, "Select blueprint first"); return; }
		char *slash = strchr(g_bp_selected, '/');
		if (slash) { *slash = '\0'; slash++; }
		masque_bind_cmd_remove_blueprint(bind, g_bp_selected, slash ? slash : "");
		status(b, "blueprint removed");
		refresh_blueprints();
	} else if (strcmp(name, "fac_refresh") == 0) {
		refresh_facades();
	} else if (strcmp(name, "fac_scan") == 0) {
		const char *home = getenv("HOME");
		if (!home) { status(b, "HOME not set"); return; }
		char path[1024];
		int found = 0;
		static const char *known[] = {"veneer", "rapture", "waxeye", NULL};
		for (int i = 0; known[i]; i++) {
			snprintf(path, sizeof(path), "%s/bin/%s", home, known[i]);
			if (access(path, X_OK) == 0) {
				masque_bind_cmd_add_facade(bind, known[i], path, known[i]);
				found++;
			}
		}
		char msg[128];
		snprintf(msg, sizeof(msg), "found %d facade%s in ~/bin", found, found != 1 ? "s" : "");
		status(b, msg);
		refresh_facades();
	} else if (strcmp(name, "fac_add") == 0) {
		if (!*g_fac_id || !*g_fac_path) {
			status(b, "Fill id and path first");
			return;
		}
		masque_bind_cmd_add_facade(bind, g_fac_id, g_fac_path, g_fac_name);
		status(b, "facade added");
		refresh_facades();
	} else if (strcmp(name, "fac_remove") == 0) {
		if (!*g_fac_selected) { status(b, "Select facade first"); return; }
		masque_bind_cmd_remove_facade(bind, g_fac_selected);
		status(b, "facade removed");
		refresh_facades();
	} else if (strcmp(name, "fac_default") == 0) {
		if (!*g_fac_selected) { status(b, "Select facade first"); return; }
		masque_bind_cmd_set_default_facade(bind, g_fac_selected);
		status(b, "default facade set");
		refresh_facades();
	} else if (strcmp(name, "fac_switch") == 0) {
		if (!*g_fac_selected) { status(b, "Select facade first"); return; }
		masque_bind_cmd_switch_facade(bind, g_fac_selected);
		status(b, "switching facade...");
	} else if (strcmp(name, "bp_reload") == 0) {
		masque_bind_cmd_reload_blueprint(bind, NULL);
		status(b, "reloading all blueprints...");
	} else if (strcmp(name, "logic_refresh") == 0) {
		refresh_logics();
	} else if (strcmp(name, "logic_register") == 0) {
		if (!*g_logic_name || !*g_logic_bp || !*g_logic_fac) {
			status(b, "Fill logic, blueprint, facade first");
			return;
		}
		masque_bind_cmd_register_logic(bind, g_logic_name, g_logic_bp, g_logic_fac, 0);
		status(b, "logic registered");
		refresh_logics();
	} else if (strcmp(name, "logic_remove") == 0) {
		if (!*g_logic_selected) { status(b, "Select logic first"); return; }
		masque_bind_cmd_remove_logic(bind, g_logic_selected);
		status(b, "logic removed");
		refresh_logics();
	} else if (strcmp(name, "pref_apply") == 0 || strcmp(name, "pref_apply_lang") == 0) {
		if (!*g_fac_selected) { status(b, "Select a facade first"); return; }
		if (*g_i18n_lang)
			masque_bind_cmd_set_pref(bind, g_fac_selected, "language", g_i18n_lang);
		if (*g_pref_fallback)
			masque_bind_cmd_set_pref(bind, g_fac_selected, "fallback", g_pref_fallback);
		status(b, "language prefs applied");
	} else if (strcmp(name, "pref_apply_font") == 0) {
		if (!*g_fac_selected) { status(b, "Select a facade first"); return; }
		if (*g_pref_font)
			masque_bind_cmd_set_pref(bind, g_fac_selected, "font", g_pref_font);
		if (*g_pref_font_size)
			masque_bind_cmd_set_pref(bind, g_fac_selected, "font_size", g_pref_font_size);
		status(b, "font prefs applied");
	} else if (strcmp(name, "launch_fonzie") == 0) {
		const char *home = getenv("HOME");
		char path[512];
		snprintf(path, sizeof(path), "%s/bin/fonzie", home ? home : ".");
		if (fork() == 0) {
			execl(path, path, (char *)NULL);
			_exit(1);
		}
		status(b, "fonzie launched");
	} else if (strcmp(name, "i18n_add") == 0) {
		if (!*g_i18n_src || !*g_i18n_dst || !*g_i18n_lang) {
			status(b, "Fill source, translation, and lang first");
			return;
		}
		masque_bind_cmd_add_translation(bind, "en", g_i18n_lang, g_i18n_src, g_i18n_dst);
		status(b, "translation added");
		refresh_translations();
	} else if (strcmp(name, "trans_refresh") == 0) {
		refresh_translations();
	} else if (strcmp(name, "i18n_reimport") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		masque_bind_cmd_import_i18n(bind, g_i18n_app_select);
		status(b, "reimporting i18n...");
	} else if (strcmp(name, "i18n_clear_cache") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		masque_bind_cmd_clear_cache(bind, g_i18n_app_select);
		status(b, "cache cleared");
	} else if (strcmp(name, "exit") == 0) {
		log_info("groucho: exit signal received");
		g_running = 0;
	}
}

/* --- Misc --- */

static void on_last_surface(masque_bind_t *b, uint16_t surface_id,
                            uint32_t running, void *ud) {
	(void)b; (void)running; (void)ud;
	log_info("groucho: LAST_SURFACE surface=%u running=%u", surface_id, running);
	g_running = 0;
}

static void on_face_crashed(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("groucho: FACE disconnected");
	g_running = 0;
}

static void on_disconnected(masque_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("groucho: disconnected from masqued");
}

/* --- Blueprint path helper --- */

static void bp_path_for_app(char *out, size_t outcap,
                            const char *masque_home, const char *bp_file) {
	/* Dev convenience: check source tree first */
	const char *src_root = getenv("MASQUE_SRC");
	if (src_root && *src_root) {
		char src_path[512];
		snprintf(src_path, sizeof(src_path), "%s/apps/groucho/%s",
		         src_root, bp_file);
		FILE *f = fopen(src_path, "r");
		if (f) { fclose(f); snprintf(out, outcap, "%s", src_path); return; }
	}
	snprintf(out, outcap, "%s/apps/groucho/%s", masque_home, bp_file);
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
	snprintf(log_path, sizeof(log_path), "%s/log/groucho.log", mh2);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("groucho starting: uri=%s", uri);

	bind = masque_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	masque_bind_on_ack(bind, on_ack, NULL);
	masque_bind_on_state(bind, on_state, NULL);

	/* Entry onchange signals */
	masque_bind_on_signal(bind, "bp_logic", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_name", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_path", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_select", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_id", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_path", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_name", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_select", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_list", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_name", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_bp", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_fac", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_select", on_signal, NULL);
	masque_bind_on_signal(bind, "pref_font", on_signal, NULL);
	masque_bind_on_signal(bind, "pref_font_size", on_signal, NULL);
	masque_bind_on_signal(bind, "pref_fallback", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_src", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_dst", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_lang", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_lang_select", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_lang_select2", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_app_select", on_signal, NULL);

	/* Button click signals */
	masque_bind_on_signal(bind, "fac_scan", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_refresh", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_add", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_remove", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_refresh", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_add", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_remove", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_default", on_signal, NULL);
	masque_bind_on_signal(bind, "fac_switch", on_signal, NULL);
	masque_bind_on_signal(bind, "bp_reload", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_refresh", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_register", on_signal, NULL);
	masque_bind_on_signal(bind, "logic_remove", on_signal, NULL);
	masque_bind_on_signal(bind, "pref_apply", on_signal, NULL);
	masque_bind_on_signal(bind, "pref_apply_lang", on_signal, NULL);
	masque_bind_on_signal(bind, "pref_apply_font", on_signal, NULL);
	masque_bind_on_signal(bind, "launch_fonzie", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_add", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_reimport", on_signal, NULL);
	masque_bind_on_signal(bind, "i18n_clear_cache", on_signal, NULL);
	masque_bind_on_signal(bind, "trans_refresh", on_signal, NULL);
	masque_bind_on_signal(bind, "exit", on_signal, NULL);

	masque_bind_on_face_crashed(bind, on_face_crashed, NULL);
	masque_bind_on_last_surface(bind, on_last_surface, NULL);
	masque_bind_on_disconnected(bind, on_disconnected, NULL);

	int rc = masque_bind_hello(bind, "groucho", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	const char *bp_file = "groucho-0.2.7.masque";
	const char *mh = getenv("MASQUE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.masque", h ? h : "/tmp");
		mh = buf;
	}
	bp_path_for_app(bp_path, sizeof(bp_path), mh, bp_file);

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		masque_bind_disconnect(bind);
		return 1;
	}
	log_info("groucho: loaded blueprint (%zu bytes)", strlen(bp_text));

	rc = masque_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", masque_bind_error_string(rc));
		masque_bind_disconnect(bind);
		return 1;
	}

	log_info("groucho: waiting for tree...");

	while (g_running) {
		int prc = masque_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", masque_bind_error_string(prc));
			break;
		}

		if (g_surface_id == 0) {
			g_surface_id = masque_bind_surface_id(bind);
			if (g_surface_id) {
				log_info("groucho: surface %u ready", g_surface_id);
				refresh_all();
			}
		}

		status_check_expire(bind);
	}

	masque_bind_disconnect(bind);
	log_info("groucho exiting");
	log_close();
	return 0;
}
