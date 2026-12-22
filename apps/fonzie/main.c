/* main.c */
/* fonzie — font selection app */

#define FACADE_LOG_FILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <fontconfig/fontconfig.h>
#include <MagickWand/MagickWand.h>

#include <facade/bind.h>
#include <facade/wire.h>
#include <facade/log.h>

static facade_bind_t *bind = NULL;
static uint16_t g_surface_id = 0;
static uint16_t g_info_surface_id = 0;

/* Font type names matching the 9 standard types */
static const char *FONT_TYPES[] = {
    "sans", "serif", "mono", "display", "small",
    "cursive", "led", "pixel", "system"
};
#define FONT_TYPE_COUNT 9
#define MAX_FONTS_PER_TYPE 128

/* Font info */
typedef struct {
    char path[512];
    char family[128];
    char style[64];
} font_info_t;

typedef struct {
    font_info_t *items;
    int count;
    int capacity;
} font_list_t;

static void font_list_grow(font_list_t *list) {
    if (list->count < list->capacity) return;
    int cap = list->capacity ? list->capacity * 2 : 64;
    list->items = realloc(list->items, cap * sizeof(font_info_t));
    list->capacity = cap;
}

static void font_list_free(font_list_t *list) {
    if (list) { free(list->items); free(list); }
}

static char *get_font_dirs_path(void);
static char *get_cache_path(void);
static int font_list_save_cache(const font_list_t *list);
static int font_list_load_cache(font_list_t *list);

static int has_ext(const char *name, const char *ext) {
    size_t nlen = strlen(name);
    size_t elen = strlen(ext);
    if (nlen <= elen) return 0;
    return strcasecmp(name + nlen - elen, ext) == 0;
}

static void font_list_scan_system(font_list_t *list) {
    FcInit();
    FcPattern *pattern = FcPatternCreate();
    FcObjectSet *os = FcObjectSetBuild(FC_FILE, FC_FAMILY, FC_STYLE, NULL);
    FcFontSet *fs = FcFontList(NULL, pattern, os);

    if (fs) {
        for (int i = 0; i < fs->nfont; i++) {
            FcChar8 *file = NULL;
            FcChar8 *family = NULL;
            FcChar8 *style = NULL;
            FcPatternGetString(fs->fonts[i], FC_FILE, 0, &file);
            FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &family);
            FcPatternGetString(fs->fonts[i], FC_STYLE, 0, &style);
            if (!file) continue;

            font_list_grow(list);
            font_info_t *f = &list->items[list->count];
            snprintf(f->path, sizeof(f->path), "%s", file);
            snprintf(f->family, sizeof(f->family), "%s", family ? (const char *)family : "Unknown");
            snprintf(f->style, sizeof(f->style), "%s", style ? (const char *)style : "Regular");
            list->count++;
        }
        FcFontSetDestroy(fs);
    }
    FcPatternDestroy(pattern);
    FcObjectSetDestroy(os);
}

static void font_list_scan_dir(font_list_t *list, const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (!has_ext(ent->d_name, ".ttf") && !has_ext(ent->d_name, ".otf"))
            continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
        font_list_grow(list);
        font_info_t *f = &list->items[list->count];
        snprintf(f->path, sizeof(f->path), "%s", path);
        snprintf(f->family, sizeof(f->family), "%s", ent->d_name);
        f->style[0] = '\0';
        list->count++;
    }
    closedir(d);
}

static int name_contains(const char *haystack, const char *needle) {
    return strcasestr(haystack, needle) != NULL;
}

static const char *font_classify(const char *family, const char *style) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s %s", family ? family : "", style ? style : "");
    if (name_contains(buf, "Mono") || name_contains(buf, "Console") || name_contains(buf, "Code"))
        return "mono";
    if (name_contains(buf, "LCD") || name_contains(buf, "LED") || name_contains(buf, "Segment"))
        return "led";
    if (name_contains(buf, "Pixel") || name_contains(buf, "Bitmap") || name_contains(buf, "8x8"))
        return "pixel";
    if (name_contains(buf, "Display") || name_contains(buf, "Impact") || name_contains(buf, "Black") ||
        name_contains(buf, "Heavy") || name_contains(buf, "Ultra") || name_contains(buf, "ExtraBold"))
        return "display";
    if (name_contains(buf, "Cursive") || name_contains(buf, "Handwriting") || name_contains(buf, "Calligra"))
        return "cursive";
    if (name_contains(buf, "Small") || name_contains(buf, "Compact") || name_contains(buf, "Thin"))
        return "small";
    if (name_contains(buf, "Serif"))
        return "serif";
    return "sans";
}

/* Per-type font selections (from ComboBox signals) */
static char g_font_selections[FONT_TYPE_COUNT][256];
/* Per-type option strings (comma-separated, for index→name lookup) */
static char g_font_options[FONT_TYPE_COUNT][4096];

static void do_font_scan(void) {
	font_list_t *list = calloc(1, sizeof(*list));
	if (!list) return;

	/* Try cache first */
	if (font_list_load_cache(list) == 0 && list->count > 0) {
		log_info("fonzie: using cached font list (%d fonts)", list->count);
	} else {
		/* Cache miss — scan system fonts */
		font_list_scan_system(list);
		log_info("fonzie: scanned %d system fonts", list->count);

		/* Scan user font directories */
		char *path = get_font_dirs_path();
		FILE *f = fopen(path, "r");
		if (f) {
			char line[512];
			while (fgets(line, sizeof(line), f)) {
				size_t len = strlen(line);
				while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r'))
					line[--len] = '\0';
				if (len == 0) continue;
				font_list_scan_dir(list, line);
			}
			fclose(f);
		}
		log_info("fonzie: total %d fonts after user dirs", list->count);

		/* Save to cache for next launch */
		font_list_save_cache(list);
	}

    /* Group by type and send to UI */
    for (int t = 0; t < FONT_TYPE_COUNT; t++) {
        const char *type = FONT_TYPES[t];
        char opts[4096];
        int pos = 0;

		int added = 0;
		for (int i = 0; i < list->count; i++) {
			const char *classified = font_classify(list->items[i].family, list->items[i].style);
			if (strcmp(classified, type) != 0) continue;
			if (added >= MAX_FONTS_PER_TYPE) break;

            /* Format: "Family (Style)" */
            char label[256];
            if (list->items[i].style[0])
                snprintf(label, sizeof(label), "%s (%s)", list->items[i].family, list->items[i].style);
            else
                snprintf(label, sizeof(label), "%s", list->items[i].family);

			int w = snprintf(opts + pos, sizeof(opts) - pos, "%s,", label);
			if (w > 0 && pos + w < (int)sizeof(opts)) pos += w;
			added++;
        }

        if (pos > 0) opts[--pos] = '\0';

        char vname[64];
        snprintf(vname, sizeof(vname), "font_%s", type);
        /* Store options for index→name lookup */
        snprintf(g_font_options[t], sizeof(g_font_options[t]), "%s", opts);
        if (g_surface_id && bind)
            facade_bind_send_var_string_to(bind, g_surface_id, vname, opts);
    }

    font_list_free(list);
}

/* Font directory management */
static char g_font_dir_add[512] = "";
static char g_font_dir_selected[512] = "";

/* State: comma-separated "type|path|name,..." from DB */
static char g_font_state[8192] = "";

/* Search filter */
static char g_search_filter[256] = "";

/* Dialog state */
static int g_picking_type = -1;
static char g_prev_selection[512] = "";
static char g_dlg_search[256] = "";

static void send_dlg_options(void) {
	if (!g_surface_id || !bind || g_picking_type < 0) return;
	const char *opts = g_font_options[g_picking_type];
	char filtered[4096];
	int pos = 0;
	const char *p = opts;
	while (*p) {
		const char *end = strchr(p, ',');
		int len = end ? (int)(end - p) : (int)strlen(p);
		if (len > 0 && (!g_dlg_search[0] || strcasestr(p, g_dlg_search))) {
			if (pos > 0 && pos < (int)sizeof(filtered) - 1)
				filtered[pos++] = ',';
			int copy = len;
			if (pos + copy >= (int)sizeof(filtered) - 1)
				copy = (int)sizeof(filtered) - 1 - pos;
			memcpy(filtered + pos, p, copy);
			pos += copy;
		}
		p += len;
		if (*p == ',') p++;
	}
	filtered[pos] = '\0';
	log_info("fonzie: dlg_combo send %d bytes, picking=%d", pos, g_picking_type);
	facade_bind_send_var_string_to(bind, g_surface_id, "dlg_combo", filtered);
}

static void apply_font_filter(void) {
	if (!g_surface_id || !bind) return;
	for (int t = 0; t < FONT_TYPE_COUNT; t++) {
		char filtered[4096];
		int pos = 0;
		const char *p = g_font_options[t];
		while (*p) {
			const char *end = strchr(p, ',');
			int len = end ? (int)(end - p) : (int)strlen(p);
			if (len > 0 && (!g_search_filter[0] ||
			    strcasestr(p, g_search_filter))) {
				if (pos > 0 && pos < (int)sizeof(filtered) - 1)
					filtered[pos++] = ',';
				int copy = len;
				if (pos + copy >= (int)sizeof(filtered) - 1)
					copy = (int)sizeof(filtered) - 1 - pos;
				memcpy(filtered + pos, p, copy);
				pos += copy;
			}
			p += len;
			if (*p == ',') p++;
		}
		filtered[pos] = '\0';
		char vname[64];
		snprintf(vname, sizeof(vname), "font_%s", FONT_TYPES[t]);
		facade_bind_send_var_string_to(bind, g_surface_id, vname, filtered);
	}
}

static volatile int g_remaining = 1;
static void sighandler(int sig) { (void)sig; g_remaining = 0; }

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
	char tmp[600];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			mkdir(tmp, 0755);
			*p = '/';
		}
	}
	mkdir(tmp, 0755);
}

#define CACHE_MAX_FONTS 1024
#define CACHE_MAX_PATH  512
#define CACHE_MAX_FAMILY 128
#define CACHE_MAX_STYLE  64

static char *get_cache_path(void) {
	const char *dir = getenv("XDG_CACHE_HOME");
	char base[512];
	if (dir && *dir)
		snprintf(base, sizeof(base), "%s/fonzie", dir);
	else {
		const char *h = getenv("HOME");
		snprintf(base, sizeof(base), "%s/.cache/fonzie", h ? h : "/tmp");
	}
	ensure_dir(base);
	static char path[600];
	snprintf(path, sizeof(path), "%s/fonts.cache", base);
	return path;
}

static int font_list_save_cache(const font_list_t *list) {
	const char *path = get_cache_path();
	FILE *f = fopen(path, "w");
	if (!f) return -1;
	fprintf(f, "%d\n", list->count);
	for (int i = 0; i < list->count; i++) {
		const font_info_t *fi = &list->items[i];
		fprintf(f, "%s|%s|%s\n", fi->path, fi->family, fi->style);
	}
	fclose(f);
	log_info("fonzie: cached %d fonts to %s", list->count, path);
	return 0;
}

static int font_list_load_cache(font_list_t *list) {
	const char *path = get_cache_path();
	int fd = open(path, O_RDONLY);
	if (fd < 0) return -1;
	struct stat st;
	if (fstat(fd, &st) != 0) { close(fd); return -1; }
	if (time(NULL) - st.st_mtime > 86400) { close(fd); return -1; }

	FILE *f = fdopen(fd, "r");
	if (!f) { close(fd); return -1; }
	int count = 0;
	if (fscanf(f, "%d\n", &count) != 1 || count <= 0) { fclose(f); return -1; }
	if (count > CACHE_MAX_FONTS) count = CACHE_MAX_FONTS;

	for (int i = 0; i < count; i++) {
		char line[CACHE_MAX_PATH + CACHE_MAX_FAMILY + CACHE_MAX_STYLE + 4];
		if (!fgets(line, sizeof(line), f)) break;
		size_t len = strlen(line);
		while (len > 0 && line[len-1] == '\n') line[--len] = '\0';
		if (len == 0) continue;

		char *p1 = strchr(line, '|');
		if (!p1) continue;
		*p1 = '\0';
		char *p2 = strchr(p1 + 1, '|');
		if (p2) *p2 = '\0';

		font_list_grow(list);
		font_info_t *fi = &list->items[list->count];
		snprintf(fi->path, sizeof(fi->path), "%s", line);
		snprintf(fi->family, sizeof(fi->family), "%s", p1 + 1);
		snprintf(fi->style, sizeof(fi->style), "%s", p2 ? p2 + 1 : "");
		list->count++;
	}
	fclose(f);
	log_info("fonzie: loaded %d fonts from cache", list->count);
	return 0;
}

/* --- Font preview rendering --- */

static char *get_preview_dir(void) {
	const char *dir = getenv("XDG_CACHE_HOME");
	char base[512];
	if (dir && *dir)
		snprintf(base, sizeof(base), "%s/fonzie/font_previews", dir);
	else {
		const char *h = getenv("HOME");
		snprintf(base, sizeof(base), "%s/.cache/fonzie/font_previews", h ? h : "/tmp");
	}
	ensure_dir(base);
	return strdup(base);
}

static void sanitize_filename(const char *in, char *out, int cap) {
	int j = 0;
	for (int i = 0; in[i] && j < cap - 5; i++) {
		char c = in[i];
		if (c >= 'A' && c <= 'Z') out[j++] = c + 32;
		else if (c >= 'a' && c <= 'z') out[j++] = c;
		else if (c >= '0' && c <= '9') out[j++] = c;
		else if (c == ' ' || c == '-' || c == '_') out[j++] = '_';
	}
	out[j] = '\0';
}

static void preview_render(const char *font_family, const char *font_style) {
	if (!font_family || !font_family[0]) return;

	char *dir = get_preview_dir();
	char sfile[256], sstyle[256];
	sanitize_filename(font_family, sfile, sizeof(sfile));
	sanitize_filename(font_style ? font_style : "", sstyle, sizeof(sstyle));

	char path[600];
	if (sstyle[0])
		snprintf(path, sizeof(path), "%s/%s_%s.png", dir, sfile, sstyle);
	else
		snprintf(path, sizeof(path), "%s/%s.png", dir, sfile);
	free(dir);

	/* Cache hit — file exists */
	struct stat st;
	if (stat(path, &st) == 0 && st.st_size > 0) {
		if (g_surface_id && bind)
			facade_bind_send_var_string_to(bind, g_surface_id, "dlg_preview_img", path);
		return;
	}

	MagickWand *wand = NewMagickWand();
	DrawingWand *draw = NewDrawingWand();
	PixelWand *bg = NewPixelWand();
	PixelWand *fg = NewPixelWand();

	if (!wand || !draw || !bg || !fg) {
		if (wand) DestroyMagickWand(wand);
		if (draw) DestroyDrawingWand(draw);
		if (bg) DestroyPixelWand(bg);
		if (fg) DestroyPixelWand(fg);
		return;
	}

	PixelSetColor(bg, "white");
	PixelSetColor(fg, "black");
	if (!MagickSetSize(wand, 600, 80) ||
	    !MagickNewImage(wand, 600, 80, bg)) {
		DestroyDrawingWand(draw);
		DestroyPixelWand(bg);
		DestroyPixelWand(fg);
		DestroyMagickWand(wand);
		return;
	}

	DrawSetFontFamily(draw, font_family);
	DrawSetFontSize(draw, 48.0);
	DrawSetFillColor(draw, fg);

	if (font_style && strcasestr(font_style, "Bold"))
		DrawSetFontWeight(draw, 700);
	if (font_style && (strcasestr(font_style, "Italic") || strcasestr(font_style, "Oblique")))
		DrawSetFontStyle(draw, ItalicStyle);

	MagickBooleanType ok = MagickAnnotateImage(wand, draw, 10, 55, 0, font_family);
	if (!ok || !MagickWriteImage(wand, path)) {
		DestroyDrawingWand(draw);
		DestroyPixelWand(bg);
		DestroyPixelWand(fg);
		DestroyMagickWand(wand);
		return;
	}

	DestroyDrawingWand(draw);
	DestroyPixelWand(bg);
	DestroyPixelWand(fg);
	DestroyMagickWand(wand);

	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "dlg_preview_img", path);
}

static void preview_parse_and_render(const char *label) {
	if (!label || !label[0]) return;
	char family[256] = "", style[256] = "";
	const char *paren = strchr(label, '(');
	if (paren) {
		int flen = (int)(paren - label);
		if (flen > (int)sizeof(family) - 1) flen = (int)sizeof(family) - 1;
		memcpy(family, label, flen);
		family[flen] = '\0';
		/* trim trailing space before '(' */
		while (flen > 0 && family[flen-1] == ' ') family[--flen] = '\0';
		const char *end = strrchr(label, ')');
		if (end && end > paren + 1) {
			int slen = (int)(end - paren - 1);
			if (slen > (int)sizeof(style) - 1) slen = (int)sizeof(style) - 1;
			memcpy(style, paren + 1, slen);
			style[slen] = '\0';
		}
	} else {
		snprintf(family, sizeof(family), "%s", label);
	}
	preview_render(family, style);
	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "dlg_preview_name", label);
}

static void preview_clear_cache(void) {
	char *dir = get_preview_dir();
	DIR *d = opendir(dir);
	if (d) {
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL) {
			size_t n = strlen(ent->d_name);
			if (n > 4 && strcmp(ent->d_name + n - 4, ".png") == 0) {
				char f[700];
				snprintf(f, sizeof(f), "%s/%s", dir, ent->d_name);
				unlink(f);
			}
		}
		closedir(d);
	}
	free(dir);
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
			facade_bind_send_var_string_to(bind, g_surface_id, "font_dir_list", opts);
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

/* --- Send font info to info window (multi-surface test) --- */

static void send_font_info(int type_idx, const char *font_name) {
	if (!bind || !g_info_surface_id || !font_name || !font_name[0])
		return;

	/* Parse "Family Style" from font_name */
	char family[128] = "--";
	char style[64] = "Regular";
	const char *space = strchr(font_name, ' ');
	if (space) {
		int flen = (int)(space - font_name);
		if (flen >= (int)sizeof(family)) flen = (int)sizeof(family) - 1;
		memcpy(family, font_name, flen);
		family[flen] = '\0';
		strncpy(style, space + 1, sizeof(style) - 1);
	} else {
		strncpy(family, font_name, sizeof(family) - 1);
	}

	facade_bind_send_var_string_to(bind, g_info_surface_id, "info_family", family);
	facade_bind_send_var_string_to(bind, g_info_surface_id, "info_style", style);
	facade_bind_send_var_string_to(bind, g_info_surface_id, "info_type",
	                               type_idx >= 0 ? FONT_TYPES[type_idx] : "--");
	facade_bind_send_var_string_to(bind, g_info_surface_id, "info_path", "(from fontconfig)");
	facade_bind_send_var_string_to(bind, g_info_surface_id, "info_preview_name", font_name);
}

/* Fresh seat has no history — re-push options + selections on every ready. */
static void re_push_main(void) {
	if (!g_surface_id || !bind) return;
	load_font_dirs();
	do_font_scan();
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char vname[64];
		snprintf(vname, sizeof(vname), "sel_%s", FONT_TYPES[i]);
		facade_bind_send_var_string_to(bind, g_surface_id, vname, g_font_selections[i]);
		if (g_font_selections[i][0])
			send_font_info(i, g_font_selections[i]);
	}
	if (g_picking_type >= 0) {
		send_dlg_options();
		char title[128];
		snprintf(title, sizeof(title), "Select a %s font", FONT_TYPES[g_picking_type]);
		facade_bind_send_var_string_to(bind, g_surface_id, "picker_title", title);
		facade_bind_send_var_string_to(bind, g_surface_id, "picker_current",
			g_font_selections[g_picking_type][0] ?
			g_font_selections[g_picking_type] : "--");
		facade_bind_send_var_string_to(bind, g_surface_id, "notebook_page", "1");
	}
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud) {
	(void)b; (void)reason; (void)ud;
	if (g_surface_id && surface_id != g_surface_id &&
	    (!g_info_surface_id || surface_id == g_info_surface_id)) {
		g_info_surface_id = surface_id;
		log_info("fonzie: info surface %u ready", surface_id);
		int last = -1;
		for (int i = 0; i < FONT_TYPE_COUNT; i++)
			if (g_font_selections[i][0]) last = i;
		if (last >= 0)
			send_font_info(last, g_font_selections[last]);
		return;
	}
	g_surface_id = surface_id;
	log_info("fonzie: surface %u ready", surface_id);
	re_push_main();
}

/* --- Signal handler --- */

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
	(void)surface_id; (void)type; (void)ud;

	/* Capture entry values */
	#define CAPTURE(n, buf) do { \
		if (strcmp(name, n) == 0 && val && type == TAG_STRING) { \
			int _n = val_len < (int)sizeof(buf) - 1 ? val_len : (int)sizeof(buf) - 1; \
			memcpy(buf, val, _n); buf[_n] = '\0'; return; \
		} \
	} while(0)

	CAPTURE("font_dir_add", g_font_dir_add);

	#undef CAPTURE

	/* ComboBox selections for font types — value is index, resolve to name */
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char vname[64];
		snprintf(vname, sizeof(vname), "font_%s", FONT_TYPES[i]);
		if (strcmp(name, vname) == 0 && val && type == TAG_STRING) {
			int idx = atoi((const char *)val);
			/* Extract nth comma-separated option */
			const char *opts = g_font_options[i];
			const char *p = opts;
			for (int j = 0; j < idx && p && *p; j++) {
				p = strchr(p, ',');
				if (p) p++;
			}
			if (p && *p) {
				const char *end = strchr(p, ',');
				int len = end ? (int)(end - p) : (int)strlen(p);
				if (len > (int)sizeof(g_font_selections[i]) - 1)
					len = (int)sizeof(g_font_selections[i]) - 1;
				memcpy(g_font_selections[i], p, len);
				g_font_selections[i][len] = '\0';
			}

			/* Update preview */
			if (g_surface_id && bind)
				preview_parse_and_render(g_font_selections[i]);
			/* Send info to info window (multi-surface) */
			send_font_info(i, g_font_selections[i]);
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

	/* Search filter */
	if (strcmp(name, "font_search") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_search_filter) - 1 ? val_len : (int)sizeof(g_search_filter) - 1;
		memcpy(g_search_filter, val, n);
		g_search_filter[n] = '\0';
		apply_font_filter();
		return;
	}

	/* Font picker buttons (pick_sans, pick_serif, etc.) */
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char pname[32];
		snprintf(pname, sizeof(pname), "pick_%s", FONT_TYPES[i]);
		if (strcmp(name, pname) == 0) {
			g_picking_type = i;
			strncpy(g_prev_selection, g_font_selections[i], sizeof(g_prev_selection) - 1);
			g_prev_selection[sizeof(g_prev_selection) - 1] = '\0';
			g_dlg_search[0] = '\0';
			log_info("fonzie: pick_%s (type=%d surface=%u bind=%p)",
			         FONT_TYPES[i], i, g_surface_id, (void*)bind);
			log_info("fonzie: calling send_dlg_options...");
			send_dlg_options();
			log_info("fonzie: send_dlg_options done, checking surface_id...");
			if (g_surface_id && bind) {
				char title[128];
				snprintf(title, sizeof(title), "Select a %s font", FONT_TYPES[i]);
				log_info("fonzie: sending picker_title...");
				int rc1 = facade_bind_send_var_string_to(bind, g_surface_id, "picker_title", title);
				log_info("fonzie: sending picker_current rc1=%d...", rc1);
				int rc2 = facade_bind_send_var_string_to(bind, g_surface_id, "picker_current",
					g_font_selections[i][0] ? g_font_selections[i] : "--");
				log_info("fonzie: sending notebook_page rc2=%d...", rc2);
				int rc3 = facade_bind_send_var_string_to(bind, g_surface_id, "notebook_page", "1");
				log_info("fonzie: all done rc3=%d", rc3);
			} else {
				log_warn("fonzie: surface_id=%u bind=%p — skipping var sends",
				         g_surface_id, (void*)bind);
			}
			return;
		}
	}

	/* Dialog search */
	if (strcmp(name, "dlg_search") == 0 && val && type == TAG_STRING) {
		int n = val_len < (int)sizeof(g_dlg_search) - 1 ? val_len : (int)sizeof(g_dlg_search) - 1;
		memcpy(g_dlg_search, val, n);
		g_dlg_search[n] = '\0';
		send_dlg_options();
		return;
	}

	/* Dialog font selection */
	if (strcmp(name, "dlg_select") == 0 && val && type == TAG_STRING && g_picking_type >= 0) {
		int idx = atoi((const char *)val);
		const char *opts = g_font_options[g_picking_type];
		const char *p = opts;
		for (int j = 0; j < idx && p && *p; j++) {
			p = strchr(p, ',');
			if (p) p++;
		}
		if (p && *p) {
			const char *end = strchr(p, ',');
			int len = end ? (int)(end - p) : (int)strlen(p);
			if (len > (int)sizeof(g_font_selections[g_picking_type]) - 1)
				len = (int)sizeof(g_font_selections[g_picking_type]) - 1;
			memcpy(g_font_selections[g_picking_type], p, len);
			g_font_selections[g_picking_type][len] = '\0';

			/* Update main window label */
			char vname[64];
			snprintf(vname, sizeof(vname), "sel_%s", FONT_TYPES[g_picking_type]);
			if (g_surface_id && bind)
				facade_bind_send_var_string_to(bind, g_surface_id, vname, g_font_selections[g_picking_type]);

			/* Update preview */
			preview_parse_and_render(g_font_selections[g_picking_type]);
		}
		return;
	}

	/* Done picking — switch back to tab 0 */
	if (strcmp(name, "pick_done") == 0) {
		if (g_surface_id && bind) {
			facade_bind_send_var_string_to(bind, g_surface_id, "notebook_page", "0");
			if (g_picking_type >= 0) {
				char msg[128];
				snprintf(msg, sizeof(msg), "%s: %s", FONT_TYPES[g_picking_type],
				         g_font_selections[g_picking_type][0] ?
				         g_font_selections[g_picking_type] : "--");
				facade_bind_send_var_string_to(bind, g_surface_id, "status", msg);
			}
		}
		return;
	}

	/* Cancel picking — revert to previous selection */
	if (strcmp(name, "pick_cancel") == 0) {
		if (g_picking_type >= 0) {
			{
				size_t slen = strlen(g_prev_selection);
				if (slen >= sizeof(g_font_selections[g_picking_type]))
					slen = sizeof(g_font_selections[g_picking_type]) - 1;
				memcpy(g_font_selections[g_picking_type], g_prev_selection, slen);
				g_font_selections[g_picking_type][slen] = '\0';
			}
			if (g_surface_id && bind) {
				char vname[64];
				snprintf(vname, sizeof(vname), "sel_%s", FONT_TYPES[g_picking_type]);
				facade_bind_send_var_string_to(bind, g_surface_id, vname, g_font_selections[g_picking_type]);
				facade_bind_send_var_string_to(bind, g_surface_id, "notebook_page", "0");
			}
		}
		return;
	}

	/* Button clicks */
	if (strcmp(name, "font_dir_add") == 0) {
		if (!*g_font_dir_add) {
			if (g_surface_id && bind) facade_bind_send_var_string_to(b, g_surface_id, "status", "Enter a directory path first");
			return;
		}
		save_font_dir(g_font_dir_add);
		if (g_surface_id && bind) facade_bind_send_var_string_to(b, g_surface_id, "status", "directory added — click Rescan");
		g_font_dir_add[0] = '\0';
	} else if (strcmp(name, "font_dir_remove") == 0) {
		if (!*g_font_dir_selected) {
			if (g_surface_id && bind) facade_bind_send_var_string_to(b, g_surface_id, "status", "Select a directory first");
			return;
		}
		remove_font_dir(g_font_dir_selected);
		g_font_dir_selected[0] = '\0';
		if (g_surface_id && bind) facade_bind_send_var_string_to(b, g_surface_id, "status", "directory removed");
	} else if (strcmp(name, "font_rescan") == 0) {
		unlink(get_cache_path());
		preview_clear_cache();
		do_font_scan();
		if (g_surface_id && bind) facade_bind_send_var_string_to(b, g_surface_id, "status", "fonts rescanned");
	} else if (strcmp(name, "font_apply") == 0) {
		int saved = 0;
		for (int i = 0; i < FONT_TYPE_COUNT; i++) {
			if (!g_font_selections[i][0]) continue;
			int rc = facade_bind_cmd_set_font(bind, FONT_TYPES[i],
			                                  g_font_selections[i],
			                                  g_font_selections[i]);
			if (rc == 0) saved++;
		}
		char msg[128];
		snprintf(msg, sizeof(msg), "saved %d font assignment%s", saved, saved != 1 ? "s" : "");
		if (g_surface_id && bind) facade_bind_send_var_string_to(b, g_surface_id, "status", msg);
	} else if (strcmp(name, "font_reset") == 0) {
		if (g_surface_id && bind) {
			facade_bind_cmd_query_fonts(bind);
			facade_bind_send_var_string_to(b, g_surface_id, "status", "loading from database...");
		}
	} else if (strcmp(name, "exit") == 0) {
		g_remaining = 0;
	}
}

/* --- State handler --- */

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

static void handle_state_fonts(const uint8_t *payload, uint16_t len) {
	if (len < 2) return;
	uint16_t count = (uint16_t)payload[0] | ((uint16_t)payload[1] << 8);
	uint16_t off = 2;
	int preview_done = 0;

	for (uint16_t i = 0; i < count && off < len; i++) {
		char type[64], font_path[512], font_name[256];
		if (read_wire_str(payload, len, &off, type, sizeof(type)) < 0) break;
		if (read_wire_str(payload, len, &off, font_path, sizeof(font_path)) < 0) break;
		if (read_wire_str(payload, len, &off, font_name, sizeof(font_name)) < 0) break;

		/* Find the type index and update selection */
		for (int t = 0; t < FONT_TYPE_COUNT; t++) {
			if (strcmp(FONT_TYPES[t], type) != 0) continue;
			{
				const char *src = font_name[0] ? font_name : font_path;
				size_t slen = strlen(src);
				if (slen >= sizeof(g_font_selections[t]))
					slen = sizeof(g_font_selections[t]) - 1;
				memcpy(g_font_selections[t], src, slen);
				g_font_selections[t][slen] = '\0';
			}

			/* Update main window label */
			char vname[64];
			snprintf(vname, sizeof(vname), "sel_%s", FONT_TYPES[t]);
			if (g_surface_id && bind)
				facade_bind_send_var_string_to(bind, g_surface_id, vname, g_font_selections[t]);

			/* Render preview for first loaded font */
			if (!preview_done && g_surface_id && bind && g_font_selections[t][0]) {
				preview_parse_and_render(g_font_selections[t]);
				preview_done = 1;
			}
			break;
		}
	}

	if (g_surface_id && bind)
		facade_bind_send_var_string_to(bind, g_surface_id, "status", "font assignments loaded");
}

static void on_state(facade_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	if (cmd == CMD_STATE_FONTS)
		handle_state_fonts(payload, len);
}

/* --- Lifecycle callbacks --- */

static void on_face_crashed(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("fonzie: FACE disconnected");
	g_remaining = 0;
}

static void on_surface_closed(facade_bind_t *b, uint16_t surface_id,
                              uint8_t reason, uint32_t remaining,
                              const char *text, void *ud) {
	(void)b; (void)text; (void)ud;
	log_info("fonzie: SURFACE_CLOSED surface=%u reason=%s remaining=%u",
	         surface_id, reason_name(reason), remaining);
	g_remaining = 0;
}

static void on_disconnected(facade_bind_t *b, void *ud) {
	(void)b; (void)ud;
	log_warn("fonzie: disconnected from facaded");
}

/* --- Blueprint path helper --- */

static void bp_path_for_app(char *out, size_t outcap,
                            const char *facade_home, const char *bp_file) {
	snprintf(out, outcap, "%s/apps/fonzie/%s",
	         facade_home, bp_file);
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
		static char buf[1024];
		snprintf(buf, sizeof(buf), "unix://%s/sock/facaded.sock", mh);
		uri = buf;
	}

	char log_path[1024];
	const char *mh2 = getenv("FACADE_HOME");
	if (!mh2 || !*mh2) {
		const char *h = getenv("HOME");
		static char mbuf[512];
		snprintf(mbuf, sizeof(mbuf), "%s/.facade", h ? h : "/tmp");
		mh2 = mbuf;
	}
	snprintf(log_path, sizeof(log_path), "%s/log/fonzie.log", mh2);
	log_init(log_path);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("fonzie starting: uri=%s", uri);
	MagickWandGenesis();

	bind = facade_bind_connect(uri);
	if (!bind) {
		log_error("failed to connect to %s", uri);
		return 1;
	}

	facade_bind_on_face_crashed(bind, on_face_crashed, NULL);
	facade_bind_on_surface_ready(bind, on_surface_ready, NULL);
	facade_bind_on_surface_closed(bind, on_surface_closed, NULL);
	facade_bind_on_disconnected(bind, on_disconnected, NULL);
	facade_bind_on_state(bind, on_state, NULL);

	/* Register signal handlers */
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char vname[64];
		snprintf(vname, sizeof(vname), "font_%s", FONT_TYPES[i]);
		facade_bind_on_signal(bind, vname, on_signal, NULL);
	}
	facade_bind_on_signal(bind, "font_dir_list", on_signal, NULL);
	facade_bind_on_signal(bind, "font_dir_add", on_signal, NULL);
	facade_bind_on_signal(bind, "font_dir_remove", on_signal, NULL);
	facade_bind_on_signal(bind, "font_rescan", on_signal, NULL);
	facade_bind_on_signal(bind, "font_apply", on_signal, NULL);
	facade_bind_on_signal(bind, "font_reset", on_signal, NULL);
	facade_bind_on_signal(bind, "font_search", on_signal, NULL);
	for (int i = 0; i < FONT_TYPE_COUNT; i++) {
		char pname[32];
		snprintf(pname, sizeof(pname), "pick_%s", FONT_TYPES[i]);
		facade_bind_on_signal(bind, pname, on_signal, NULL);
	}
	facade_bind_on_signal(bind, "pick_done", on_signal, NULL);
	facade_bind_on_signal(bind, "pick_cancel", on_signal, NULL);
	facade_bind_on_signal(bind, "dlg_search", on_signal, NULL);
	facade_bind_on_signal(bind, "dlg_select", on_signal, NULL);
	facade_bind_on_signal(bind, "exit", on_signal, NULL);

	int rc = facade_bind_hello(bind, "fonzie", 1);
	if (rc != 0) {
		log_error("HELLO failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	char bp_path[1024];
	const char *mh3 = getenv("FACADE_HOME");
	if (!mh3 || !*mh3) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		mh3 = buf;
	}

	/* Register main font selector window */
	bp_path_for_app(bp_path, sizeof(bp_path), mh3, "fonzie.face");
	char *bp_text = read_file(bp_path);
	if (!bp_text) {
		log_error("failed to load blueprint from %s", bp_path);
		facade_bind_disconnect(bind);
		return 1;
	}
	log_info("fonzie: loaded main blueprint (%zu bytes)", strlen(bp_text));

	rc = facade_bind_register(bind, bp_text);
	free(bp_text);
	if (rc != 0) {
		log_error("REGISTER failed: %s", facade_bind_error_string(rc));
		facade_bind_disconnect(bind);
		return 1;
	}

	/* Register info window (second surface) */
	bp_path_for_app(bp_path, sizeof(bp_path), mh3, "fonzie-info.face");
	bp_text = read_file(bp_path);
	if (bp_text) {
		log_info("fonzie: loaded info blueprint (%zu bytes)", strlen(bp_text));
		rc = facade_bind_register(bind, bp_text);
		free(bp_text);
		if (rc != 0)
			log_warn("fonzie: INFO REGISTER failed: %s", facade_bind_error_string(rc));
		else
			log_info("fonzie: info window registered (multi-surface)");
	} else {
		log_warn("fonzie: no info blueprint at %s (single surface mode)", bp_path);
	}

	log_info("fonzie: waiting for trees...");

	while (g_remaining) {
		int prc = facade_bind_poll(bind, 100);
		if (prc < 0) {
			log_error("poll error: %s", facade_bind_error_string(prc));
			break;
		}
	}

	facade_bind_disconnect(bind);
	MagickWandTerminus();
	log_info("fonzie exiting");
	log_close();
	return 0;
}
