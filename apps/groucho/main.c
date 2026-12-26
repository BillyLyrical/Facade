/* main.c */
/* groucho — facade admin app, v0.3 */

#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <signal.h>
#include <unistd.h>
#include <poll.h>
#include <sys/time.h>
#include <dirent.h>
#include <fnmatch.h>
#include <fontconfig/fontconfig.h>

#include <facade/bind.h>
#include <facade/wire.h>
#include <facade/log.h>

static facade_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;
static uint16_t g_picker_surface_id = 0;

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
/* Language is per-user: ordered pack chain (max 6). Stored under "*". */
static char g_pref_language[512] = "";
/* Whose prefs a pending STATE_PREFS is for: "*" = user, else app identity. */
static char g_prefs_target[128] = "";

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
static char g_cfg_font_path[512] = "";          /* [face] font from ~/.facade/config */

/* Picker surface (second Window). Font scan reuses fonzie's font_dirs
 * file (~/.config/fonzie/font_dirs) so user dirs stay in one place. */
#define PICK_MAX 128
static int  g_picking_type = -1;
static int  g_fonts_scanned = 0;
static char g_pick_opts[8192];                 /* filtered labels for combo */
static char g_pick_labels[PICK_MAX][256];
static char g_pick_paths[PICK_MAX][512];
static int  g_pick_count = 0;
static char g_pick_filter[128] = "";
static char g_pick_reject[128] = "";            /* exclude glob, e.g. *Noto* */
static char g_pick_path_entry[512] = "";        /* pasted path before Use */
static char g_pick_selected_path[512] = "";
static char g_pick_selected_label[256] = "";
static char g_picker_bp_registered = 0;

/* Defined later; picker open path needs them early. */
static char *read_file(const char *path);
static void status(facade_bind_t *b, const char *msg);
static void bp_path_for_app(char *out, size_t outcap,
                            const char *facade_home, const char *bp_file);

/* --- Font discovery (groucho-owned; user dirs from fonzie font_dirs) --- */

typedef struct { char path[512]; char family[128]; char style[64]; } gfont_t;
static gfont_t *g_fonts = NULL;
static int g_fonts_n = 0;
static int g_fonts_cap = 0;

static void fonts_grow(void) {
	if (g_fonts_n < g_fonts_cap) return;
	int cap = g_fonts_cap ? g_fonts_cap * 2 : 256;
	gfont_t *p = realloc(g_fonts, cap * sizeof(gfont_t));
	if (!p) return;
	g_fonts = p;
	g_fonts_cap = cap;
}

static int has_font_ext(const char *name, const char *ext) {
	size_t n = strlen(name), e = strlen(ext);
	return n > e && strcasecmp(name + n - e, ext) == 0;
}

static void fonts_scan_dir(const char *dir) {
	DIR *d = opendir(dir);
	if (!d) return;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		if (!has_font_ext(ent->d_name, ".ttf") && !has_font_ext(ent->d_name, ".otf"))
			continue;
		fonts_grow();
		if (!g_fonts) break;
		gfont_t *f = &g_fonts[g_fonts_n];
		snprintf(f->path, sizeof(f->path), "%s/%s", dir, ent->d_name);
		snprintf(f->family, sizeof(f->family), "%s", ent->d_name);
		f->style[0] = '\0';
		g_fonts_n++;
	}
	closedir(d);
}

static void fonts_scan_system(void) {
	FcInit();
	FcPattern *pattern = FcPatternCreate();
	FcObjectSet *os = FcObjectSetBuild(FC_FILE, FC_FAMILY, FC_STYLE, NULL);
	FcFontSet *fs = FcFontList(NULL, pattern, os);
	if (fs) {
		for (int i = 0; i < fs->nfont; i++) {
			FcChar8 *file = NULL, *family = NULL, *style = NULL;
			FcPatternGetString(fs->fonts[i], FC_FILE, 0, &file);
			FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &family);
			FcPatternGetString(fs->fonts[i], FC_STYLE, 0, &style);
			if (!file) continue;
			fonts_grow();
			if (!g_fonts) break;
			gfont_t *f = &g_fonts[g_fonts_n];
			snprintf(f->path, sizeof(f->path), "%s", file);
			snprintf(f->family, sizeof(f->family), "%s", family ? (const char *)family : "Unknown");
			snprintf(f->style, sizeof(f->style), "%s", style ? (const char *)style : "Regular");
			g_fonts_n++;
		}
		FcFontSetDestroy(fs);
	}
	FcPatternDestroy(pattern);
	FcObjectSetDestroy(os);
}

/* Same classification heuristic as fonzie / broker font.c */
static const char *font_classify(const char *family, const char *style) {
	char buf[256];
	snprintf(buf, sizeof(buf), "%s %s", family ? family : "", style ? style : "");
	if (strcasestr(buf, "Mono") || strcasestr(buf, "Console") || strcasestr(buf, "Code"))
		return "mono";
	if (strcasestr(buf, "LCD") || strcasestr(buf, "LED") || strcasestr(buf, "Segment"))
		return "led";
	if (strcasestr(buf, "Pixel") || strcasestr(buf, "Bitmap") || strcasestr(buf, "8x8"))
		return "pixel";
	if (strcasestr(buf, "Display") || strcasestr(buf, "Impact") || strcasestr(buf, "Black") ||
	    strcasestr(buf, "Heavy") || strcasestr(buf, "Ultra") || strcasestr(buf, "ExtraBold"))
		return "display";
	if (strcasestr(buf, "Cursive") || strcasestr(buf, "Handwriting") || strcasestr(buf, "Calligra") ||
	    strcasestr(buf, "Script"))
		return "cursive";
	if (strcasestr(buf, "Small") || strcasestr(buf, "Compact") || strcasestr(buf, "Thin"))
		return "small";
	if (strcasestr(buf, "Serif"))
		return "serif";
	return "sans";
}

static void fonts_scan_all(void) {
	if (g_fonts_scanned) return;
	fonts_scan_system();
	/* User dirs: shared with fonzie so one file owns both apps. */
	const char *cfg = getenv("XDG_CONFIG_HOME");
	char dirsfile[600];
	if (cfg && *cfg)
		snprintf(dirsfile, sizeof(dirsfile), "%s/fonzie/font_dirs", cfg);
	else {
		const char *home = getenv("HOME");
		snprintf(dirsfile, sizeof(dirsfile), "%s/.config/fonzie/font_dirs",
		         home ? home : "/tmp");
	}
	FILE *f = fopen(dirsfile, "r");
	if (f) {
		char line[512];
		while (fgets(line, sizeof(line), f)) {
			size_t len = strlen(line);
			while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
				line[--len] = '\0';
			if (len) fonts_scan_dir(line);
		}
		fclose(f);
	}
	g_fonts_scanned = 1;
	log_info("groucho: scanned %d fonts (dirs=%s)", g_fonts_n, dirsfile);
}

/* Match: empty pattern = pass; contains * or ? = casefold glob; else substring. */
static int pick_match_pat(const char *pat, const char *s) {
	if (!pat || !*pat) return 1;
	if (!s) s = "";
	if (strchr(pat, '*') || strchr(pat, '?'))
		return fnmatch(pat, s, FNM_CASEFOLD) == 0;
	return strcasestr(s, pat) != NULL;
}

/* Reject glob hits label or path → hide from the combo. Session-only (memory). */
static int pick_rejected(const char *label, const char *path) {
	if (!g_pick_reject[0]) return 0;
	return pick_match_pat(g_pick_reject, label) || pick_match_pat(g_pick_reject, path);
}

/* [face] font=… in $FACADE_HOME/config — platform default for type "system". */
static void config_load_face_font(void) {
	g_cfg_font_path[0] = '\0';
	const char *mh = getenv("FACADE_HOME");
	char path[600];
	if (mh && *mh)
		snprintf(path, sizeof(path), "%s/config", mh);
	else {
		const char *home = getenv("HOME");
		snprintf(path, sizeof(path), "%s/.facade/config", home ? home : "/tmp");
	}
	FILE *f = fopen(path, "r");
	if (!f) return;
	char line[600];
	int in_face = 0;
	while (fgets(line, sizeof(line), f)) {
		char *s = line;
		while (*s == ' ' || *s == '\t') s++;
		if (*s == '#' || *s == '\n' || *s == '\r' || *s == '\0') continue;
		size_t n = strlen(s);
		while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' '))
			s[--n] = '\0';
		if (*s == '[') {
			in_face = (strncmp(s, "[face]", 6) == 0);
			continue;
		}
		if (!in_face) continue;
		if (strncmp(s, "font", 4) != 0) continue;
		char *eq = strchr(s, '=');
		if (!eq) continue;
		char *val = eq + 1;
		while (*val == ' ' || *val == '\t') val++;
		if (!*val) continue;
		snprintf(g_cfg_font_path, sizeof(g_cfg_font_path), "%s", val);
		break;
	}
	fclose(f);
	if (g_cfg_font_path[0])
		log_info("groucho: config [face] font = %s", g_cfg_font_path);
}

static void picker_send_opts(void) {
	if (!g_picker_surface_id || !bind || g_picking_type < 0) return;
	const char *type = FONT_TYPES[g_picking_type];
	/* system = platform default: any font may be chosen, not a name class. */
	int is_system = (strcmp(type, "system") == 0);
	g_pick_count = 0;
	g_pick_opts[0] = '\0';
	int pos = 0;
	for (int i = 0; i < g_fonts_n && g_pick_count < PICK_MAX; i++) {
		if (!is_system &&
		    strcmp(font_classify(g_fonts[i].family, g_fonts[i].style), type) != 0)
			continue;
		char label[256];
		if (g_fonts[i].style[0])
			snprintf(label, sizeof(label), "%s (%s)", g_fonts[i].family, g_fonts[i].style);
		else
			snprintf(label, sizeof(label), "%s", g_fonts[i].family);
		if (pick_rejected(label, g_fonts[i].path))
			continue;
		if (!pick_match_pat(g_pick_filter, label) &&
		    !pick_match_pat(g_pick_filter, g_fonts[i].path))
			continue;
		snprintf(g_pick_labels[g_pick_count], sizeof(g_pick_labels[0]), "%s", label);
		snprintf(g_pick_paths[g_pick_count], sizeof(g_pick_paths[0]), "%s", g_fonts[i].path);
		g_pick_count++;
		if (pos > 0 && pos < (int)sizeof(g_pick_opts) - 1)
			g_pick_opts[pos++] = ',';
		int w = snprintf(g_pick_opts + pos, sizeof(g_pick_opts) - pos, "%s", label);
		if (w > 0 && pos + w < (int)sizeof(g_pick_opts)) pos += w;
	}
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_opts", g_pick_opts);
	char msg[80];
	if (g_pick_reject[0])
		snprintf(msg, sizeof(msg), "%d fonts (reject %s)", g_pick_count, g_pick_reject);
	else
		snprintf(msg, sizeof(msg), "%d fonts", g_pick_count);
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_status", msg);
}

static void picker_push_state(void) {
	if (!g_picker_surface_id || !bind || g_picking_type < 0) return;
	const char *type = FONT_TYPES[g_picking_type];
	char title[80], cur[600];
	snprintf(title, sizeof(title), "Select a %s font", type);
	if (g_font_names[g_picking_type][0])
		snprintf(cur, sizeof(cur), "%s", g_font_names[g_picking_type]);
	else if (g_font_paths[g_picking_type][0])
		snprintf(cur, sizeof(cur), "%s", g_font_paths[g_picking_type]);
	else
		snprintf(cur, sizeof(cur), "(unset)");
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_title", title);
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_current", cur);
	{
		char sel[16];
		snprintf(sel, sizeof(sel), "%d", g_picking_type);
		facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_type_sel", sel);
	}
	/* Prefill selection from DB assignment if path matches a scanned font */
	g_pick_selected_path[0] = '\0';
	g_pick_selected_label[0] = '\0';
	if (g_font_paths[g_picking_type][0]) {
		snprintf(g_pick_selected_path, sizeof(g_pick_selected_path), "%s",
		         g_font_paths[g_picking_type]);
		if (g_font_names[g_picking_type][0])
			snprintf(g_pick_selected_label, sizeof(g_pick_selected_label), "%s",
			         g_font_names[g_picking_type]);
		else
			snprintf(g_pick_selected_label, sizeof(g_pick_selected_label), "%s",
			         g_pick_selected_path);
	}
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_selected",
	                               g_pick_selected_label[0] ? g_pick_selected_label : "--");
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_reject", g_pick_reject);
	facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_path", g_pick_path_entry);
	picker_send_opts();
}

static int picker_ensure_surface(void) {
	if (g_picker_surface_id) return 0;
	/* Register once; if already registered and waiting for ready, just wait. */
	if (g_picker_bp_registered && !g_picker_surface_id) {
		/* Could be first-register-in-flight OR closed-and-needs-reopen.
		 * closed path clears g_picker_bp_registered in on_surface_closed. */
	}
	const char *mh = getenv("FACADE_HOME");
	char path[512], *text;
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		mh = buf;
	}
	bp_path_for_app(path, sizeof(path), mh, "groucho-font-picker.face");
	text = read_file(path);
	if (!text) {
		log_error("groucho: picker blueprint missing: %s", path);
		return -1;
	}
	int rc = facade_bind_register(bind, text);
	free(text);
	if (rc != 0) {
		log_error("groucho: picker REGISTER failed: %s", facade_bind_error_string(rc));
		return -1;
	}
	g_picker_bp_registered = 1;
	log_info("groucho: picker surface registered");
	return 0; /* wait for on_surface_ready */
}

static void font_pick_open(int type_idx) {
	if (type_idx < 0 || type_idx >= FONT_TYPE_COUNT) return;
	g_picking_type = type_idx;
	g_pick_filter[0] = '\0';
	g_pick_path_entry[0] = '\0';
	fonts_scan_all();
	if (picker_ensure_surface() != 0) {
		status(bind, "font picker failed to open");
		return;
	}
	if (g_picker_surface_id)
		picker_push_state();
	/* else: wait for on_surface_ready → picker_push_state */
	status(bind, "font picker open");
}

/* Log policy (CMD_SET_LOG / CMD_STATE_LOG). target = "" | "app:<id>" | "face:<type>". */
static char g_log_global_level[8] = "2";
static char g_log_face_level[8] = "inherit";
static char g_log_app_level[8] = "inherit";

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

#define LANG_CHAIN_MAX 6

/* True if pack already listed in the comma-separated chain. Pure. */
static int lang_chain_has(const char *chain, const char *pack)
{
	size_t n = strlen(pack);
	const char *p = chain;
	while (*p) {
		while (*p == ',' || *p == ' ' || *p == '\t') p++;
		const char *s = p;
		while (*p && *p != ',') p++;
		const char *e = p;
		while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
		if ((size_t)(e - s) == n && strncmp(s, pack, n) == 0)
			return 1;
	}
	return 0;
}

/* Count non-empty packs in a comma-separated chain. Pure. */
static int lang_chain_count(const char *chain)
{
	int n = 0, in = 0;
	for (const char *p = chain; *p; p++) {
		if (*p == ',' || *p == ' ' || *p == '\t') in = 0;
		else if (!in) { in = 1; n++; }
	}
	return n;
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
	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "fac_list", options);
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

/* STATE_FONTS: str type, str font_path, str font_name → table rows */
static void handle_state_fonts(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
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
	/* system with no DB row → default to config [face] font (platform default). */
	config_load_face_font();
	for (int t = 0; t < FONT_TYPE_COUNT; t++) {
		if (strcmp(FONT_TYPES[t], "system") != 0) continue;
		if (g_font_paths[t][0] || !g_cfg_font_path[0]) continue;
		snprintf(g_font_paths[t], sizeof(g_font_paths[t]), "%s", g_cfg_font_path);
		const char *base = strrchr(g_cfg_font_path, '/');
		snprintf(g_font_names[t], sizeof(g_font_names[t]), "%s",
		         base ? base + 1 : g_cfg_font_path);
		break;
	}
	if (!g_surface_id || !bind) return;
	for (int t = 0; t < FONT_TYPE_COUNT; t++) {
		char vname[64], pkey[64];
		const char *label = g_font_names[t][0] ? g_font_names[t]
		                  : (g_font_paths[t][0] ? g_font_paths[t] : "(unset)");
		snprintf(vname, sizeof(vname), "font_%s", FONT_TYPES[t]);
		snprintf(pkey, sizeof(pkey), "font_%s_path", FONT_TYPES[t]);
		facade_bind_send_var_string_to(bind, g_surface_id, vname, label);
		facade_bind_send_var_string_to(bind, g_surface_id, pkey,
		                               g_font_paths[t][0] ? g_font_paths[t] : "");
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

/* STATE_LOG: [count][{target}{level:u8}{roll:u8}{keep:u16}]+ */
static void handle_state_log(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	char status[1024];
	int spos = 0;
	status[0] = '\0';

	for (uint16_t i = 0; i < count && off < len; i++) {
		char target[128];
		if (read_wire_str(payload, len, &off, target, sizeof(target)) < 0) break;
		if (off + 4 > len) break;
		int level = payload[off];
		int roll  = payload[off + 1];
		int keep  = (int)payload[off + 2] | ((int)payload[off + 3] << 8);
		off += 4;

		char lv[8];
		snprintf(lv, sizeof(lv), "%d", level);
		if (strcmp(target, "global") == 0)
			snprintf(g_log_global_level, sizeof(g_log_global_level), "%d", level);
		else if (strncmp(target, "face:", 5) == 0)
			snprintf(g_log_face_level, sizeof(g_log_face_level), "%d", level);
		else if (strncmp(target, "app:", 4) == 0)
			snprintf(g_log_app_level, sizeof(g_log_app_level), "%d", level);

		int w = snprintf(status + spos, sizeof(status) - spos,
		                 "%s%s=%d (%s, %dd)", spos > 0 ? "  ·  " : "",
		                 target, level, roll ? "daily" : "off", keep);
		if (w > 0 && spos + w < (int)sizeof(status)) spos += w;
	}

	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "log_status",
		                               status[0] ? status : "log policy: (empty)");
	}
	log_info("groucho: STATE_LOG %s", status);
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

/* STATE_PREFS carries key/value rows for the last query_prefs target.
 * Language is always the user chain ("*"); font/font_size follow the target. */
static void handle_state_prefs(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	int user = (strcmp(g_prefs_target, "*") == 0);
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	for (uint16_t i = 0; i < count && off < len; i++) {
		char key[128], val[512];
		if (read_wire_str(payload, len, &off, key, sizeof(key)) < 0) break;
		if (read_wire_str(payload, len, &off, val, sizeof(val)) < 0) break;
		if (user && strcmp(key, "language") == 0)
			snprintf(g_pref_language, sizeof(g_pref_language), "%s", val);
		else if (user && strcmp(key, "font") == 0)
			snprintf(g_pref_font, sizeof(g_pref_font), "%s", val);
		else if (user && strcmp(key, "font_size") == 0)
			snprintf(g_pref_font_size, sizeof(g_pref_font_size), "%s", val);
		else if (!user && strcmp(key, "font") == 0)
			snprintf(g_app_font, sizeof(g_app_font), "%s", val);
		else if (!user && strcmp(key, "font_size") == 0)
			snprintf(g_app_font_size, sizeof(g_app_font_size), "%s", val);
	}
	if (g_surface_id && bind) {
		if (user) {
			facade_bind_send_var_string_to(bind, g_surface_id, "pref_language", g_pref_language);
			facade_bind_send_var_string_to(bind, g_surface_id, "pref_font", g_pref_font);
			facade_bind_send_var_string_to(bind, g_surface_id, "pref_font_size", g_pref_font_size);
		} else {
			facade_bind_send_var_string_to(bind, g_surface_id, "app_font", g_app_font);
			facade_bind_send_var_string_to(bind, g_surface_id, "app_font_size", g_app_font_size);
		}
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
	case CMD_STATE_LOG:          handle_state_log(payload, len);          break;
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
static void refresh_log(void)          { if (bind) facade_bind_cmd_query_log(bind); }
/* User scope ("*"): language pack chain + global default font. */
static void refresh_user_prefs(void) {
	if (!bind) return;
	snprintf(g_prefs_target, sizeof(g_prefs_target), "%s", "*");
	facade_bind_cmd_query_prefs(bind, "*");
}

/* level "inherit" = 0xFF (clear the override row). */
static int log_apply(facade_bind_t *b, const char *target, const char *level_str) {
	int lv;
	if (strcmp(level_str, "inherit") == 0)
		lv = 0xFF;
	else {
		lv = atoi(level_str);
		if (lv < 0 || lv > 5) { status(b, "level must be 0-5 or inherit"); return -1; }
	}
	int rc = facade_bind_cmd_set_log(bind, target, lv, 0, 0);
	if (rc != 0) { status(b, "CMD_SET_LOG failed"); return -1; }
	refresh_log();
	return 0;
}

static void refresh_all(void) {
	refresh_blueprints();
	refresh_faces();
	refresh_logics();
	refresh_languages();
	refresh_translations();
	refresh_sessions();
	refresh_fonts();
	refresh_network();
	refresh_log();
	refresh_user_prefs();
	update_i18n_sources();
}

/* Cached entries — STATE_* rebuilds lists; these are local and must
 * be re-published on every seat (fresh face has no history). */
static void push_settings(void) {
	if (!g_surface_id || !bind) return;
	/* Face parser rejects commas in default(); options are pushed here. */
	facade_bind_send_var_string_to(bind, g_surface_id, "log_level_opts",
	                               "inherit,0,1,2,3,4,5");
	facade_bind_send_var_string_to(bind, g_surface_id, "app_font", g_app_font);
	facade_bind_send_var_string_to(bind, g_surface_id, "app_font_size", g_app_font_size);
	/* i18n_lang is the Translations pane code field; pref_language is the user chain. */
	facade_bind_send_var_string_to(bind, g_surface_id, "i18n_lang", g_i18n_lang);
	facade_bind_send_var_string_to(bind, g_surface_id, "pref_language", g_pref_language);
	facade_bind_send_var_string_to(bind, g_surface_id, "pref_font", g_pref_font);
	facade_bind_send_var_string_to(bind, g_surface_id, "pref_font_size", g_pref_font_size);
	facade_bind_send_var_string_to(bind, g_surface_id, "i18n_app_select", g_i18n_app_select);
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)b; (void)reason; (void)ud;
	if (g_surface_id && surface_id != g_surface_id) {
		g_picker_surface_id = surface_id;
		log_info("groucho: picker surface %u ready", surface_id);
		picker_push_state();
		return;
	}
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

	if (strcmp(name, "font_type_pick") == 0) {
		/* Legacy combo removed from Fonts tab. */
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

	/* Languages combo: append a known pack into the user chain if room. */
	if (strcmp(name, "lang_pick") == 0 && val && type == TAG_STRING) {
		char code[64];
		if (pick_lang((const char *)val, code, sizeof(code)) == 0) {
			if (!lang_chain_has(g_pref_language, code) &&
			    lang_chain_count(g_pref_language) < LANG_CHAIN_MAX) {
				char next[512];
				snprintf(next, sizeof(next), "%s%s%s",
				         g_pref_language, *g_pref_language ? ", " : "", code);
				snprintf(g_pref_language, sizeof(g_pref_language), "%s", next);
			}
		}
		if (g_surface_id && bind)
			facade_bind_send_var_string_to(bind, g_surface_id, "pref_language", g_pref_language);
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
	CAPTURE("pref_language", g_pref_language);
	CAPTURE("app_font",    g_app_font);
	CAPTURE("app_font_size", g_app_font_size);
	CAPTURE("app_style",   g_app_style);
	CAPTURE("net_listen",  g_net_listen);
	CAPTURE("net_peers",   g_net_peers);
	CAPTURE("net_share",   g_net_share);
	CAPTURE("i18n_src",    g_i18n_src);
	CAPTURE("i18n_dst",    g_i18n_dst);
	CAPTURE("i18n_lang",   g_i18n_lang);

	#undef CAPTURE

	(void)val_len;

	if (strcmp(name, "log_global_pick") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_log_global_level) - 1 ? val_len : (int)sizeof(g_log_global_level) - 1;
		memcpy(g_log_global_level, val, n); g_log_global_level[n] = '\0';
		return;
	}
	if (strcmp(name, "log_face_pick") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_log_face_level) - 1 ? val_len : (int)sizeof(g_log_face_level) - 1;
		memcpy(g_log_face_level, val, n); g_log_face_level[n] = '\0';
		return;
	}
	if (strcmp(name, "log_app_pick") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_log_app_level) - 1 ? val_len : (int)sizeof(g_log_app_level) - 1;
		memcpy(g_log_app_level, val, n); g_log_app_level[n] = '\0';
		return;
	}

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
		if (!*g_pref_language) { status(b, "Enter a language chain first"); return; }
		facade_bind_cmd_set_language(bind, g_pref_language);
		status(b, "language chain applied (user)");
		refresh_user_prefs();
	} else if (strcmp(name, "pref_apply_font") == 0) {
		/* Fonts are global — write under "*", never a face or app. */
		if (*g_pref_font)
			facade_bind_cmd_set_pref(bind, "*", "font", g_pref_font);
		if (*g_pref_font_size)
			facade_bind_cmd_set_pref(bind, "*", "font_size", g_pref_font_size);
		status(b, "font prefs applied (user)");
		refresh_user_prefs();
	} else if (strcmp(name, "sess_refresh") == 0) {
		refresh_sessions();
	} else if (strcmp(name, "font_reload") == 0) {
		refresh_fonts();
		status(b, "font assignments reloaded");
	} else if (strncmp(name, "font_pick_", 10) == 0) {
		const char *tname = name + 10;
		for (int t = 0; t < FONT_TYPE_COUNT; t++) {
			if (strcmp(FONT_TYPES[t], tname) != 0) continue;
			font_pick_open(t);
			return;
		}
	} else if (strcmp(name, "pick_type") == 0 && val && type == TAG_STRING) {
		int idx = atoi((const char *)val);
		if (idx >= 0 && idx < FONT_TYPE_COUNT && idx != g_picking_type) {
			g_picking_type = idx;
			g_pick_filter[0] = '\0';
			g_pick_selected_path[0] = '\0';
			g_pick_selected_label[0] = '\0';
			picker_push_state();
		}
		return;
	} else if (strcmp(name, "pick_search") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_pick_filter) - 1 ? val_len : (int)sizeof(g_pick_filter) - 1;
		memcpy(g_pick_filter, val, n); g_pick_filter[n] = '\0';
		picker_send_opts();
		return;
	} else if (strcmp(name, "pick_reject") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_pick_reject) - 1 ? val_len : (int)sizeof(g_pick_reject) - 1;
		memcpy(g_pick_reject, val, n); g_pick_reject[n] = '\0';
		picker_send_opts();
		return;
	} else if (strcmp(name, "pick_path") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_pick_path_entry) - 1 ? val_len : (int)sizeof(g_pick_path_entry) - 1;
		memcpy(g_pick_path_entry, val, n); g_pick_path_entry[n] = '\0';
		return;
	} else if (strcmp(name, "pick_path_use") == 0) {
		if (!*g_pick_path_entry) { status(b, "paste a font path first"); return; }
		if (access(g_pick_path_entry, R_OK) != 0) {
			status(b, "path not readable");
			return;
		}
		snprintf(g_pick_selected_path, sizeof(g_pick_selected_path), "%s",
		         g_pick_path_entry);
		const char *base = strrchr(g_pick_path_entry, '/');
		base = base ? base + 1 : g_pick_path_entry;
		snprintf(g_pick_selected_label, sizeof(g_pick_selected_label), "%s", base);
		if (g_picker_surface_id && bind)
			facade_bind_send_var_string_to(bind, g_picker_surface_id,
			                               "pick_selected", g_pick_selected_label);
		status(b, "path selected — Apply to assign");
		return;
	} else if (strcmp(name, "pick_select") == 0 && val && type == TAG_STRING) {
		int idx = atoi((const char *)val);
		if (idx >= 0 && idx < g_pick_count) {
			snprintf(g_pick_selected_path, sizeof(g_pick_selected_path), "%s",
			         g_pick_paths[idx]);
			snprintf(g_pick_selected_label, sizeof(g_pick_selected_label), "%s",
			         g_pick_labels[idx]);
			if (g_picker_surface_id && bind)
				facade_bind_send_var_string_to(bind, g_picker_surface_id,
				                               "pick_selected", g_pick_selected_label);
		}
		return;
	} else if (strcmp(name, "pick_apply") == 0) {
		if (g_picking_type < 0) { status(b, "no font type selected"); return; }
		if (!*g_pick_selected_path) { status(b, "choose a font first"); return; }
		const char *tname = FONT_TYPES[g_picking_type];
		int rc = facade_bind_cmd_set_font(bind, tname, g_pick_selected_path,
		                                  g_pick_selected_label);
		if (rc != 0) { status(b, "CMD_SET_FONT failed"); return; }
		char msg[320];
		snprintf(msg, sizeof(msg), "%s → %s", tname, g_pick_selected_label);
		status(b, msg);
		refresh_fonts();
		if (g_picker_surface_id && bind)
			facade_bind_send_var_string_to(bind, g_picker_surface_id, "pick_status", msg);
		return;
	} else if (strcmp(name, "pick_close") == 0) {
		/* App-initiated close: CMD_CLOSE via bind; clear local picker state
		 * because facade_bind_close_surface drops the sid before SURFACE_CLOSED. */
		if (g_picker_surface_id && bind) {
			facade_bind_close_surface(bind, g_picker_surface_id);
			g_picker_surface_id = 0;
			g_picker_bp_registered = 0;
			g_picking_type = -1;
			g_pick_filter[0] = '\0';
			status(b, "picker closed");
		}
		return;
	} else if (strcmp(name, "net_reload") == 0) {
		refresh_network();
		status(b, "network policy reloaded");
	} else if (strcmp(name, "log_reload") == 0) {
		refresh_log();
		status(b, "log policy reloaded");
	} else if (strcmp(name, "log_global_apply") == 0) {
		if (log_apply(b, "", g_log_global_level) == 0)
			status(b, "global log level applied");
	} else if (strcmp(name, "log_face_apply") == 0) {
		if (!*g_fac_selected) { status(b, "Select a face first"); return; }
		char target[160];
		snprintf(target, sizeof(target), "face:%s", g_fac_selected);
		if (log_apply(b, target, g_log_face_level) == 0) {
			char msg[192];
			snprintf(msg, sizeof(msg), "%s → %s", target, g_log_face_level);
			status(b, msg);
		}
	} else if (strcmp(name, "log_app_apply") == 0) {
		if (!*g_i18n_app_select) { status(b, "Select an app first"); return; }
		char target[320];
		snprintf(target, sizeof(target), "app:%s", g_i18n_app_select);
		if (log_apply(b, target, g_log_app_level) == 0) {
			char msg[352];
			snprintf(msg, sizeof(msg), "%s → %s", target, g_log_app_level);
			status(b, msg);
		}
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
		snprintf(g_prefs_target, sizeof(g_prefs_target), "%s", g_i18n_app_select);
		facade_bind_cmd_query_prefs(bind, g_i18n_app_select);
		status(b, "loading prefs...");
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
	if (surface_id == g_picker_surface_id) {
		g_picker_surface_id = 0;
		g_picker_bp_registered = 0;
		g_picking_type = -1;
		return; /* main window stays up */
	}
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
		/* squiz exports this for the logic process it spawns */
		uri = getenv("FACADE_BROKER_URI");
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

	log_init(NULL);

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
	facade_bind_on_signal(bind, "pref_language", on_signal, NULL);
	facade_bind_on_signal(bind, "app_font", on_signal, NULL);
	facade_bind_on_signal(bind, "app_font_size", on_signal, NULL);
	facade_bind_on_signal(bind, "app_style", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_src", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_dst", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_lang", on_signal, NULL);

	/* ComboBox picks (onchange → index as decimal string) */
	facade_bind_on_signal(bind, "fac_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "logic_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "bp_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "lang_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "app_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "trans_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "sess_pick", on_signal, NULL);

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
	facade_bind_on_signal(bind, "font_reload", on_signal, NULL);
	/* Font picker (per-type Select + picker surface) */
	{
		static const char *picks[] = {
			"font_pick_sans", "font_pick_serif", "font_pick_mono",
			"font_pick_display", "font_pick_small", "font_pick_cursive",
			"font_pick_led", "font_pick_pixel", "font_pick_system",
			"pick_search", "pick_select", "pick_apply", "pick_close",
			"pick_type", "pick_reject", "pick_path", "pick_path_use",
			NULL
		};
		for (int i = 0; picks[i]; i++)
			facade_bind_on_signal(bind, picks[i], on_signal, NULL);
	}
	facade_bind_on_signal(bind, "net_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "net_reload", on_signal, NULL);
	facade_bind_on_signal(bind, "net_listen", on_signal, NULL);
	facade_bind_on_signal(bind, "net_peers", on_signal, NULL);
	facade_bind_on_signal(bind, "net_share", on_signal, NULL);
	facade_bind_on_signal(bind, "log_global_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "log_face_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "log_app_pick", on_signal, NULL);
	facade_bind_on_signal(bind, "log_global_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "log_face_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "log_app_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "log_reload", on_signal, NULL);
	facade_bind_on_signal(bind, "launch_fonzie", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_add", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_set_override", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_clear_override", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_reimport", on_signal, NULL);
	facade_bind_on_signal(bind, "i18n_clear_cache", on_signal, NULL);
	facade_bind_on_signal(bind, "app_load_prefs", on_signal, NULL);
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
