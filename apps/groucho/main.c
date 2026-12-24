/* main.c */
/* groucho — facade admin app, v0.3 */

#define _DEFAULT_SOURCE
#define FACADE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>
#include <sys/time.h>

#include <facade/bind.h>
#include <facade/wire.h>
#include <facade/log.h>

static facade_bind_t *bind = NULL;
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
/* Language tab has its own face scope — do not share Faces/App Config pick. */
static char g_pref_fac_selected[128] = "";

static char g_app_lang[128] = "";
static char g_app_fallback[512] = "";
static char g_app_font[512] = "";
static char g_app_font_size[32] = "";
static char g_app_style[512] = "";

static char g_i18n_src[256] = "";
static char g_i18n_dst[256] = "";
static char g_i18n_lang[32] = "";
static char g_i18n_app_select[256] = "";

/* Blueprint scan cache: identity, name, path for i18n key display */
#define BP_MAX 64
static char g_bp_ids[BP_MAX][128];
static char g_bp_names[BP_MAX][128];
static char g_bp_paths[BP_MAX][512];
static char g_bp_opts[BP_MAX][256];
static int  g_bp_count = 0;

/* Parallel arrays for ComboBox options — pick signals carry an index
 * (veneer on_combo_changed sends "0","1",…); resolve against these. */
#define LIST_MAX 64
static char g_fac_ids[LIST_MAX][128];
static int  g_fac_count = 0;
static char g_logic_names[LIST_MAX][128];
static int  g_logic_count = 0;
static char g_langs[LIST_MAX][64];
static int  g_lang_count = 0;
static char g_app_ids[LIST_MAX][128];
static char g_app_opts[LIST_MAX][128];
static int  g_app_count = 0;
static char g_trans_selected[512] = "";

/* Live sessions (STATE_SESSIONS): display + info line */
#define SESS_MAX 64
static char g_sess_opts[SESS_MAX][192];
static int  g_sess_count = 0;
static char g_sess_selected[192] = "";

/* Font Types (STATE_FONTS / CMD_SET_FONT) — global font_types rows */
static const char *FONT_TYPES[] = {
	"sans", "serif", "mono", "display", "small",
	"cursive", "led", "pixel", "system", NULL
};
#define FONT_TYPE_COUNT 9
static char g_font_type_ids[FONT_TYPE_COUNT][32];
static char g_font_paths[FONT_TYPE_COUNT][512];
static char g_font_names[FONT_TYPE_COUNT][256];
static char g_font_type_selected[32] = "";
static char g_font_path[512] = "";

/* Network policy (STATE_NETWORK / CMD_SET_NETWORK).
 * *_eff is the last effective view from facaded; Apply sends only keys
 * whose Entry buffer differs (so Reload/STATE does not dirty the form). */
static char g_net_listen[256] = "";
static char g_net_peers[512] = "";
static char g_net_share[256] = "";
static char g_net_listen_eff[256] = "";
static char g_net_peers_eff[512] = "";
static char g_net_share_eff[256] = "";
static char g_net_psk[8] = "unset";

static volatile int g_remaining = 1;
static void sighandler(int sig) { (void)sig; g_remaining = 0; }

/* ComboBox onchange: veneer sends "0","1",…; accept bare key too.
 * stride = row width of items (may exceed 128 for longer option text). */
static int pick_from_list(const char *val, const char *items, int count,
                          size_t stride, char *out, size_t out_cap) {
	if (!val || !*val || count <= 0 || stride == 0) return -1;
	char *end = NULL;
	long idx = strtol(val, &end, 10);
	if (end && *end == '\0' && idx >= 0 && idx < count) {
		snprintf(out, out_cap, "%s", items + idx * stride);
		return 0;
	}
	for (int i = 0; i < count; i++) {
		if (strcmp(items + i * stride, val) == 0) {
			snprintf(out, out_cap, "%s", items + i * stride);
			return 0;
		}
	}
	return -1;
}

static int pick_lang(const char *val, char *out, size_t out_cap) {
	if (!val || !*val || g_lang_count <= 0) return -1;
	char *end = NULL;
	long idx = strtol(val, &end, 10);
	if (end && *end == '\0' && idx >= 0 && idx < g_lang_count) {
		snprintf(out, out_cap, "%s", g_langs[idx]);
		return 0;
	}
	for (int i = 0; i < g_lang_count; i++) {
		if (strcmp(g_langs[i], val) == 0) {
			snprintf(out, out_cap, "%s", g_langs[i]);
			return 0;
		}
	}
	return -1;
}

/* bp_select options are "identity/name" — resolve index into that form. */
static int pick_bp_opt(const char *val, char *out, size_t out_cap) {
	if (!val || !*val || g_bp_count <= 0) return -1;
	char *end = NULL;
	long idx = strtol(val, &end, 10);
	if (end && *end == '\0' && idx >= 0 && idx < g_bp_count) {
		snprintf(out, out_cap, "%s/%s", g_bp_ids[idx], g_bp_names[idx]);
		return 0;
	}
	for (int i = 0; i < g_bp_count; i++) {
		char opt[256];
		snprintf(opt, sizeof(opt), "%s/%s", g_bp_ids[i], g_bp_names[i]);
		if (strcmp(opt, val) == 0) {
			snprintf(out, out_cap, "%s", opt);
			return 0;
		}
	}
	return -1;
}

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

static void status(facade_bind_t *b, const char *msg) {
	if (g_surface_id) {
		facade_bind_send_var_string_to(b, g_surface_id, "status", msg);
		gettimeofday(&g_status_time, NULL);
	}
}

static void status_check_expire(facade_bind_t *b) {
	if (g_status_time.tv_sec == 0) return;
	struct timeval now;
	gettimeofday(&now, NULL);
	long elapsed = (now.tv_sec - g_status_time.tv_sec) * 1000
	             + (now.tv_usec - g_status_time.tv_usec) / 1000;
	if (elapsed >= 5000) {
		facade_bind_send_var_string_to(b, g_surface_id, "status", "");
		g_status_time.tv_sec = 0;
	}
}

/* --- STATE handlers --- */

static void handle_state_blueprints(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0;
	char ids[4096]; int ipos = 0;
	uint16_t off = 2;
	g_bp_count = 0;
	g_app_count = 0;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char identity[128], name[128], path[512];
		if (read_wire_str(payload, len, &off, identity, sizeof(identity)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s/%s,", identity, name);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
		/* Cache path for blueprint i18n scan + pick resolve */
		if (g_bp_count < BP_MAX) {
			snprintf(g_bp_ids[g_bp_count], sizeof(g_bp_ids[0]), "%s", identity);
			snprintf(g_bp_names[g_bp_count], sizeof(g_bp_names[0]), "%s", name);
			snprintf(g_bp_paths[g_bp_count], sizeof(g_bp_paths[0]), "%s", path);
			snprintf(g_bp_opts[g_bp_count], sizeof(g_bp_opts[0]), "%s/%s", identity, name);
			g_bp_count++;
		}
		/* Unique identities for i18n_app_select (options + parallel array) */
		int seen = 0;
		for (int j = 0; j < g_app_count; j++)
			if (strcmp(g_app_ids[j], identity) == 0) { seen = 1; break; }
		if (identity[0] && !seen && g_app_count < LIST_MAX) {
			snprintf(g_app_ids[g_app_count], sizeof(g_app_ids[0]), "%s", identity);
			snprintf(g_app_opts[g_app_count], sizeof(g_app_opts[0]), "%s", identity);
			g_app_count++;
			w = snprintf(ids + ipos, sizeof(ids) - ipos, "%s,", identity);
			if (w > 0 && ipos + w < (int)sizeof(ids)) ipos += w;
		}
	}
	if (pos > 0) options[--pos] = '\0';
	if (ipos > 0) ids[--ipos] = '\0';
	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "bp_select", options);
		facade_bind_send_var_string_to(bind, g_surface_id, "i18n_app_select", ids);
	}
}

static void handle_state_faces(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	g_fac_count = 0;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char id[128], path[512], name[128];
		if (read_wire_str(payload, len, &off, id, sizeof(id)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (off + 1 > len) break;
		off += 1;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", id);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
		if (g_fac_count < LIST_MAX) {
			snprintf(g_fac_ids[g_fac_count], sizeof(g_fac_ids[0]), "%s", id);
			g_fac_count++;
		}
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "fac_list", options);
		facade_bind_send_var_string_to(bind, g_surface_id, "pref_fac_list", options);
	}
}

/* STATE_SESSIONS: u32 id, str name, str identity, u8 admin, u8 active */
static void handle_state_sessions(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	g_sess_count = 0;
	for (uint16_t i = 0; i < count && off < len; i++) {
		if (off + 4 > len) break;
		uint32_t id = (uint32_t)payload[off]
		            | ((uint32_t)payload[off+1] << 8)
		            | ((uint32_t)payload[off+2] << 16)
		            | ((uint32_t)payload[off+3] << 24);
		off += 4;
		char name[64], identity[64];
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		if (read_wire_str(payload, len, &off, identity, sizeof(identity)) < 0) break;
		if (off + 2 > len) break;
		int is_admin = payload[off];
		int active = payload[off + 1];
		off += 2;
		if (!name[0]) continue;
		/* Option text carries identity for the info line; pick resolves full string. */
		char opt[192];
		if (identity[0])
			snprintf(opt, sizeof(opt), "%s (%s)", name, identity);
		else
			snprintf(opt, sizeof(opt), "%s", name);
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", opt);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
		if (g_sess_count < SESS_MAX) {
			snprintf(g_sess_opts[g_sess_count], sizeof(g_sess_opts[0]), "%s", opt);
			g_sess_count++;
		}
		(void)id; (void)is_admin; (void)active;
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "sess_select", options);
}

/* STATE_FONTS: str type, str font_path, str font_name */
static void handle_state_fonts(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	char summary[2048];
	int spos = 0;
	summary[0] = '\0';
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		snprintf(g_font_type_ids[i], sizeof(g_font_type_ids[i]), "%s", FONT_TYPES[i]);
		g_font_paths[i][0] = '\0';
		g_font_names[i][0] = '\0';
	}
	for (uint16_t i = 0; i < count && off < len; i++) {
		char type[64], path[512], name[256];
		if (read_wire_str(payload, len, &off, type, sizeof(type)) < 0) break;
		if (read_wire_str(payload, len, &off, path, sizeof(path)) < 0) break;
		if (read_wire_str(payload, len, &off, name, sizeof(name)) < 0) break;
		for (int t = 0; t < FONT_TYPE_COUNT; t++) {
			if (strcmp(FONT_TYPES[t], type) != 0) continue;
			snprintf(g_font_paths[t], sizeof(g_font_paths[t]), "%s", path);
			snprintf(g_font_names[t], sizeof(g_font_names[t]), "%s", name);
			break;
		}
	}
	/* Summary lines: type = name (path) */
	for (int t = 0; t < FONT_TYPE_COUNT; t++) {
		const char *label = g_font_names[t][0] ? g_font_names[t]
		                  : (g_font_paths[t][0] ? g_font_paths[t] : "(unset)");
		int w = snprintf(summary + spos, sizeof(summary) - spos,
		                 "%s%s = %s", spos > 0 ? "  ·  " : "",
		                 FONT_TYPES[t], label);
		if (w > 0 && spos + w < (int)sizeof(summary)) spos += w;
	}
	/* Type combo options (parallel to FONT_TYPES order) */
	char opts[256];
	int opos = 0;
	opts[0] = '\0';
	for (int t = 0; t < FONT_TYPE_COUNT; t++) {
		int w = snprintf(opts + opos, sizeof(opts) - opos, "%s%s",
		                 t > 0 ? "," : "", FONT_TYPES[t]);
		if (w > 0 && opos + w < (int)sizeof(opts)) opos += w;
	}
	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "font_summary", summary);
		facade_bind_send_var_string_to(bind, g_surface_id, "font_type_select", opts);
	}
	/* Keep editor in sync with current selection */
	if (g_font_type_selected[0]) {
		for (int t = 0; t < FONT_TYPE_COUNT; t++) {
			if (strcmp(FONT_TYPES[t], g_font_type_selected) != 0) continue;
			facade_bind_send_var_string_to(bind, g_surface_id, "font_path", g_font_paths[t]);
			char cur[640];
			snprintf(cur, sizeof(cur), "%s → %s",
			         FONT_TYPES[t],
			         g_font_names[t][0] ? g_font_names[t] :
			         (g_font_paths[t][0] ? g_font_paths[t] : "(unset)"));
			facade_bind_send_var_string_to(bind, g_surface_id, "font_current", cur);
			break;
		}
	}
}

/* STATE_NETWORK: [count][{key}{value}{hot:u8}{source:u8}]… */
static void handle_state_network(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	char status[768];
	int spos = 0;
	status[0] = '\0';

	for (uint16_t i = 0; i < count && off < len; i++) {
		char key[64], val[512];
		if (read_wire_str(payload, len, &off, key, sizeof(key)) < 0) break;
		if (read_wire_str(payload, len, &off, val, sizeof(val)) < 0) break;
		if (off + 2 > len) break;
		uint8_t hot = payload[off];
		uint8_t source = payload[off + 1];
		off += 2;

		const char *src = source == 1 ? "db" : source == 2 ? "file" : "unset";

		if (strcmp(key, "net.share") == 0) {
			snprintf(g_net_share, sizeof(g_net_share), "%s", val);
			snprintf(g_net_share_eff, sizeof(g_net_share_eff), "%s", val);
		} else if (strcmp(key, "net.peers") == 0) {
			snprintf(g_net_peers, sizeof(g_net_peers), "%s", val);
			snprintf(g_net_peers_eff, sizeof(g_net_peers_eff), "%s", val);
		} else if (strcmp(key, "net.quic_listen") == 0) {
			snprintf(g_net_listen, sizeof(g_net_listen), "%s", val);
			snprintf(g_net_listen_eff, sizeof(g_net_listen_eff), "%s", val);
		} else if (strcmp(key, "net.psk_set") == 0) {
			snprintf(g_net_psk, sizeof(g_net_psk), "%s",
			         (val[0] == '1') ? "set" : "unset");
			continue;
		} else {
			continue;
		}

		int w = snprintf(status + spos, sizeof(status) - spos,
		                 "%s%s=%s (%s, %s)", spos > 0 ? "  ·  " : "",
		                 key + 4, val[0] ? val : "(empty)", src,
		                 hot ? "hot" : "restart");
		if (w > 0 && spos + w < (int)sizeof(status)) spos += w;
	}

	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "net_listen", g_net_listen);
		facade_bind_send_var_string_to(bind, g_surface_id, "net_peers", g_net_peers);
		facade_bind_send_var_string_to(bind, g_surface_id, "net_share", g_net_share);
		facade_bind_send_var_string_to(bind, g_surface_id, "net_psk", g_net_psk);
		facade_bind_send_var_string_to(bind, g_surface_id, "net_status", status);
	}
	log_info("groucho: STATE_NETWORK %s", status);
}

static void handle_state_logics(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	g_logic_count = 0;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char logic[128], bp[128], fac[128];
		if (read_wire_str(payload, len, &off, logic, sizeof(logic)) < 0) break;
		if (read_wire_str(payload, len, &off, bp, sizeof(bp)) < 0) break;
		if (read_wire_str(payload, len, &off, fac, sizeof(fac)) < 0) break;
		if (off + 1 > len) break;
		off += 1;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", logic);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
		if (g_logic_count < LIST_MAX) {
			snprintf(g_logic_names[g_logic_count], sizeof(g_logic_names[0]), "%s", logic);
			g_logic_count++;
		}
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) facade_bind_send_var_string_to(bind, g_surface_id, "logic_select", options);
}

static void handle_state_languages(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	char options[4096]; int pos = 0; uint16_t off = 2;
	g_lang_count = 0;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char lang[128];
		if (read_wire_str(payload, len, &off, lang, sizeof(lang)) < 0) break;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", lang);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
		if (g_lang_count < LIST_MAX) {
			snprintf(g_langs[g_lang_count], sizeof(g_langs[0]), "%s", lang);
			g_lang_count++;
		}
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "i18n_lang_select", options);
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
	if (g_surface_id && bind) facade_bind_send_var_string_to(bind, g_surface_id, "trans_list", options);
}

static void handle_state_prefs(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char key[128], val[512];
		if (read_wire_str(payload, len, &off, key, sizeof(key)) < 0) break;
		if (read_wire_str(payload, len, &off, val, sizeof(val)) < 0) break;
		if (strcmp(key, "language") == 0)
			snprintf(g_app_lang, sizeof(g_app_lang), "%s", val);
		else if (strcmp(key, "fallback") == 0)
			snprintf(g_app_fallback, sizeof(g_app_fallback), "%s", val);
		else if (strcmp(key, "font") == 0)
			snprintf(g_app_font, sizeof(g_app_font), "%s", val);
		else if (strcmp(key, "font_size") == 0)
			snprintf(g_app_font_size, sizeof(g_app_font_size), "%s", val);
	}
	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "app_lang", g_app_lang);
		facade_bind_send_var_string_to(bind, g_surface_id, "app_fallback", g_app_fallback);
		facade_bind_send_var_string_to(bind, g_surface_id, "app_font", g_app_font);
		facade_bind_send_var_string_to(bind, g_surface_id, "app_font_size", g_app_font_size);
	}
}

static void update_i18n_sources(void) {
	if (!g_surface_id || !bind) return;
	const char *home = getenv("HOME");
	char buf[1024];
	if (*g_i18n_app_select)
		snprintf(buf, sizeof(buf),
		         "%s/.facade/i18n/{lang}.i18n  ·  %s/.facade/apps/%s/i18n/{lang}.i18n  ·  %s/.facade/my_very_own.i18n",
		         home ? home : "~", home ? home : "~",
		         g_i18n_app_select, home ? home : "~");
	else
		snprintf(buf, sizeof(buf), "Select an app to see source paths");
	facade_bind_send_var_string_to(bind, g_surface_id, "i18n_sources", buf);
}

static void scan_bp_i18n_keys(const char *path) {
	if (!g_surface_id || !bind) return;
	char *text = read_file(path);
	if (!text) {
		facade_bind_send_var_string_to(bind, g_surface_id, "bp_i18n_keys", "(unreadable blueprint)");
		return;
	}
	char keys[2048];
	int pos = 0;
	int nkeys = 0;
	keys[0] = '\0';
	for (const char *p = text; *p; p++) {
		if (*p != '@') continue;
		/* Skip @@ escapes and @UPPERCASE vars — collect lowercase @key */
		if (p[1] == '@') { p++; continue; }
		const char *q = p + 1;
		if (*q < 'a' || *q > 'z') continue;
		while ((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')
			q++;
		int klen = (int)(q - (p + 1));
		if (klen <= 0) continue;
		char key[128];
		int cl = klen < (int)sizeof(key) - 1 ? klen : (int)sizeof(key) - 1;
		memcpy(key, p + 1, cl);
		key[cl] = '\0';
		/* Dedup on token boundary so @stop does not match @stop_x */
		char probe[140];
		snprintf(probe, sizeof(probe), "@%s", key);
		int found = 0;
		for (const char *s = keys; (s = strstr(s, probe)); s += strlen(probe)) {
			char before = (s == keys) ? ' ' : s[-1];
			char after = s[strlen(probe)];
			if ((s == keys || before == ' ') &&
			    (after == '\0' || after == ' ')) {
				found = 1;
				break;
			}
		}
		if (found) { p = q - 1; continue; }
		int w = snprintf(keys + pos, sizeof(keys) - pos, "%s@%s",
		                 pos > 0 ? " " : "", key);
		if (w > 0 && pos + w < (int)sizeof(keys)) { pos += w; nkeys++; }
		p = q - 1;
	}
	free(text);
	if (nkeys == 0)
		facade_bind_send_var_string_to(bind, g_surface_id, "bp_i18n_keys", "(no @keys)");
	else {
		char msg[2200];
		snprintf(msg, sizeof(msg), "%d key%s: %s", nkeys, nkeys != 1 ? "s" : "", keys);
		facade_bind_send_var_string_to(bind, g_surface_id, "bp_i18n_keys", msg);
	}
}

static void on_state(facade_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	switch (cmd) {
	case CMD_STATE_BLUEPRINTS:   handle_state_blueprints(payload, len);   break;
	case CMD_STATE_FACES:      handle_state_faces(payload, len);      break;
	case CMD_STATE_LOGICS:       handle_state_logics(payload, len);       break;
	case CMD_STATE_PREFS:        handle_state_prefs(payload, len);        break;
	case CMD_STATE_LANGUAGES:    handle_state_languages(payload, len);    break;
	case CMD_STATE_TRANSLATIONS: handle_state_translations(payload, len); break;
	case CMD_STATE_SESSIONS:     handle_state_sessions(payload, len);     break;
	case CMD_STATE_FONTS:        handle_state_fonts(payload, len);        break;
	case CMD_STATE_NETWORK:      handle_state_network(payload, len);      break;
	default: break;
	}
}

static void on_ack(facade_bind_t *b, int ok, const char *msg, void *ud) {
	(void)b; (void)ud;
	log_info("groucho: ACK %s: %s", ok ? "OK" : "FAIL", msg);
}

/* --- Refresh --- */

static void refresh_blueprints(void)   { if (bind) facade_bind_cmd_query_blueprints(bind); }
static void refresh_faces(void)      { if (bind) facade_bind_cmd_query_faces(bind); }
static void refresh_logics(void)       { if (bind) facade_bind_cmd_query_logics(bind); }
static void refresh_languages(void)    { if (bind) facade_bind_cmd_query_languages(bind); }
static void refresh_translations(void) { if (bind) facade_bind_cmd_query_translations(bind); }
static void refresh_sessions(void)     { if (bind) facade_bind_cmd_query_sessions(bind); }
static void refresh_fonts(void)        { if (bind) facade_bind_cmd_query_fonts(bind); }
static void refresh_network(void)      { if (bind) facade_bind_cmd_query_network(bind); }

static void refresh_all(void) {
	refresh_blueprints();
	refresh_faces();
	refresh_logics();
	refresh_languages();
	refresh_translations();
	refresh_sessions();
	refresh_fonts();
	refresh_network();
	update_i18n_sources();
}

/* Cached entries — STATE_* rebuilds lists; these are local and must
 * be re-published on every seat (fresh face has no history). */
static void push_settings(void) {
	if (!g_surface_id || !bind) return;
	facade_bind_send_var_string_to(bind, g_surface_id, "app_lang", g_app_lang);
	facade_bind_send_var_string_to(bind, g_surface_id, "app_fallback", g_app_fallback);
	facade_bind_send_var_string_to(bind, g_surface_id, "app_font", g_app_font);
	facade_bind_send_var_string_to(bind, g_surface_id, "app_font_size", g_app_font_size);
	facade_bind_send_var_string_to(bind, g_surface_id, "i18n_lang", g_i18n_lang);
	facade_bind_send_var_string_to(bind, g_surface_id, "pref_fallback", g_pref_fallback);
	facade_bind_send_var_string_to(bind, g_surface_id, "pref_font", g_pref_font);
	facade_bind_send_var_string_to(bind, g_surface_id, "pref_font_size", g_pref_font_size);
	facade_bind_send_var_string_to(bind, g_surface_id, "i18n_app_select", g_i18n_app_select);
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)b; (void)reason; (void)ud;
	g_surface_id = surface_id;
	log_info("groucho: surface %u ready", surface_id);
	push_settings();
	refresh_all();
}

/* --- Signal handler --- */

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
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

	/* App identity selected → refresh i18n sources label */
	if (strcmp(name, "app_pick") == 0 && val && type == TAG_STRING) {
		if (pick_from_list((const char *)val, (const char *)g_app_ids, g_app_count,
		                   sizeof(g_app_ids[0]), g_i18n_app_select,
		                   sizeof(g_i18n_app_select)) != 0) {
			/* bare identity fallback */
			int n = val_len < (int)sizeof(g_i18n_app_select) - 1 ? val_len : (int)sizeof(g_i18n_app_select) - 1;
			memcpy(g_i18n_app_select, val, n); g_i18n_app_select[n] = '\0';
		}
		update_i18n_sources();
		return;
	}

	/* Blueprint selected → scan @keys for the i18n section */
	if (strcmp(name, "bp_pick") == 0 && val && type == TAG_STRING) {
		if (pick_bp_opt((const char *)val, g_bp_selected, sizeof(g_bp_selected)) != 0) {
			int n = val_len < (int)sizeof(g_bp_selected) - 1 ? val_len : (int)sizeof(g_bp_selected) - 1;
			memcpy(g_bp_selected, val, n); g_bp_selected[n] = '\0';
		}
		char *slash = strchr(g_bp_selected, '/');
		if (slash) {
			*slash = '\0';
			for (int i = 0; i < g_bp_count; i++) {
				if (strcmp(g_bp_ids[i], g_bp_selected) == 0 &&
				    strcmp(g_bp_names[i], slash + 1) == 0) {
					scan_bp_i18n_keys(g_bp_paths[i]);
					break;
				}
			}
			*slash = '/';
		}
		return;
	}

	if (strcmp(name, "fac_pick") == 0 && val && type == TAG_STRING) {
		if (pick_from_list((const char *)val, (const char *)g_fac_ids, g_fac_count,
		                   sizeof(g_fac_ids[0]), g_fac_selected,
		                   sizeof(g_fac_selected)) != 0) {
			int n = val_len < (int)sizeof(g_fac_selected) - 1 ? val_len : (int)sizeof(g_fac_selected) - 1;
			memcpy(g_fac_selected, val, n); g_fac_selected[n] = '\0';
		}
		return;
	}

	/* Language tab face scope — independent of Faces/App Config selection. */
	if (strcmp(name, "pref_fac_pick") == 0 && val && type == TAG_STRING) {
		if (pick_from_list((const char *)val, (const char *)g_fac_ids, g_fac_count,
		                   sizeof(g_fac_ids[0]), g_pref_fac_selected,
		                   sizeof(g_pref_fac_selected)) != 0) {
			int n = val_len < (int)sizeof(g_pref_fac_selected) - 1 ? val_len : (int)sizeof(g_pref_fac_selected) - 1;
			memcpy(g_pref_fac_selected, val, n); g_pref_fac_selected[n] = '\0';
		}
		return;
	}

	if (strcmp(name, "sess_pick") == 0 && val && type == TAG_STRING) {
		if (pick_from_list((const char *)val, (const char *)g_sess_opts, g_sess_count,
		                   sizeof(g_sess_opts[0]), g_sess_selected,
		                   sizeof(g_sess_selected)) != 0) {
			int n = val_len < (int)sizeof(g_sess_selected) - 1 ? val_len : (int)sizeof(g_sess_selected) - 1;
			memcpy(g_sess_selected, val, n); g_sess_selected[n] = '\0';
		}
		if (g_surface_id && bind)
			facade_bind_send_var_string_to(bind, g_surface_id, "sess_info", g_sess_selected);
		return;
	}

	if (strcmp(name, "font_type_pick") == 0 && val && type == TAG_STRING) {
		if (pick_from_list((const char *)val, (const char *)g_font_type_ids,
		                   FONT_TYPE_COUNT, sizeof(g_font_type_ids[0]),
		                   g_font_type_selected, sizeof(g_font_type_selected)) != 0) {
			int n = val_len < (int)sizeof(g_font_type_selected) - 1 ? val_len : (int)sizeof(g_font_type_selected) - 1;
			memcpy(g_font_type_selected, val, n); g_font_type_selected[n] = '\0';
		}
		for (int t = 0; t < FONT_TYPE_COUNT; t++) {
			if (strcmp(FONT_TYPES[t], g_font_type_selected) != 0) continue;
			snprintf(g_font_path, sizeof(g_font_path), "%s", g_font_paths[t]);
			if (g_surface_id && bind) {
				facade_bind_send_var_string_to(bind, g_surface_id, "font_path", g_font_path);
				char cur[640];
				snprintf(cur, sizeof(cur), "%s → %s", FONT_TYPES[t],
				         g_font_names[t][0] ? g_font_names[t] :
				         (g_font_paths[t][0] ? g_font_paths[t] : "(unset)"));
				facade_bind_send_var_string_to(bind, g_surface_id, "font_current", cur);
			}
			break;
		}
		return;
	}

	if (strcmp(name, "logic_pick") == 0 && val && type == TAG_STRING) {
		if (pick_from_list((const char *)val, (const char *)g_logic_names, g_logic_count,
		                   sizeof(g_logic_names[0]), g_logic_selected,
		                   sizeof(g_logic_selected)) != 0) {
			int n = val_len < (int)sizeof(g_logic_selected) - 1 ? val_len : (int)sizeof(g_logic_selected) - 1;
			memcpy(g_logic_selected, val, n); g_logic_selected[n] = '\0';
		}
		return;
	}

	if (strcmp(name, "lang_pick") == 0 && val && type == TAG_STRING) {
		if (pick_lang((const char *)val, g_i18n_lang, sizeof(g_i18n_lang)) != 0) {
			int n = val_len < (int)sizeof(g_i18n_lang) - 1 ? val_len : (int)sizeof(g_i18n_lang) - 1;
			memcpy(g_i18n_lang, val, n); g_i18n_lang[n] = '\0';
		}
		if (g_surface_id && bind)
			facade_bind_send_var_string_to(bind, g_surface_id, "i18n_lang", g_i18n_lang);
		return;
	}

	if (strcmp(name, "trans_pick") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_trans_selected) - 1 ? val_len : (int)sizeof(g_trans_selected) - 1;
		memcpy(g_trans_selected, val, n); g_trans_selected[n] = '\0';
		return;
	}

	/* Legacy option-var names still capture if a face pushes selection
	 * under the options bind (older blueprints). Prefer *_pick above. */

	CAPTURE("bp_logic",    g_bp_logic);
	CAPTURE("bp_name",     g_bp_name);
	CAPTURE("bp_path",     g_bp_path);
	CAPTURE("fac_id",      g_fac_id);
	CAPTURE("fac_path",    g_fac_path);
	CAPTURE("fac_name",    g_fac_name);
	CAPTURE("logic_name",  g_logic_name);
	CAPTURE("logic_bp",    g_logic_bp);
	CAPTURE("logic_fac",   g_logic_fac);
	CAPTURE("pref_font",   g_pref_font);
	CAPTURE("pref_font_size", g_pref_font_size);
	CAPTURE("pref_fallback", g_pref_fallback);
	CAPTURE("app_lang",    g_app_lang);
	CAPTURE("app_fallback", g_app_fallback);
	CAPTURE("app_font",    g_app_font);
	CAPTURE("app_font_size", g_app_font_size);
	CAPTURE("app_style",   g_app_style);
	CAPTURE("font_path",   g_font_path);
	CAPTURE("net_listen",  g_net_listen);
	CAPTURE("net_peers",   g_net_peers);
	CAPTURE("net_share",   g_net_share);
	CAPTURE("i18n_src",    g_i18n_src);
	CAPTURE("i18n_dst",    g_i18n_dst);
	CAPTURE("i18n_lang",   g_i18n_lang);

	#undef CAPTURE

	(void)val_len;

	/* --- Button clicks --- */

	if (strcmp(name, "bp_refresh") == 0) {
		refresh_blueprints();
	} else if (strcmp(name, "bp_add") == 0) {
		if (!*g_bp_logic || !*g_bp_name || !*g_bp_path) {
			status(b, "Fill logic, name, path first");
			return;
		}
		facade_bind_cmd_add_blueprint(bind, g_bp_logic, g_bp_name, g_bp_path);
		status(b, "blueprint added");
		refresh_blueprints();
	} else if (strcmp(name, "bp_remove") == 0) {
		if (!*g_bp_selected) { status(b, "Select blueprint first"); return; }
		char *slash = strchr(g_bp_selected, '/');
		if (slash) { *slash = '\0'; slash++; }
		facade_bind_cmd_remove_blueprint(bind, g_bp_selected, slash ? slash : "");
		status(b, "blueprint removed");
		refresh_blueprints();
	} else if (strcmp(name, "fac_refresh") == 0) {
		refresh_faces();
	} else if (strcmp(name, "fac_scan") == 0) {
		const char *home = getenv("HOME");
		if (!home) { status(b, "HOME not set"); return; }
		char path[1024];
		int found = 0;
		static const char *known[] = {
			"veneer", "flintlock", "dandy", "trinket", "pewter", NULL
		};
		for (int i = 0; known[i]; i++) {
			snprintf(path, sizeof(path), "%s/bin/%s", home, known[i]);
			if (access(path, X_OK) == 0) {
				facade_bind_cmd_add_face(bind, known[i], path, known[i]);
				found++;
			}
		}
		char msg[128];
		snprintf(msg, sizeof(msg), "found %d face%s in ~/bin", found, found != 1 ? "s" : "");
		status(b, msg);
		refresh_faces();
	} else if (strcmp(name, "fac_add") == 0) {
		if (!*g_fac_id || !*g_fac_path) {
			status(b, "Fill id and path first");
			return;
		}
		/* Display name optional — default to id so Add is never blank. */
		const char *disp = *g_fac_name ? g_fac_name : g_fac_id;
		facade_bind_cmd_add_face(bind, g_fac_id, g_fac_path, disp);
		status(b, "face added");
		refresh_faces();
	} else if (strcmp(name, "fac_remove") == 0) {
		if (!*g_fac_selected) { status(b, "Select face first"); return; }
		facade_bind_cmd_remove_face(bind, g_fac_selected);
		status(b, "face removed");
		refresh_faces();
	} else if (strcmp(name, "fac_default") == 0) {
		if (!*g_fac_selected) { status(b, "Select face first"); return; }
		facade_bind_cmd_set_default_face(bind, g_fac_selected);
		status(b, "default face set");
		refresh_faces();
	} else if (strcmp(name, "fac_switch") == 0) {
		if (!*g_fac_selected) { status(b, "Select face first"); return; }
		/* NULL filter = every surface (admin global swap) */
		facade_bind_cmd_switch_face(bind, g_fac_selected, NULL);
		status(b, "switching face...");
	} else if (strcmp(name, "bp_reload") == 0) {
		facade_bind_cmd_reload_blueprint(bind, NULL);
		status(b, "reloading all blueprints...");
	} else if (strcmp(name, "logic_refresh") == 0) {
		refresh_logics();
	} else if (strcmp(name, "logic_register") == 0) {
		if (!*g_logic_name || !*g_logic_bp || !*g_logic_fac) {
			status(b, "Fill logic, blueprint, face first");
			return;
		}
		facade_bind_cmd_register_logic(bind, g_logic_name, g_logic_bp, g_logic_fac, 0);
		status(b, "logic registered");
		refresh_logics();
	} else if (strcmp(name, "logic_remove") == 0) {
		if (!*g_logic_selected) { status(b, "Select logic first"); return; }
		facade_bind_cmd_remove_logic(bind, g_logic_selected);
		status(b, "logic removed");
		refresh_logics();
	} else if (strcmp(name, "pref_apply_lang") == 0) {
		if (!*g_pref_fac_selected) { status(b, "Select a face on the Language tab"); return; }
		if (*g_i18n_lang)
			facade_bind_cmd_set_pref(bind, g_pref_fac_selected, "language", g_i18n_lang);
		if (*g_pref_fallback)
			facade_bind_cmd_set_pref(bind, g_pref_fac_selected, "fallback", g_pref_fallback);
		status(b, "language prefs applied");
	} else if (strcmp(name, "pref_apply_font") == 0) {
		if (!*g_pref_fac_selected) { status(b, "Select a face on the Language tab"); return; }
		if (*g_pref_font)
			facade_bind_cmd_set_pref(bind, g_pref_fac_selected, "font", g_pref_font);
		if (*g_pref_font_size)
			facade_bind_cmd_set_pref(bind, g_pref_fac_selected, "font_size", g_pref_font_size);
		status(b, "font prefs applied");
	} else if (strcmp(name, "sess_refresh") == 0) {
		refresh_sessions();
	} else if (strcmp(name, "font_reload") == 0) {
		refresh_fonts();
		status(b, "font assignments reloaded");
	} else if (strcmp(name, "font_apply") == 0) {
		if (!*g_font_type_selected) { status(b, "Select a font type first"); return; }
		if (!*g_font_path) { status(b, "Enter a font path first"); return; }
		int rc = facade_bind_cmd_set_font(bind, g_font_type_selected,
		                                  g_font_path, g_font_path);
		if (rc != 0) { status(b, "CMD_SET_FONT failed"); return; }
		char msg[160];
		snprintf(msg, sizeof(msg), "%s → %s", g_font_type_selected, g_font_path);
		status(b, msg);
		refresh_fonts();
	} else if (strcmp(name, "net_reload") == 0) {
		refresh_network();
		status(b, "network policy reloaded");
	} else if (strcmp(name, "net_apply") == 0) {
		/* Only send keys whose buffer differs from the last effective view.
		 * Empty buffer = clear (delete the DB row, fall back to file). */
		int n = 0, cold = 0;
		if (strcmp(g_net_listen, g_net_listen_eff) != 0) {
			facade_bind_cmd_set_network(bind, "net.quic_listen", g_net_listen);
			n++; cold++;
		}
		if (strcmp(g_net_peers, g_net_peers_eff) != 0) {
			facade_bind_cmd_set_network(bind, "net.peers", g_net_peers);
			n++; cold++;
		}
		if (strcmp(g_net_share, g_net_share_eff) != 0) {
			facade_bind_cmd_set_network(bind, "net.share", g_net_share);
			n++;
		}
		if (n == 0) { status(b, "no network changes"); return; }
		refresh_network();
		if (cold) {
			status(b, "saved — restart facaded to apply listen/peers");
			if (g_surface_id)
				facade_bind_send_var_string_to(bind, g_surface_id, "net_hint",
				                               "listen/peers saved — restart facaded");
		} else {
			status(b, "share applied (hot)");
			if (g_surface_id)
				facade_bind_send_var_string_to(bind, g_surface_id, "net_hint",
				                               "share applied — no restart needed");
		}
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
		facade_bind_cmd_add_translation(bind, "en", g_i18n_lang, g_i18n_src, g_i18n_dst);
		status(b, "translation added");
		refresh_translations();
	} else if (strcmp(name, "i18n_set_override") == 0) {
		if (!*g_i18n_src || !*g_i18n_dst || !*g_i18n_lang) {
			status(b, "Fill key, value, and lang first");
			return;
		}
		/* Scope: selected app identity, or global when none. */
		facade_bind_cmd_set_i18n(bind, g_i18n_app_select,
		                         g_i18n_lang, g_i18n_src, g_i18n_dst);
		char msg[160];
		snprintf(msg, sizeof(msg), "override set: %s=%s (%s, %s)",
		         g_i18n_src, g_i18n_dst, g_i18n_lang,
		         *g_i18n_app_select ? g_i18n_app_select : "global");
		status(b, msg);
	} else if (strcmp(name, "i18n_clear_override") == 0) {
		if (!*g_i18n_src || !*g_i18n_lang) {
			status(b, "Fill key and lang first");
			return;
		}
		facade_bind_cmd_set_i18n(bind, g_i18n_app_select,
		                         g_i18n_lang, g_i18n_src, "");
		char msg[160];
		snprintf(msg, sizeof(msg), "override cleared: %s (%s, %s)",
		         g_i18n_src, g_i18n_lang,
		         *g_i18n_app_select ? g_i18n_app_select : "global");
		status(b, msg);
	} else if (strcmp(name, "trans_refresh") == 0) {
		refresh_translations();
	} else if (strcmp(name, "i18n_reimport") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		facade_bind_cmd_import_i18n(bind, g_i18n_app_select);
		status(b, "reimporting i18n...");
	} else if (strcmp(name, "i18n_clear_cache") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		facade_bind_cmd_clear_cache(bind, g_i18n_app_select);
		status(b, "cache cleared");
	} else if (strcmp(name, "app_load_prefs") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		facade_bind_cmd_query_prefs(bind, g_i18n_app_select);
		status(b, "loading prefs...");
	} else if (strcmp(name, "app_apply_lang") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		if (*g_app_lang)
			facade_bind_cmd_set_pref(bind, g_i18n_app_select, "language", g_app_lang);
		if (*g_app_fallback)
			facade_bind_cmd_set_pref(bind, g_i18n_app_select, "fallback", g_app_fallback);
		status(b, "app language prefs applied");
	} else if (strcmp(name, "app_apply_font") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		if (*g_app_font)
			facade_bind_cmd_set_pref(bind, g_i18n_app_select, "font", g_app_font);
		if (*g_app_font_size)
			facade_bind_cmd_set_pref(bind, g_i18n_app_select, "font_size", g_app_font_size);
		status(b, "app font prefs applied");
	} else if (strcmp(name, "app_apply_style") == 0) {
		if (!*g_i18n_app_select) {
			status(b, "Select an app identity first");
			return;
		}
		if (!*g_fac_selected) {
			status(b, "Select a face for the stylesheet first");
			return;
		}
		if (!*g_app_style) {
			status(b, "Enter a stylesheet path first");
			return;
		}
		facade_bind_cmd_set_style(bind, g_fac_selected, g_i18n_app_select, g_app_style);
		status(b, "stylesheet applied (hot-reload)");
	} else if (strcmp(name, "exit") == 0) {
		log_info("groucho: exit signal received");
		g_remaining = 0;
	}
}

/* --- Misc --- */

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)text; (void)ud;
	log_info("groucho: SURFACE_CLOSED surface=%u reason=%s remaining=%u",
	         surface_id, reason_name(reason), remaining);
	g_remaining = 0;
}

static void on_face_crashed(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("groucho: FACE disconnected");
	g_remaining = 0;
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("groucho: disconnected from facaded");
}

/* --- Blueprint path helper --- */

static void bp_path_for_app(char *out, size_t outcap,
                            const char *facade_home, const char *bp_file) {
	/* Dev convenience: check source tree first */
	const char *src_root = getenv("FACADE_SRC");
	if (src_root && *src_root) {
		char src_path[512];
		snprintf(src_path, sizeof(src_path), "%s/apps/groucho/%s",
		         src_root, bp_file);
		FILE *f = fopen(src_path, "r");
		if (f) { fclose(f); snprintf(out, outcap, "%s", src_path); return; }
	}
	snprintf(out, outcap, "%s/apps/groucho/%s", facade_home, bp_file);
}

/* --- Main --- */

int main(int argc, char **argv) {
	const char *uri = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (!uri)
			uri = argv[i];
	}

	if (!uri) {
		const char *mh = getenv("FACADE_HOME");
		if (!mh || !*mh) {
			const char *h = getenv("HOME");
			static char mbuf[512];
			snprintf(mbuf, sizeof(mbuf), "%s/.facade", h ? h : "/tmp");
			mh = mbuf;
		}
		static char buf[512];
		snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		uri = buf;
	}

	char log_path[256];
	const char *mh2 = getenv("FACADE_HOME");
	if (!mh2 || !*mh2) {
		const char *h = getenv("HOME");
		static char mbuf[512];
		snprintf(mbuf, sizeof(mbuf), "%s/.facade", h ? h : "/tmp");
		mh2 = mbuf;
	}
	snprintf(log_path, sizeof(log_path), "%s/log/groucho.log", mh2);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("groucho starting: uri=%s", uri);

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	facade_bind_on_ack(bind, on_ack, NULL);
	facade_bind_on_state(bind, on_state, NULL);
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);

	/* Entry onchange signals */
	facade_bind_on_signal(bind, "bp_logic", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_name", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_path", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_id", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_path", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_name", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_name", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_bp", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_fac", on_signal, NULL);
	facade_bind_on_signal(bind, "pref_font", on_signal, NULL);
	facade_bind_on_signal(bind, "pref_font_size", on_signal, NULL);
	facade_bind_on_signal(bind, "pref_fallback", on_signal, NULL);
	facade_bind_on_signal(bind, "app_lang", on_signal, NULL);
	facade_bind_on_signal(bind, "app_fallback", on_signal, NULL);
	facade_bind_on_signal(bind, "app_font", on_signal, NULL);
	facade_bind_on_signal(bind, "app_font_size", on_signal, NULL);
	facade_bind_on_signal(bind, "app_style", on_signal, NULL);
	facade_bind_on_signal(bind, "font_path", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_src", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_dst", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_lang", on_signal, NULL);

	/* ComboBox picks (onchange → index as decimal string) */
	facade_bind_on_signal(bind, "fac_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "pref_fac_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "lang_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "app_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "trans_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "sess_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "font_type_pick", on_signal, NULL);

	/* Button click signals */
	facade_bind_on_signal(bind, "fac_scan", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_refresh", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_add", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_remove", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_refresh", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_add", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_remove", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_default", on_signal, NULL);
	facade_bind_on_signal(bind, "fac_switch", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_reload", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_refresh", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_register", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_remove", on_signal, NULL);
	facade_bind_on_signal(bind, "pref_apply_lang", on_signal, NULL);
	facade_bind_on_signal(bind, "pref_apply_font", on_signal, NULL);
	facade_bind_on_signal(bind, "sess_refresh", on_signal, NULL);
	facade_bind_on_signal(bind, "font_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "font_reload", on_signal, NULL);
	facade_bind_on_signal(bind, "net_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "net_reload", on_signal, NULL);
	facade_bind_on_signal(bind, "launch_fonzie", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_add", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_set_override", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_clear_override", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_reimport", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_clear_cache", on_signal, NULL);
	facade_bind_on_signal(bind, "app_load_prefs", on_signal, NULL);
	facade_bind_on_signal(bind, "app_apply_lang", on_signal, NULL);
	facade_bind_on_signal(bind, "app_apply_font", on_signal, NULL);
	facade_bind_on_signal(bind, "app_apply_style", on_signal, NULL);
	facade_bind_on_signal(bind, "trans_refresh", on_signal, NULL);
	facade_bind_on_signal(bind, "exit", on_signal, NULL);

	facade_bind_on_face_crashed(bind, on_face_crashed, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);
	facade_bind_on_disconnected(bind, on_disconnected, NULL);

	int rc = facade_bind_hello(bind, "groucho", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char bp_path[512];
	const char *bp_file = "groucho-0.2.4.face";
	const char *mh = getenv("FACADE_HOME");
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		mh = buf;
	}
	bp_path_for_app(bp_path, sizeof(bp_path), mh, bp_file);

	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}
	log_info("groucho: loaded blueprint (%zu bytes)", strlen(bp_text));

	rc = facade_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	log_info("groucho: waiting for tree...");

	while (g_remaining) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", facade_bind_error_string(prc));
			break;
		}
		status_check_expire(bind);
	}

	facade_bind_disconnect(bind);
	log_info("groucho exiting");
	log_close();
	return 0;
}
