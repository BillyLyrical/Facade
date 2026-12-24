/* style.c — trinket: facade-kv → ttk theme + colour map
 *
 * Broker only ever sends stylesheet *text* (NEW_SURFACE / CMD_CONFIG).
 * The theme pick is a key inside that text:
 *
 *   theme=gunmetal
 *   bg=#2b3036
 *   fg=#dce1e7
 *   font_size=14
 *
 * `theme=NAME` sources styles/NAME.tcl if the theme is not already
 * registered (custom: gunmetal.tcl does `theme create`), then
 * `ttk::style theme use NAME`. Stock themes (clam/alt/classic) are
 * already in `ttk::style theme names` after Tk_Init — file is only
 * needed for face-local customs.
 *
 * Colours map onto `ttk::style configure`/`map` — ttk widgets refuse
 * -fg/-bg; that is the whole reason this file exists as a table and
 * not a pile of per-widget option writes. CSS stays ignored (flintlock).
 */

#define _DEFAULT_SOURCE
#include "style.h"

#include <facade/log.h>

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_styles_dir[512];

/* ── styles/ discovery ── */

static int dir_has_styles(const char *dir) {
	char probe[600];
	snprintf(probe, sizeof probe, "%s/gunmetal.tcl", dir);
	return access(probe, R_OK) == 0;
}

int trinket_style_init(const char *argv0) {
	/* Keep argv/exe buffers short so "%s/styles" cannot truncate. */
	char exe[448];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
	if (n > 0) {
		exe[n] = '\0';
		char *slash = strrchr(exe, '/');
		if (slash) {
			*slash = '\0';
			snprintf(g_styles_dir, sizeof g_styles_dir, "%s/styles", exe);
			if (dir_has_styles(g_styles_dir)) {
				log_info("trinket: styles dir %s", g_styles_dir);
				return 0;
			}
		}
	}
	if (argv0 && strchr(argv0, '/')) {
		char copy[448];
		snprintf(copy, sizeof copy, "%s", argv0);
		char *slash = strrchr(copy, '/');
		if (slash) {
			*slash = '\0';
			snprintf(g_styles_dir, sizeof g_styles_dir, "%s/styles", copy);
			if (dir_has_styles(g_styles_dir)) {
				log_info("trinket: styles dir %s", g_styles_dir);
				return 0;
			}
		}
	}
	snprintf(g_styles_dir, sizeof g_styles_dir, "styles");
	if (dir_has_styles(g_styles_dir)) {
		log_info("trinket: styles dir %s (cwd)", g_styles_dir);
		return 0;
	}
	log_warn("trinket: no styles/ dir found; theme= keys will be stock-only");
	g_styles_dir[0] = '\0';
	return -1;
}

/* ── parse: theme name + facade-kv colours ── */

/* theme= is face-local (dandy's --theme, delivered as a kv key). The
 * shared facade_parse_stylesheet only extracts font/font_size/colours,
 * so we scan for theme ourselves. */
static void parse_theme_key(const char *content, uint32_t len,
                            char *out, size_t n) {
	out[0] = '\0';
	if (!content || len == 0) return;
	char buf[1024];
	size_t m = len < sizeof buf - 1 ? len : sizeof buf - 1;
	memcpy(buf, content, m);
	buf[m] = '\0';
	for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
		while (*line && isspace((unsigned char)*line)) line++;
		if (*line == '#' || *line == '\0') continue;
		if (strncmp(line, "theme", 5) != 0) continue;
		char *eq = strchr(line, '=');
		if (!eq) continue;
		char *val = eq + 1;
		while (*val && isspace((unsigned char)*val)) val++;
		size_t vlen = strlen(val);
		while (vlen && isspace((unsigned char)val[vlen - 1])) val[--vlen] = '\0';
		if (vlen == 0) continue;
		if (vlen >= n) vlen = n - 1;
		memcpy(out, val, vlen);
		out[vlen] = '\0';
		return;
	}
}

/* ── theme load ── */

/* Returns 1 if NAME is now usable. Sources styles/NAME.tcl only when
 * the theme is not already registered (stock names arrive with Tk). */
static int theme_load(const char *name) {
	if (!name || !name[0]) return 0;
	/* Only [A-Za-z0-9_-] — name becomes a Tcl word and a filename. */
	for (const char *p = name; *p; p++) {
		if (!(isalnum((unsigned char)*p) || *p == '_' || *p == '-')) {
			log_warn("trinket: bad theme name '%s'", name);
			return 0;
		}
	}

	int known = 0;
	if (trinket_evalf("expr {[lsearch -exact [ttk::style theme names] %s] >= 0}",
	                  name) == 0) {
		const char *r = Tcl_GetStringResult(g_interp);
		known = (r && r[0] == '1');
	}
	if (!known && g_styles_dir[0]) {
		char path[600];
		snprintf(path, sizeof path, "%s/%s.tcl", g_styles_dir, name);
		if (access(path, R_OK) != 0) {
			log_warn("trinket: theme '%s' not registered and %s missing",
			         name, path);
			return 0;
		}
		if (trinket_evalf("source {%s}", path) != 0) {
			log_warn("trinket: source %s failed: %s",
			         path, Tcl_GetStringResult(g_interp));
			return 0;
		}
	}
	if (trinket_evalf("ttk::style theme use %s", name) != 0) {
		log_warn("trinket: theme use %s failed: %s",
		         name, Tcl_GetStringResult(g_interp));
		return 0;
	}
	log_info("trinket: theme %s%s", name, known ? "" : " (sourced)");
	return 1;
}

/* ── colour map ── */

/* Named kv colours → ttk layout options. Keys match the facade-kv
 * palette floor (stylesheet.c) and clam/gunmetal vocabulary. */
static void apply_one_color(const char *key, uint32_t rgb) {
	/* Braces: a bare #rrggbb is a Tcl comment if it ever lands at the
	 * start of a command word stream. */
	char hex[10];
	snprintf(hex, sizeof hex, "{#%06x}", rgb & 0xFFFFFF);

	/* Root: classic widgets + ttk inheritance. */
	if (!strcmp(key, "bg") || !strcmp(key, "background")) {
		trinket_evalf("ttk::style configure . -background %s", hex);
		trinket_evalf("ttk::style configure TFrame -background %s", hex);
		trinket_evalf("ttk::style configure TLabel -background %s", hex);
		trinket_evalf("ttk::style configure TLabelframe -background %s", hex);
	} else if (!strcmp(key, "fg") || !strcmp(key, "foreground")) {
		trinket_evalf("ttk::style configure . -foreground %s", hex);
		trinket_evalf("ttk::style configure TLabel -foreground %s", hex);
		trinket_evalf("ttk::style configure TLabelframe.Label -foreground %s", hex);
	} else if (!strcmp(key, "selectbg") || !strcmp(key, "selectbackground")) {
		trinket_evalf("ttk::style configure . -selectbackground %s", hex);
	} else if (!strcmp(key, "selectfg") || !strcmp(key, "selectforeground")) {
		trinket_evalf("ttk::style configure . -selectforeground %s", hex);
	} else if (!strcmp(key, "disabledfg")) {
		trinket_evalf("ttk::style map . -foreground [list disabled %s]", hex);
	} else if (!strcmp(key, "fieldbg") || !strcmp(key, "fieldbackground")) {
		trinket_evalf("ttk::style configure TEntry -fieldbackground %s", hex);
		trinket_evalf("ttk::style configure TCombobox -fieldbackground %s", hex);
		trinket_evalf("ttk::style configure TSpinbox -fieldbackground %s", hex);
	} else if (!strcmp(key, "trough") || !strcmp(key, "troughcolor")) {
		trinket_evalf("ttk::style configure . -troughcolor %s", hex);
		trinket_evalf("ttk::style configure TProgressbar -troughcolor %s", hex);
	} else {
		log_debug("trinket: style colour key '%s' unmapped", key);
	}
}

/* ── public ── */

/* Toplevels are classic Tk (widget.c `toplevel`) — ttk style changes
 * never reach them. After theme/colour apply, paint each window with
 * the theme's root background so the chrome matches.
 *
 * Tricky: Tcl results are overwritten by the next eval, and a bare
 * `#rrggbb` is a Tcl comment once substituted into a script. Copy the
 * colour out and always brace it. */
static void paint_toplevels(TrinkSurface *surf) {
	if (!surf) return;
	if (trinket_eval("ttk::style lookup . -background") != 0) return;
	char bg[16];
	snprintf(bg, sizeof bg, "%s", Tcl_GetStringResult(g_interp));
	if (!bg[0] || bg[0] == '-') return;

	trinket_evalf(". configure -background {%s}", bg);
	trinket_evalf("option add *Background {%s}", bg);
	for (int i = 0; i < surf->window_count; i++) {
		if (!surf->windows[i][0]) continue;
		trinket_evalf("%s configure -background {%s}", surf->windows[i], bg);
		/* Classic widgets inside (text, menu, listbox) honour this too. */
		trinket_evalf("option add %s.Background {%s}", surf->windows[i], bg);
	}
	log_info("trinket: toplevel bg %s on %d window(s)", bg, surf->window_count);
}

void trinket_stylesheet_apply(TrinkSurface *surf, uint8_t dialect,
                              const char *content, uint32_t len) {
	(void)surf;
	if (!content || len == 0) return;

	if (dialect != STYLE_DIALECT_FACADE_KV) {
		log_info("trinket: CSS stylesheet ignored (no CSS engine) dialect=%u",
		         dialect);
		return;
	}

	/* Null-terminate a bounded copy for the lib parser. */
	char *text = malloc(len + 1);
	if (!text) return;
	memcpy(text, content, len);
	text[len] = '\0';

	char theme[64];
	parse_theme_key(text, len, theme, sizeof theme);
	if (theme[0])
		theme_load(theme);

	facade_stylesheet_t *st = facade_stylesheet_alloc();
	if (st && facade_parse_stylesheet(text, st) == 0) {
		if (facade_stylesheet_has_font(st)) {
			/* option add is process-wide (Tk limitation, plan.md). */
			trinket_evalf("option add *Font {{{%s} %d}}",
			              facade_stylesheet_font(st),
			              facade_stylesheet_font_size(st));
			if (surf) surf->base_font_size = facade_stylesheet_font_size(st);
			log_info("trinket: style font %s size %d",
			         facade_stylesheet_font(st),
			         facade_stylesheet_font_size(st));
		} else if (facade_stylesheet_font_size(st) != 14) {
			trinket_evalf("option add *Font [font actual TkDefaultFont -size %d]",
			              facade_stylesheet_font_size(st));
			if (surf) surf->base_font_size = facade_stylesheet_font_size(st);
			log_info("trinket: style font_size %d",
			         facade_stylesheet_font_size(st));
		}
		/* facade_parse_stylesheet has no colour iteration API —
		 * re-scan the text so we do not fork a second parser. */
		for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
			while (*line && isspace((unsigned char)*line)) line++;
			if (*line == '#' || *line == '\0') continue;
			char *eq = strchr(line, '=');
			if (!eq) continue;
			*eq = '\0';
			char *key = line;
			char *val = eq + 1;
			char *ke = key + strlen(key);
			while (ke > key && isspace((unsigned char)ke[-1])) *--ke = '\0';
			while (*val && isspace((unsigned char)*val)) val++;
			char *ve = val + strlen(val);
			while (ve > val && isspace((unsigned char)ve[-1])) *--ve = '\0';
			const char *hex = (*val == '#') ? val + 1 : val;
			if (strlen(hex) != 6) continue;
			for (const char *p = hex; *p; p++)
				if (!isxdigit((unsigned char)*p)) goto next;
			apply_one_color(key, (uint32_t)strtoul(hex, NULL, 16));
		next:;
		}
		/* Restyle anything already realized (widgets are built before
		 * pending_style is applied in main.c). */
		trinket_eval("event generate all <<ThemeChanged>>");
	}
	facade_stylesheet_free(st);
	free(text);
	paint_toplevels(surf);
	log_info("trinket: stylesheet applied (%u bytes)", len);
}
