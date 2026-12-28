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
#include <sys/wait.h>
#include <sys/stat.h>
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
static char g_fac_paths[LIST_MAX][512];
static int  g_fac_count = 0;
static char g_logic_names[LIST_MAX][128];
static char g_logic_bps[LIST_MAX][128];
static char g_logic_facs[LIST_MAX][128];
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

/* Which extra REGISTER is in flight — on_surface_ready routes by this.
 * Both picker and editor can be open at once; "first non-main wins" is wrong. */
enum { REG_NONE = 0, REG_MAIN, REG_PICKER, REG_EDIT };
static int g_reg_pending = REG_NONE;

/* App Control sheet (trial): one row per registered app.
 * Cells are buttons; click opens the editor surface for that field. */
#define SHEET_ROWS 8
static char g_sheet_name[SHEET_ROWS][128];
static char g_sheet_bp[SHEET_ROWS][128];
static char g_sheet_fac[SHEET_ROWS][128];
static char g_sheet_style[SHEET_ROWS][256];
static char g_sheet_log[SHEET_ROWS][16];
static char g_sheet_ident[SHEET_ROWS][128];
static int  g_sheet_count = 0;
/* Rows are a sliding window over the registered apps: slot i shows app
 * g_sheet_off + i. SHEET_ROWS stays fixed — the app list is what moves. */
static int  g_sheet_off = 0;

/* Editor surface (third window, picker pattern). g_edit_row = -1 is the
 * pinned Default row (global face / style / log), not an app. */
static uint16_t g_edit_surface_id = 0;
static char g_edit_bp_registered = 0;
static int  g_edit_row = -1;
static char g_edit_field[16] = "";
static char g_edit_value[512] = "";
static char g_default_face[128] = "";

/* Per-app log exceptions from STATE_LOG (target already includes app:/face:). */
#define LOG_T_MAX 64
static char g_log_targets[LOG_T_MAX][128];
static int  g_log_levels[LOG_T_MAX];
static int  g_log_t_count = 0;

/* Style paths we set this session, keyed by identity. No STATE_STYLE query
 * exists — never invent a value we did not write. */
static char g_style_id[SHEET_ROWS][128];
static char g_style_path[SHEET_ROWS][512];

/* Defined later; picker open path needs them early. */
static char *read_file(const char *path);
static void status(facade_bind_t *b, const char *msg);
static void bp_path_for_app(char *out, size_t outcap,
                            const char *facade_home, const char *bp_file);
static int  log_apply(facade_bind_t *b, const char *target, const char *level_str);
static void refresh_logics(void);
static void refresh_log(void);
static void refresh_faces(void);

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
	g_reg_pending = REG_PICKER;
	int rc = facade_bind_register(bind, text);
	free(text);
	if (rc != 0) {
		g_reg_pending = REG_NONE;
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

/* --- App Control sheet + editor --- */

/* Face-default skin label for style combos (no override). Same sentinel
 * style as the log combo's "default" — not the generic "—" empty marker.
 * Must precede g_sheet_def_style_opts's static initializer. */
#define STYLE_DEFAULT "default"

/* Per-row combo option lists. Blueprints are scoped to the row's app
 * identity; styles to the row's face (styles table). Face combo is shared.
 * Leading "—" is the empty/unset choice so blank rows do not fake a value. */
static char g_sheet_bp_opts[SHEET_ROWS][2048];
static char g_sheet_style_opts[SHEET_ROWS][2048];
static char g_sheet_def_style_opts[2048] = STYLE_DEFAULT;
static char g_sheet_fac_opts[4096] = "—";
/* Control-pane log combo label. "default" clears the exception row
 * (same sentinel as Logs pane); keep legacy "follow global" accepted in log_apply. */
/* Leading "—" is the unassigned-row marker (no app). "default" = follow
 * global / clear exception — only meaningful on an assigned row. */
#define SHEET_LOG_OPTS "—,default,0,1,2,3,4,5"

/* Index of val in a comma-separated option list; 0 if absent. */
static int csv_index(const char *opts, const char *val) {
	if (!opts || !val || !*val || strcmp(val, "—") == 0) return 0;
	/* STYLE_DEFAULT is a real option at index 0 of style lists — let the
	 * scan find it. Only the generic empty marker short-circuits here. */
	int idx = 0;
	const char *p = opts;
	while (*p) {
		const char *c = strchr(p, ',');
		int len = c ? (int)(c - p) : (int)strlen(p);
		while (len > 0 && p[len - 1] == ' ') len--;
		if ((int)strlen(val) == len && strncmp(p, val, len) == 0)
			return idx;
		idx++;
		if (!c) break;
		p = c + 1;
	}
	return 0;
}

static void sheet_push_sel(const char *vname, const char *opts, const char *val) {
	char idx[16];
	snprintf(idx, sizeof(idx), "%d", csv_index(opts, val));
	facade_bind_send_var_string_to(bind, g_surface_id, vname, idx);
}

/* --- Style catalog (local sqlite3; Faces pane "Discover Styles") ---
 * Styles are organized by Face, not by GUI toolkit. A face is a package;
 * $FACADE_HOME/faces/<face>/styles/ is THE styles dir (shipped on install,
 * user-edited in place — no copy step). Discovery just registers
 * (face, name, path) in the `styles` table. style_prefs stays the
 * (face, app)→path binding — this table is only the catalog combo lists
 * read. sqlite3 CLI keeps us off the broker schema (admin apps are on-box). */

static void facade_home(char *out, size_t cap) {
	const char *mh = getenv("FACADE_HOME");
	if (mh && *mh) { snprintf(out, cap, "%s", mh); return; }
	const char *h = getenv("HOME");
	snprintf(out, cap, "%s/.facade", h ? h : "/tmp");
}

/* fork+execvp — no shell, no injection surface. */
static int run_exec(char *const argv[]) {
	pid_t pid = fork();
	if (pid < 0) return -1;
	if (pid == 0) {
		execvp(argv[0], argv);
		_exit(127);
	}
	int st;
	if (waitpid(pid, &st, 0) < 0) return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* SQL string literal; names/paths come from readdir and must not break out. */
static void sql_quote(char *out, size_t cap, const char *s) {
	size_t o = 0;
	if (cap < 3) { if (cap) out[0] = '\0'; return; }
	out[o++] = '\'';
	for (; *s && o + 3 < cap; s++) {
		if (*s == '\'') out[o++] = '\''; /* doubled */
		out[o++] = *s;
	}
	out[o++] = '\'';
	out[o] = '\0';
}

/* Skin extensions the catalog accepts (css / tcl / kv / qss dialects). */
static int style_name_ok(const char *n) {
	const char *dot = strrchr(n, '.');
	if (!dot) return 0;
	return strcmp(dot, ".css") == 0 || strcmp(dot, ".tcl") == 0 ||
	       strcmp(dot, ".face-kv") == 0 || strcmp(dot, ".qss") == 0;
}

static int styles_sql(const char *db, const char *sql) {
	char *args[] = { "sqlite3", (char *)db, (char *)sql, NULL };
	return run_exec(args);
}

/* Capture sqlite3 stdout (one column, newline-separated). Returns row count. */
static int styles_query(const char *db, const char *sql,
                        char out[][256], int max) {
	int pipefd[2];
	if (pipe(pipefd) != 0) return 0;
	pid_t pid = fork();
	if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return 0; }
	if (pid == 0) {
		close(pipefd[0]);
		dup2(pipefd[1], 1);
		close(pipefd[1]);
		char *args[] = { "sqlite3", (char *)db, (char *)sql, NULL };
		execvp(args[0], args);
		_exit(127);
	}
	close(pipefd[1]);
	char buf[8192];
	size_t n = 0;
	for (;;) {
		ssize_t r = read(pipefd[0], buf + n, sizeof(buf) - 1 - n);
		if (r <= 0) break;
		n += (size_t)r;
		if (n >= sizeof(buf) - 1) break;
	}
	close(pipefd[0]);
	waitpid(pid, NULL, 0);
	buf[n] = '\0';
	int rows = 0;
	for (char *p = buf; *p && rows < max; ) {
		char *nl = strchr(p, '\n');
		if (nl) *nl = '\0';
		if (*p) {
			snprintf(out[rows], sizeof(out[0]), "%s", p);
			rows++;
		}
		if (!nl) break;
		p = nl + 1;
	}
	return rows;
}

static void styles_ensure_table(const char *db) {
	styles_sql(db,
		"CREATE TABLE IF NOT EXISTS styles ("
		"  face_id TEXT NOT NULL,"
		"  name TEXT NOT NULL,"
		"  path TEXT NOT NULL,"
		"  PRIMARY KEY (face_id, name)"
		");");
}

/* Catalog every skin sitting in the face package's styles/ dir.
 * Full replace for that face so a removed skin drops out of the combo. */
static int styles_register_face(const char *db, const char *face_id) {
	char mh[512], dest[640];
	facade_home(mh, sizeof(mh));
	snprintf(dest, sizeof(dest), "%s/faces/%s/styles", mh, face_id);
	DIR *d = opendir(dest);
	if (!d) return 0;

	char fq[300];
	sql_quote(fq, sizeof(fq), face_id);
	char sql[16384];
	int pos = snprintf(sql, sizeof(sql),
		"BEGIN; DELETE FROM styles WHERE face_id=%s;", fq);
	int n = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && pos > 0 && pos < (int)sizeof(sql) - 400) {
		if (ent->d_name[0] == '.') continue;
		if (!style_name_ok(ent->d_name)) continue;
		char path[768], qn[300], qp[600];
		snprintf(path, sizeof(path), "%s/%s", dest, ent->d_name);
		sql_quote(qn, sizeof(qn), ent->d_name);
		sql_quote(qp, sizeof(qp), path);
		int w = snprintf(sql + pos, sizeof(sql) - pos,
			"INSERT OR REPLACE INTO styles(face_id,name,path) VALUES(%s,%s,%s);",
			fq, qn, qp);
		if (w < 0) break;
		pos += w;
		n++;
	}
	closedir(d);
	if (pos > 0 && pos < (int)sizeof(sql) - 8) {
		memcpy(sql + pos, "COMMIT;", 8); /* includes NUL */
		styles_sql(db, sql);
	}
	return n;
}

/* Stylesheet options for one face: "default" + styles table names + "Custom…".
 * Catalog lives at $FACADE_HOME/faces/<FACE>/styles/ — the package dir. */
#define STYLE_CUSTOM "Custom…"
static void sheet_build_style_opts(const char *face_id, char *buf, size_t cap) {
	/* Unassigned rows have no face — show the empty marker, never "default"
	 * (that label means "this face's built-in skin", which needs a face). */
	if (!face_id || !*face_id) {
		snprintf(buf, cap, "—");
		return;
	}
	int pos = snprintf(buf, cap, STYLE_DEFAULT);
	/* face_id is non-empty here (early return above). */
	char mh[512], db[600], qf[300], sql[512];
	char names[32][256];
	facade_home(mh, sizeof(mh));
	snprintf(db, sizeof(db), "%s/db/facade.db", mh);
	sql_quote(qf, sizeof(qf), face_id);
	snprintf(sql, sizeof(sql),
	         "SELECT name FROM styles WHERE face_id=%s ORDER BY name;", qf);
	int n = styles_query(db, sql, names, 32);
	for (int i = 0; i < n && pos > 0 && pos < (int)cap - 1; i++) {
		int w = snprintf(buf + pos, cap - pos, ",%s", names[i]);
		if (w > 0 && pos + w < (int)cap) pos += w;
	}
	if (pos > 0 && pos < (int)cap - 1) {
		int w = snprintf(buf + pos, cap - pos, ",%s", STYLE_CUSTOM);
		if (w > 0 && pos + w < (int)cap) pos += w;
	}
}

/* Blueprint names registered to this row's app identity only. */
static void sheet_build_bp_opts(const char *ident, char *buf, size_t cap) {
	int pos = snprintf(buf, cap, "—");
	for (int i = 0; i < g_bp_count && pos > 0 && pos < (int)cap - 1; i++) {
		if (!ident[0] || strcmp(g_bp_ids[i], ident) != 0) continue;
		int seen = 0;
		for (int j = 0; j < i; j++)
			if (strcmp(g_bp_ids[j], g_bp_ids[i]) == 0 &&
			    strcmp(g_bp_names[j], g_bp_names[i]) == 0) { seen = 1; break; }
		if (seen) continue;
		int w = snprintf(buf + pos, cap - pos, ",%s", g_bp_names[i]);
		if (w > 0 && pos + w < (int)cap) pos += w;
	}
}

static void sheet_build_fac_opts(void) {
	char buf[4096];
	int pos = 0;
	int w = snprintf(buf, sizeof(buf), "—");
	if (w > 0) pos = w;
	for (int i = 0; i < g_fac_count; i++) {
		w = snprintf(buf + pos, sizeof(buf) - pos, ",%s", g_fac_ids[i]);
		if (w > 0 && pos + w < (int)sizeof(buf)) pos += w;
	}
	snprintf(g_sheet_fac_opts, sizeof(g_sheet_fac_opts), "%s", buf);
}

/* Build every option list, push options first, then selected indices.
 * Options must land before selected — veneer drops out-of-range SELECTED. */
static void sheet_push_opts(void) {
	if (!bind || !g_surface_id) return;
	sheet_build_fac_opts();
	/* sheet_fac_opts / def_style_opts / sheet_log_opts serve the Default
	 * row only — the app rows own per-row lists so a blank slot can be
	 * pushed empty. */
	facade_bind_send_var_string_to(bind, g_surface_id, "sheet_fac_opts", g_sheet_fac_opts);
	sheet_build_style_opts(g_default_face, g_sheet_def_style_opts, sizeof(g_sheet_def_style_opts));
	facade_bind_send_var_string_to(bind, g_surface_id, "def_style_opts", g_sheet_def_style_opts);
	for (int i = 0; i < SHEET_ROWS; i++) {
		char vn[32];
		if (i >= g_sheet_count) {
			/* Unused slot: no items at all. A dropdown offering "—" and
			 * every face/log level on a blank row is noise the user has
			 * to dismiss — an empty combo is simply inert. */
			snprintf(vn, sizeof(vn), "sh%d_bp_opts", i);
			facade_bind_send_var_string_to(bind, g_surface_id, vn, "");
			snprintf(vn, sizeof(vn), "sh%d_fac_opts", i);
			facade_bind_send_var_string_to(bind, g_surface_id, vn, "");
			snprintf(vn, sizeof(vn), "sh%d_style_opts", i);
			facade_bind_send_var_string_to(bind, g_surface_id, vn, "");
			snprintf(vn, sizeof(vn), "sh%d_log_opts", i);
			facade_bind_send_var_string_to(bind, g_surface_id, vn, "");
			continue;
		}
		const char *ident = g_sheet_ident[i][0] ? g_sheet_ident[i] : g_sheet_name[i];
		sheet_build_bp_opts(ident, g_sheet_bp_opts[i], sizeof(g_sheet_bp_opts[i]));
		snprintf(vn, sizeof(vn), "sh%d_bp_opts", i);
		facade_bind_send_var_string_to(bind, g_surface_id, vn, g_sheet_bp_opts[i]);
		sheet_build_style_opts(g_sheet_fac[i], g_sheet_style_opts[i],
		                      sizeof(g_sheet_style_opts[i]));
		snprintf(vn, sizeof(vn), "sh%d_style_opts", i);
		facade_bind_send_var_string_to(bind, g_surface_id, vn, g_sheet_style_opts[i]);
		snprintf(vn, sizeof(vn), "sh%d_fac_opts", i);
		facade_bind_send_var_string_to(bind, g_surface_id, vn, g_sheet_fac_opts);
		snprintf(vn, sizeof(vn), "sh%d_log_opts", i);
		facade_bind_send_var_string_to(bind, g_surface_id, vn, SHEET_LOG_OPTS);
	}
}

static void sheet_push_row(int i) {
	if (!bind || !g_surface_id || i < 0 || i >= SHEET_ROWS) return;
	char vn[32];
	int have = (i < g_sheet_count);
	/* Empty slots show a blank name, not "—" — a dash reads as an app
	 * literally named "—". Spaces keep the row height so the grid does
	 * not collapse as slots empty out. */
	snprintf(vn, sizeof(vn), "sh%d_name", i);
	facade_bind_send_var_string_to(bind, g_surface_id, vn,
	                               have ? g_sheet_name[i] : "   ");
	/* Empty slots grey out — one bool per row, bound to all five widgets.
	 * The binding is the muted prop, so the var carries *is-muted*, not
	 * "used": muted = empty. (Polarity here was inverted once already —
	 * pushing `have` greyed the live rows.) */
	snprintf(vn, sizeof(vn), "sh%d_muted", i);
	facade_bind_send_var_bool_to(bind, g_surface_id, vn, !have);
	/* Unused slot: its combos hold no items (see sheet_push_opts), so
	 * there is no selection to send. Keeps the row inert and blank. */
	if (!have) return;

	snprintf(vn, sizeof(vn), "sh%d_bp_sel", i);
	sheet_push_sel(vn, g_sheet_bp_opts[i], g_sheet_bp[i]);
	{
		char idx[16];
		snprintf(idx, sizeof(idx), "%d", csv_index(g_sheet_fac_opts, g_sheet_fac[i]));
		snprintf(vn, sizeof(vn), "sh%d_fac_sel", i);
		facade_bind_send_var_string_to(bind, g_surface_id, vn, idx);
	}
	snprintf(vn, sizeof(vn), "sh%d_style_sel", i);
	{
		const char *base = g_sheet_style[i];
		const char *slash = strrchr(base, '/');
		if (slash && slash[1]) base = slash + 1;
		sheet_push_sel(vn, g_sheet_style_opts[i], base);
	}
	snprintf(vn, sizeof(vn), "sh%d_log_sel", i);
	/* Assigned row with no exception reads as "default". */
	sheet_push_sel(vn, SHEET_LOG_OPTS,
	               strcmp(g_sheet_log[i], "—") == 0 ? "default"
	                                                 : g_sheet_log[i]);
}

/* Identity used by CMD_SET_LOG / CMD_SET_STYLE: basename=hash when known. */
static const char *sheet_ident_for(const char *logic_name) {
	if (!logic_name || !*logic_name) return "";
	for (int i = 0; i < g_app_count; i++) {
		size_t n = strlen(logic_name);
		if (strncmp(g_app_ids[i], logic_name, n) == 0 && g_app_ids[i][n] == '=')
			return g_app_ids[i];
		if (strcmp(g_app_ids[i], logic_name) == 0)
			return g_app_ids[i];
	}
	return logic_name;
}

static void sheet_fill_log(int i) {
	snprintf(g_sheet_log[i], sizeof(g_sheet_log[i]), "—");
	if (i >= g_sheet_count) return;
	const char *ident = g_sheet_ident[i];
	const char *name = g_sheet_name[i];
	for (int t = 0; t < g_log_t_count; t++) {
		const char *tgt = g_log_targets[t];
		if (strncmp(tgt, "app:", 4) != 0) continue;
		const char *app = tgt + 4;
		if ((ident[0] && strcmp(app, ident) == 0) ||
		    (name[0] && strcmp(app, name) == 0)) {
			snprintf(g_sheet_log[i], sizeof(g_sheet_log[i]), "%d", g_log_levels[t]);
			return;
		}
	}
}

static const char *sheet_style_for(const char *ident) {
	/* ident "*" is the pinned Default row (global style for the default face). */
	if (!ident || !*ident) return STYLE_DEFAULT;
	for (int t = 0; t < SHEET_ROWS; t++) {
		if (g_style_id[t][0] && strcmp(g_style_id[t], ident) == 0)
			return g_style_path[t];
	}
	return STYLE_DEFAULT;
}

static void sheet_style_set(const char *ident, const char *path) {
	if (!ident || !*ident) return;
	for (int t = 0; t < SHEET_ROWS; t++) {
		if (g_style_id[t][0] && strcmp(g_style_id[t], ident) == 0) {
			snprintf(g_style_path[t], sizeof(g_style_path[0]), "%s", path);
			return;
		}
	}
	for (int t = 0; t < SHEET_ROWS; t++) {
		if (g_style_id[t][0]) continue;
		snprintf(g_style_id[t], sizeof(g_style_id[0]), "%s", ident);
		snprintf(g_style_path[t], sizeof(g_style_path[0]), "%s", path);
		return;
	}
}

static void sheet_push_default(void) {
	if (!bind || !g_surface_id) return;
	{
		char idx[16];
		snprintf(idx, sizeof(idx), "%d",
		         csv_index(g_sheet_fac_opts, g_default_face[0] ? g_default_face : "—"));
		facade_bind_send_var_string_to(bind, g_surface_id, "def_fac_sel", idx);
	}
	{
		const char *st = sheet_style_for("*");
		const char *base = st;
		const char *slash = strrchr(st, '/');
		if (slash && slash[1]) base = slash + 1;
		sheet_push_sel("def_style_sel", g_sheet_def_style_opts, base);
	}
	/* "*" = global style for the default face (set_style with empty identity). */
	const char *lv = "default"; /* no global exception */
	for (int t = 0; t < g_log_t_count; t++) {
		if (strcmp(g_log_targets[t], "global") == 0) {
			static char buf[8];
			snprintf(buf, sizeof(buf), "%d", g_log_levels[t]);
			lv = buf;
			break;
		}
	}
	sheet_push_sel("def_log_sel", SHEET_LOG_OPTS, lv);
}

/* Re-push every selected index. Option lists can be rebuilt after the
 * values they index (blueprints arrive after logics) — never leave stale. */
static void sheet_push_all(void) {
	if (!bind || !g_surface_id) return;
	sheet_push_default();
	for (int i = 0; i < SHEET_ROWS; i++)
		sheet_push_row(i);
}

static int sheet_max_off(void) {
	return g_logic_count > SHEET_ROWS ? g_logic_count - SHEET_ROWS : 0;
}

/* Fill the SHEET_ROWS slots from g_logic_* starting at g_sheet_off.
 * Slots past the end of the list stay empty (g_sheet_count < SHEET_ROWS). */
static void sheet_fill_window(void) {
	int n = g_logic_count - g_sheet_off;
	if (n > SHEET_ROWS) n = SHEET_ROWS;
	if (n < 0) n = 0;
	g_sheet_count = n;
	for (int i = 0; i < n; i++) {
		int src = g_sheet_off + i;
		snprintf(g_sheet_name[i], sizeof(g_sheet_name[i]), "%s", g_logic_names[src]);
		snprintf(g_sheet_bp[i], sizeof(g_sheet_bp[i]), "%s", g_logic_bps[src]);
		snprintf(g_sheet_fac[i], sizeof(g_sheet_fac[i]), "%s", g_logic_facs[src]);
		snprintf(g_sheet_ident[i], sizeof(g_sheet_ident[i]), "%s",
		         sheet_ident_for(g_logic_names[src]));
		/* Placeholder bp means the store never got a real name — pick the
		 * first blueprint registered to this identity so the combo isn't
		 * stuck on "—".  Persist it so the next STATE_LOGICS agrees. */
		if (strcmp(g_sheet_bp[i], "—") == 0) {
			for (int j = 0; j < g_bp_count; j++) {
				if (strcmp(g_bp_ids[j], g_sheet_ident[i]) != 0) continue;
				snprintf(g_sheet_bp[i], sizeof(g_sheet_bp[i]), "%s", g_bp_names[j]);
				if (bind && g_sheet_name[i][0])
					facade_bind_cmd_register_logic(bind, g_sheet_name[i],
					                              g_sheet_bp[i], g_sheet_fac[i], 0);
				break;
			}
		}
		{
			char key[288];
			snprintf(key, sizeof(key), "%s|%s", g_sheet_fac[i], g_sheet_ident[i]);
			snprintf(g_sheet_style[i], sizeof(g_sheet_style[i]), "%s",
			         sheet_style_for(key));
		}
		sheet_fill_log(i);
	}
}

/* Status reports the window, not just a count — the rows are a viewport. */
static void sheet_push_status(void) {
	if (!bind || !g_surface_id) return;
	char msg[128];
	if (g_logic_count == 0)
		snprintf(msg, sizeof(msg), "no registered apps");
	else
		snprintf(msg, sizeof(msg), "showing %d–%d of %d app%s",
		         g_sheet_off + 1, g_sheet_off + g_sheet_count,
		         g_logic_count, g_logic_count == 1 ? "" : "s");
	facade_bind_send_var_string_to(bind, g_surface_id, "sheet_status", msg);
}

/* Slider thumb: window offset and how far it can still travel. Both as
 * strings — the sheet vars are strings and the slider bindings default("0")
 * so they arrive as string bindings. */
static void sheet_push_off(void) {
	if (!bind || !g_surface_id) return;
	char buf[16];
	snprintf(buf, sizeof(buf), "%d", g_sheet_off);
	facade_bind_send_var_string_to(bind, g_surface_id, "sheet_off", buf);
	snprintf(buf, sizeof(buf), "%d", sheet_max_off());
	facade_bind_send_var_string_to(bind, g_surface_id, "sheet_max", buf);
}

/* Rebuild the visible slots and push everything they show. Order matters:
 * option lists are built from the window's rows, and options must land
 * before the selected indices that index them (veneer drops out-of-range
 * SELECTED). */
static void sheet_rewindow(void) {
	if (!bind || !g_surface_id) return;
	sheet_fill_window();
	sheet_push_opts();
	sheet_push_all();
	sheet_push_status();
	sheet_push_off();
}

/* Scroll the fixed rows over the app list. Explicit only — the window
 * never moves on its own. Refused while an editor is open: a slot maps to
 * g_sheet_off + slot, so shifting under a live edit would apply it to the
 * wrong app. */
static void sheet_shift(int delta) {
	if (g_edit_surface_id) return;
	int off = g_sheet_off + delta;
	if (off < 0) off = 0;
	if (off > sheet_max_off()) off = sheet_max_off();
	if (off == g_sheet_off) return;
	g_sheet_off = off;
	sheet_rewindow();
}

static void sheet_refresh(void) {
	/* Keep the window on-screen when the app list shrinks. */
	int max_off = sheet_max_off();
	if (g_sheet_off > max_off) g_sheet_off = max_off;
	sheet_rewindow();
}

static void edit_push_state(void) {
	if (!g_edit_surface_id || !bind) return;
	int is_def = (g_edit_row < 0);
	const char *name = is_def ? "Default" : g_sheet_name[g_edit_row];
	const char *field = g_edit_field;
	char title[160], heading[160], hint[256];
	snprintf(title, sizeof(title), "%s — %s", name, field);
	snprintf(heading, sizeof(heading), "Edit %s for %s", field, name);
	if (is_def)
		snprintf(hint, sizeof(hint),
		         "Global default. Log is the baseline for every app; style is for the default face.");
	else if (strcmp(field, "log") == 0)
		snprintf(hint, sizeof(hint),
		         "0-5 or default. default deletes the exception.");
	else if (strcmp(field, "style") == 0)
		snprintf(hint, sizeof(hint),
		         "Stylesheet path for face + app. Empty is not saved.");
	else if (strcmp(field, "name") == 0)
		snprintf(hint, sizeof(hint),
		         "Rename = remove + re-register the logic binding.");
	else if (strcmp(field, "bp") == 0)
		snprintf(hint, sizeof(hint),
		         "Blueprint name for this logic registration.");
	else
		snprintf(hint, sizeof(hint),
		         "Face that renders this app.");
	facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_title", title);
	facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_heading", heading);
	facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_hint", hint);
	facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_value", g_edit_value);
	facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_status", "Ready");
}

static int edit_ensure_surface(void) {
	if (g_edit_surface_id) return 0;
	const char *mh = getenv("FACADE_HOME");
	char path[512], *text;
	if (!mh || !*mh) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		mh = buf;
	}
	bp_path_for_app(path, sizeof(path), mh, "groucho-app-edit.face");
	text = read_file(path);
	if (!text) {
		log_error("groucho: edit blueprint missing: %s", path);
		return -1;
	}
	g_reg_pending = REG_EDIT;
	int rc = facade_bind_register(bind, text);
	free(text);
	if (rc != 0) {
		log_error("groucho: edit REGISTER failed: %s", facade_bind_error_string(rc));
		g_reg_pending = REG_NONE;
		return -1;
	}
	g_edit_bp_registered = 1;
	log_info("groucho: edit surface registered");
	return 0;
}

static void sheet_open_editor(int row, const char *field) {
	/* row < 0 = pinned Default row (global face / style / log). */
	if (row >= SHEET_ROWS || (row >= 0 && row >= g_sheet_count)) {
		status(bind, "empty row");
		return;
	}
	g_edit_row = row;
	snprintf(g_edit_field, sizeof(g_edit_field), "%s", field);
	if (row < 0) {
		if (strcmp(field, "style") == 0) {
			const char *st = sheet_style_for("*");
			snprintf(g_edit_value, sizeof(g_edit_value), "%s",
			         strcmp(st, STYLE_DEFAULT) == 0 ? "" : st);
		} else if (strcmp(field, "log") == 0) {
			snprintf(g_edit_value, sizeof(g_edit_value), "%s", "2");
			for (int t = 0; t < g_log_t_count; t++) {
				if (strcmp(g_log_targets[t], "global") == 0) {
					snprintf(g_edit_value, sizeof(g_edit_value), "%d",
					         g_log_levels[t]);
					break;
				}
			}
		} else {
			snprintf(g_edit_value, sizeof(g_edit_value), "%s", g_default_face);
		}
	} else if (strcmp(field, "style") == 0)
		snprintf(g_edit_value, sizeof(g_edit_value), "%s",
		         strcmp(g_sheet_style[row], STYLE_DEFAULT) == 0 ? "" : g_sheet_style[row]);
	else if (strcmp(field, "log") == 0)
		snprintf(g_edit_value, sizeof(g_edit_value), "%s",
		         strcmp(g_sheet_log[row], "—") == 0 ? "default" : g_sheet_log[row]);
	else if (strcmp(field, "name") == 0)
		snprintf(g_edit_value, sizeof(g_edit_value), "%s", g_sheet_name[row]);
	else if (strcmp(field, "bp") == 0)
		snprintf(g_edit_value, sizeof(g_edit_value), "%s", g_sheet_bp[row]);
	else
		snprintf(g_edit_value, sizeof(g_edit_value), "%s", g_sheet_fac[row]);
	if (edit_ensure_surface() != 0) {
		status(bind, "editor failed to open");
		return;
	}
	if (g_edit_surface_id)
		edit_push_state();
	status(bind, "editor open");
}

static int sheet_parse_sig(const char *name, int *row, char *field, size_t fieldcap) {
	if (strncmp(name, "sh", 2) != 0) return -1;
	const char *p = name + 2;
	if (*p < '0' || *p > '9') return -1;
	int r = 0;
	while (*p >= '0' && *p <= '9') { r = r * 10 + (*p - '0'); p++; }
	if (*p != '_' || r < 0 || r >= SHEET_ROWS) return -1;
	snprintf(field, fieldcap, "%s", p + 1);
	*row = r;
	return 0;
}

/* Nth item of a comma-separated option list. Returns 0 on success. */
static int csv_nth(const char *opts, int idx, char *out, size_t cap) {
	if (!opts || idx < 0) return -1;
	const char *p = opts;
	int n = 0;
	while (*p) {
		const char *c = strchr(p, ',');
		int len = c ? (int)(c - p) : (int)strlen(p);
		while (len > 0 && p[len - 1] == ' ') len--;
		if (n == idx) {
			if ((size_t)len >= cap) len = (int)cap - 1;
			memcpy(out, p, len);
			out[len] = '\0';
			return 0;
		}
		n++;
		if (!c) break;
		p = c + 1;
	}
	return -1;
}

/* Combo onchange payload is the option index as a decimal string.
 * Apply immediately. Face changes also reload the style option list. */
static void sheet_apply(facade_bind_t *b, int row, const char *field,
                        const char *idx_str) {
	int idx = idx_str ? atoi(idx_str) : 0;
	char val[512];
	int is_def = (row < 0);
	if (!is_def && (row >= SHEET_ROWS || row >= g_sheet_count)) return;

	if (strcmp(field, "log") == 0) {
		if (csv_nth(SHEET_LOG_OPTS, idx, val, sizeof(val)) != 0)
			return;
		if (strcmp(val, "—") == 0) {
			status(b, "select a log level");
			if (is_def) sheet_push_default(); else sheet_push_row(row);
			return;
		}
		if (is_def) {
			if (log_apply(b, "", val) == 0) {
				char m[160];
				snprintf(m, sizeof(m), "Default log → %s", val);
				status(b, m);
			}
		} else {
			const char *ident = g_sheet_ident[row][0] ? g_sheet_ident[row]
			                                          : g_sheet_name[row];
			char target[160];
			snprintf(target, sizeof(target), "app:%s", ident);
			if (log_apply(b, target, val) == 0) {
				snprintf(g_sheet_log[row], sizeof(g_sheet_log[row]), "%s", val);
				char m[192];
				snprintf(m, sizeof(m), "%s log → %s", g_sheet_name[row], val);
				status(b, m);
			}
		}
	} else if (strcmp(field, "fac") == 0) {
		if (csv_nth(g_sheet_fac_opts, idx, val, sizeof(val)) != 0) return;
		if (strcmp(val, "—") == 0) {
			status(b, "select a face");
			if (is_def) sheet_push_default(); else sheet_push_row(row);
			return;
		}
		if (is_def) {
			if (facade_bind_cmd_set_default_face(bind, val) != 0) {
				status(b, "CMD_SET_DEFAULT_FACE failed");
				return;
			}
			snprintf(g_default_face, sizeof(g_default_face), "%s", val);
			status(b, "default face set");
		} else {
			facade_bind_cmd_register_logic(bind, g_sheet_name[row],
			                              g_sheet_bp[row], val, 0);
			snprintf(g_sheet_fac[row], sizeof(g_sheet_fac[row]), "%s", val);
			char m[192];
			snprintf(m, sizeof(m), "%s face → %s", g_sheet_name[row], val);
			status(b, m);
		}
		/* Style keys are (face, app) — reload possible styles after a face change. */
		sheet_push_opts();
		refresh_faces();
		refresh_logics();
	} else if (strcmp(field, "bp") == 0) {
		if (is_def) return;
		if (csv_nth(g_sheet_bp_opts[row], idx, val, sizeof(val)) != 0) return;
		if (strcmp(val, "—") == 0) {
			status(b, "select a blueprint");
			sheet_push_row(row);
			return;
		}
		facade_bind_cmd_register_logic(bind, g_sheet_name[row], val,
		                              g_sheet_fac[row], 0);
		snprintf(g_sheet_bp[row], sizeof(g_sheet_bp[row]), "%s", val);
		char m[192];
		snprintf(m, sizeof(m), "%s blueprint → %s", g_sheet_name[row], val);
		status(b, m);
		refresh_logics();
	} else if (strcmp(field, "style") == 0) {
		if (csv_nth(is_def ? g_sheet_def_style_opts : g_sheet_style_opts[row],
		            idx, val, sizeof(val)) != 0)
			return;
		if (strcmp(val, STYLE_CUSTOM) == 0) {
			sheet_open_editor(row, "style");
			return;
		}
		if (strcmp(val, STYLE_DEFAULT) == 0) {
			status(b, "style clear not wired — pick a path or Custom…");
			sheet_push_opts();
			if (is_def) sheet_push_default(); else sheet_push_row(row);
			return;
		}
		/* Options carry basenames from the face package's styles/ dir; Custom… is a full path. */
		char path[512];
		if (strchr(val, '/'))
			snprintf(path, sizeof(path), "%s", val);
		else {
			const char *fac = is_def ? g_default_face : g_sheet_fac[row];
			char mh[512];
			facade_home(mh, sizeof(mh));
			snprintf(path, sizeof(path), "%s/faces/%s/styles/%s", mh, fac, val);
		}
		const char *fac = is_def ? g_default_face : g_sheet_fac[row];
		const char *ident = is_def ? "" :
			(g_sheet_ident[row][0] ? g_sheet_ident[row] : g_sheet_name[row]);
		if (facade_bind_cmd_set_style(bind, fac, ident, path) != 0) {
			status(b, "CMD_SET_STYLE failed");
			return;
		}
		{
			char key[288];
			if (is_def)
				snprintf(key, sizeof(key), "*");
			else
				snprintf(key, sizeof(key), "%s|%s", fac, ident);
			sheet_style_set(key, path);
		}
		char m[320];
		snprintf(m, sizeof(m), "%s style → %s", is_def ? "Default" : g_sheet_name[row], val);
		status(b, m);
	} else {
		return;
	}
	sheet_push_default();
	for (int i = 0; i < SHEET_ROWS; i++)
		sheet_push_row(i);
}

static void edit_apply(facade_bind_t *b) {
	if (!*g_edit_field) {
		status(b, "nothing to apply");
		return;
	}
	const char *val = g_edit_value;
	if (!*val && strcmp(g_edit_field, "style") != 0) {
		status(b, "enter a value first");
		return;
	}
	if (g_edit_row < 0) {
		/* Pinned Default row: global face / style / log. */
		if (strcmp(g_edit_field, "log") == 0) {
			if (log_apply(b, "", val) != 0) return;
		} else if (strcmp(g_edit_field, "fac") == 0) {
			if (facade_bind_cmd_set_default_face(bind, val) != 0) {
				status(b, "CMD_SET_DEFAULT_FACE failed");
				return;
			}
			snprintf(g_default_face, sizeof(g_default_face), "%s", val);
		} else if (strcmp(g_edit_field, "style") == 0) {
			if (!*val) {
				status(b, "style path required (clear not wired)");
				return;
			}
			if (facade_bind_cmd_set_style(bind, g_default_face, "", val) != 0) {
				status(b, "CMD_SET_STYLE failed");
				return;
			}
			sheet_style_set("*", val);
		} else {
			status(b, "Default row edits face, style, or log only");
			return;
		}
		char dmsg[640];
		snprintf(dmsg, sizeof(dmsg), "Default %s → %s", g_edit_field, val);
		status(b, dmsg);
		if (g_edit_surface_id)
			facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_status", dmsg);
		refresh_faces();
		refresh_log();
		sheet_refresh();
		return;
	}
	const char *name = g_sheet_name[g_edit_row];
	const char *ident = g_sheet_ident[g_edit_row][0] ? g_sheet_ident[g_edit_row] : name;
	if (strcmp(g_edit_field, "log") == 0) {
		char target[160];
		snprintf(target, sizeof(target), "app:%s", ident);
		if (log_apply(b, target, val) != 0) return;
	} else if (strcmp(g_edit_field, "style") == 0) {
		if (!*val) {
			status(b, "style path required (clear not wired)");
			return;
		}
		if (facade_bind_cmd_set_style(bind, g_sheet_fac[g_edit_row], ident, val) != 0) {
			status(b, "CMD_SET_STYLE failed");
			return;
		}
		{
			char key[288];
			snprintf(key, sizeof(key), "%s|%s", g_sheet_fac[g_edit_row], ident);
			sheet_style_set(key, val);
		}
	} else if (strcmp(g_edit_field, "name") == 0) {
		if (strcmp(val, name) == 0) {
			status(b, "name unchanged");
			return;
		}
		facade_bind_cmd_remove_logic(bind, name);
		facade_bind_cmd_register_logic(bind, val, g_sheet_bp[g_edit_row],
		                              g_sheet_fac[g_edit_row], 0);
	} else if (strcmp(g_edit_field, "bp") == 0) {
		facade_bind_cmd_register_logic(bind, name, val, g_sheet_fac[g_edit_row], 0);
	} else if (strcmp(g_edit_field, "fac") == 0) {
		facade_bind_cmd_register_logic(bind, name, g_sheet_bp[g_edit_row], val, 0);
	} else {
		status(b, "unknown field");
		return;
	}
	char msg[640];
	snprintf(msg, sizeof(msg), "%s %s → %s", name, g_edit_field, val);
	status(b, msg);
	if (g_edit_surface_id)
		facade_bind_send_var_string_to(bind, g_edit_surface_id, "edit_status", msg);
	refresh_logics();
	refresh_log();
	sheet_refresh();
}

static void edit_close(facade_bind_t *b) {
	if (g_edit_surface_id) {
		facade_bind_close_surface(b, g_edit_surface_id);
		g_edit_surface_id = 0;
		g_edit_bp_registered = 0;
	}
	g_edit_row = -1;
}

/* Log policy (CMD_SET_LOG / CMD_STATE_LOG). target = "" | "app:<id>" | "face:<type>".
 * Face/app rows are exceptions to the global default; "default" clears them. */
static char g_log_global_level[8] = "2";
static char g_log_face_level[16] = "default";
static char g_log_app_level[16] = "default";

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
	sheet_push_opts();
	sheet_push_all();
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
		int is_def = payload[off];
		off += 1;
		int w = snprintf(options + pos, sizeof(options) - pos, "%s,", id);
		if (w > 0 && pos + w < (int)sizeof(options)) pos += w;
		if (g_fac_count < LIST_MAX) {
			snprintf(g_fac_ids[g_fac_count], sizeof(g_fac_ids[0]), "%s", id);
			snprintf(g_fac_paths[g_fac_count], sizeof(g_fac_paths[0]), "%s", path);
			g_fac_count++;
		}
		if (is_def && id[0])
			snprintf(g_default_face, sizeof(g_default_face), "%s", id);
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "fac_list", options);
	sheet_push_opts();
	sheet_push_all();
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
		                 "%s%s=%s (%s, %s)", spos > 0 ? "\n" : "",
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
	/* Absent face/app rows mean "default" — reset before the scan. */
	snprintf(g_log_face_level, sizeof(g_log_face_level), "default");
	snprintf(g_log_app_level, sizeof(g_log_app_level), "default");
	g_log_t_count = 0;

	for (uint16_t i = 0; i < count && off < len; i++) {
		char target[128];
		if (read_wire_str(payload, len, &off, target, sizeof(target)) < 0) break;
		if (off + 4 > len) break;
		int level = payload[off];
		int roll  = payload[off + 1];
		int keep  = (int)payload[off + 2] | ((int)payload[off + 3] << 8);
		off += 4;

		if (g_log_t_count < LOG_T_MAX) {
			snprintf(g_log_targets[g_log_t_count], sizeof(g_log_targets[0]), "%s", target);
			g_log_levels[g_log_t_count] = level;
			g_log_t_count++;
		}

		char lv[8];
		snprintf(lv, sizeof(lv), "%d", level);
		if (strcmp(target, "global") == 0)
			snprintf(g_log_global_level, sizeof(g_log_global_level), "%d", level);
		else if (strncmp(target, "face:", 5) == 0)
			snprintf(g_log_face_level, sizeof(g_log_face_level), "%d", level);
		else if (strncmp(target, "app:", 4) == 0)
			snprintf(g_log_app_level, sizeof(g_log_app_level), "%d", level);

		int w = snprintf(status + spos, sizeof(status) - spos,
		                 "%s%s%s=%d (%s, %dd)", spos > 0 ? "\n" : "",
		                 strcmp(target, "global") == 0 ? "" : "!",
		                 target, level, roll ? "daily" : "off", keep);
		if (w > 0 && spos + w < (int)sizeof(status)) spos += w;
	}

	if (g_surface_id && bind) {
		facade_bind_send_var_string_to(bind, g_surface_id, "log_status",
		                               status[0] ? status : "log policy: (empty)");
	}
	log_info("groucho: STATE_LOG %s", status);
	sheet_refresh();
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
			snprintf(g_logic_bps[g_logic_count], sizeof(g_logic_bps[0]), "%s", bp);
			snprintf(g_logic_facs[g_logic_count], sizeof(g_logic_facs[0]), "%s", fac);
			g_logic_count++;
		}
	}
	if (pos > 0) options[--pos] = '\0';
	if (g_surface_id && bind) facade_bind_send_var_string_to(bind, g_surface_id, "logic_select", options);
	sheet_refresh();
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
		         "%s/.facade/i18n/{lang}.i18n\n%s/.facade/apps/%s/i18n/{lang}.i18n\n%s/.facade/my_very_own.i18n",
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

/* level "default" / "follow global" / "inherit" = 0xFF (clear the exception row). */
static int log_apply(facade_bind_t *b, const char *target, const char *level_str) {
	int lv;
	if (strcmp(level_str, "inherit") == 0 || strcmp(level_str, "follow global") == 0 ||
	    strcmp(level_str, "default") == 0)
		lv = 0xFF;
	else {
		lv = atoi(level_str);
		if (lv < 0 || lv > 5) { status(b, "level must be 0-5 or default"); return -1; }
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
	/* Face parser rejects commas in default(); options are pushed here.
	 * Global has no "default" — that is only a clear-exception action. */
	facade_bind_send_var_string_to(bind, g_surface_id, "log_level_opts",
	                               "0,1,2,3,4,5");
	facade_bind_send_var_string_to(bind, g_surface_id, "log_level_exc_opts",
	                               "default,0,1,2,3,4,5");
	/* Control-pane log combo uses "default" as the clear label. */
	facade_bind_send_var_string_to(bind, g_surface_id, "sheet_log_opts",
	                               SHEET_LOG_OPTS);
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
	if (!g_surface_id) {
		g_surface_id = surface_id;
		g_reg_pending = REG_MAIN;
		log_info("groucho: surface %u ready", surface_id);
		push_settings();
		refresh_all();
		return;
	}
	/* Extra surfaces: route by the REGISTER that was in flight. Picker and
	 * editor can both be open — never assume "first non-main is the picker". */
	if (g_reg_pending == REG_EDIT) {
		g_edit_surface_id = surface_id;
		log_info("groucho: edit surface %u ready", surface_id);
		edit_push_state();
	} else {
		g_picker_surface_id = surface_id;
		log_info("groucho: picker surface %u ready", surface_id);
		picker_push_state();
	}
	g_reg_pending = REG_NONE;
}

/* --- Var handler (face → Logic) ---
 * Slider has no onchange in the spec, so a drag reaches us as a var
 * write-back on the value binding (veneer's on_scale_changed). */
static void on_sheet_off_var(facade_bind_t *b, uint16_t surface_id,
                             const char *name, uint8_t type,
                             const void *val, uint16_t val_len, void *ud) {
	(void)b; (void)name; (void)ud;
	if (surface_id != g_surface_id) return;
	/* Same gate as sheet_shift: a slot maps to off+slot, so moving the
	 * window under an open Custom… editor would edit the wrong app. */
	if (g_edit_surface_id) return;
	double d = 0;
	if (type == TAG_STRING && val) {
		d = atof((const char *)val);
	} else if (type == TAG_INT && val && val_len >= 4) {
		int32_t i32;
		memcpy(&i32, val, 4);
		d = i32;
	} else if (type == TAG_FLOAT && val && val_len >= 8) {
		memcpy(&d, val, 8);
	} else {
		return;
	}
	/* hint("discrete") snaps the thumb to whole rows; round, don't truncate. */
	int off = (int)(d < 0 ? d - 0.5 : d + 0.5);
	if (off < 0) off = 0;
	int max_off = sheet_max_off();
	if (off > max_off) off = max_off;
	if (off == g_sheet_off) return;
	g_sheet_off = off;
	sheet_rewindow();
}

/* --- Signal handler --- */

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
	(void)surface_id; (void)type; (void)ud;

	/* --- App Control sheet: combos apply on change (payload = option index) --- */
	{
		const char *idx = (val && type == TAG_STRING) ? (const char *)val : "0";
		if (strcmp(name, "def_fac") == 0) { sheet_apply(b, -1, "fac", idx); return; }
		if (strcmp(name, "def_style") == 0) { sheet_apply(b, -1, "style", idx); return; }
		if (strcmp(name, "def_log") == 0) { sheet_apply(b, -1, "log", idx); return; }
		int row = -1;
		char field[16];
		if (sheet_parse_sig(name, &row, field, sizeof(field)) == 0) {
			sheet_apply(b, row, field, idx);
			return;
		}
	}
	if (strcmp(name, "edit_value") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_edit_value) - 1 ? val_len : (int)sizeof(g_edit_value) - 1;
		memcpy(g_edit_value, val, n);
		g_edit_value[n] = '\0';
		return;
	}
	if (strcmp(name, "sheet_refresh") == 0) {
		refresh_logics();
		refresh_log();
		sheet_refresh();
		status(b, "sheet refreshed");
		return;
	}
	if (strcmp(name, "sheet_prev") == 0) {
		sheet_shift(-1);
		return;
	}
	if (strcmp(name, "sheet_next") == 0) {
		sheet_shift(1);
		return;
	}
	if (strcmp(name, "edit_apply") == 0) {
		edit_apply(b);
		return;
	}
	if (strcmp(name, "edit_close") == 0) {
		edit_close(b);
		return;
	}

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
	} else if (strcmp(name, "fac_styles") == 0) {
		/* Register each face's package skins (faces/<face>/styles/) in the styles table. */
		char mh[512], db[600];
		facade_home(mh, sizeof(mh));
		snprintf(db, sizeof(db), "%s/db/facade.db", mh);
		styles_ensure_table(db);
		if (g_fac_count == 0) {
			status(b, "no faces registered — Scan first");
			return;
		}
		int n = 0;
		for (int i = 0; i < g_fac_count; i++)
			n += styles_register_face(db, g_fac_ids[i]);
		char msg[128];
		snprintf(msg, sizeof(msg), "discovered %d style%s", n, n != 1 ? "s" : "");
		status(b, msg);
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
	} else if (strcmp(name, "log_face_clear") == 0) {
		if (!*g_fac_selected) { status(b, "Select a face first"); return; }
		char target[160];
		snprintf(target, sizeof(target), "face:%s", g_fac_selected);
		if (log_apply(b, target, "default") == 0)
			status(b, "face exception cleared");
	} else if (strcmp(name, "log_app_apply") == 0) {
		if (!*g_i18n_app_select) { status(b, "Select an app first"); return; }
		char target[320];
		snprintf(target, sizeof(target), "app:%s", g_i18n_app_select);
		if (log_apply(b, target, g_log_app_level) == 0) {
			char msg[352];
			snprintf(msg, sizeof(msg), "%s → %s", target, g_log_app_level);
			status(b, msg);
		}
	} else if (strcmp(name, "log_app_clear") == 0) {
		if (!*g_i18n_app_select) { status(b, "Select an app first"); return; }
		char target[320];
		snprintf(target, sizeof(target), "app:%s", g_i18n_app_select);
		if (log_apply(b, target, "default") == 0)
			status(b, "app exception cleared");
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
	if (surface_id == g_edit_surface_id) {
		g_edit_surface_id = 0;
		g_edit_bp_registered = 0;
		g_edit_row = -1;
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
	facade_bind_on_signal(bind, "fac_styles", on_signal, NULL);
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
	facade_bind_on_signal(bind, "log_face_clear", on_signal, NULL);
	facade_bind_on_signal(bind, "log_app_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "log_app_clear", on_signal, NULL);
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

	/* App Control sheet cells + editor */
	{
		static const char *fields[] = { "name", "bp", "fac", "style", "log", NULL };
		for (int r = 0; r < SHEET_ROWS; r++) {
			for (int f = 0; fields[f]; f++) {
				char n[32];
				snprintf(n, sizeof(n), "sh%d_%s", r, fields[f]);
				facade_bind_on_signal(bind, n, on_signal, NULL);
			}
		}
		facade_bind_on_signal(bind, "sheet_refresh", on_signal, NULL);
		facade_bind_on_signal(bind, "sheet_prev", on_signal, NULL);
		facade_bind_on_signal(bind, "sheet_next", on_signal, NULL);
		/* Slider write-back (no onchange on Slider in the spec). */
		facade_bind_on_var(bind, "sheet_off", on_sheet_off_var, NULL);
		facade_bind_on_signal(bind, "def_fac", on_signal, NULL);
		facade_bind_on_signal(bind, "def_style", on_signal, NULL);
		facade_bind_on_signal(bind, "def_log", on_signal, NULL);
		facade_bind_on_signal(bind, "edit_value", on_signal, NULL);
		facade_bind_on_signal(bind, "edit_apply", on_signal, NULL);
		facade_bind_on_signal(bind, "edit_close", on_signal, NULL);
	}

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
	const char *bp_file = "groucho.face";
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
