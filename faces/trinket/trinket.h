#ifndef TRINKET_H
#define TRINKET_H

#include <tcl.h>
#include <tk.h>
#include <stdint.h>
#include <facade/opcodes.h>
#include <facade/face.h>
#include <facade/wire.h>

#define TRINKET_MAX_WIDGETS  256
#define TRINKET_MAX_CHILDREN 64
#define TRINKET_MAX_PROPS    16
#define TRINKET_MAX_STR      256
#define TRINKET_MAX_SURFACES 64
#define TRINKET_MAX_WINDOWS  16
#define TRINKET_MAX_PATH     192

/* ── string builder (no GLib) ── */

typedef struct {
	char  *buf;
	size_t len;
	size_t cap;
} TrinkSb;

void trinket_sb_init(TrinkSb *sb);
void trinket_sb_append(TrinkSb *sb, const char *s);
void trinket_sb_appendn(TrinkSb *sb, const char *s, size_t n);
void trinket_sb_appendf(TrinkSb *sb, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
/* Append s as a Tcl double-quoted word (\" \\ \$ \[ \] and \n\r\t escaped).
 * The one place app-supplied strings become Tcl source. */
void trinket_sb_append_quoted(TrinkSb *sb, const char *s);
void trinket_sb_free(TrinkSb *sb);

/* ── widget model (veneer mirror) ── */

typedef struct {
	uint32_t id;
	int32_t  type;
	struct {
		int32_t key;
		uint8_t type;
		union { int64_t i; double f; uint8_t b; char s[TRINKET_MAX_STR]; } val;
	} props[TRINKET_MAX_PROPS];
	int prop_count;
	uint32_t children[TRINKET_MAX_CHILDREN];
	int child_count;
	char tk[TRINKET_MAX_PATH]; /* Tk pathname once built, "" if not */
} TrinkWidget;

typedef struct {
	TrinkWidget widgets[TRINKET_MAX_WIDGETS];
	int count;
	uint32_t root_id;
} TrinkTree;

typedef struct {
	uint16_t session_id; /* Topology A: pair key */
	uint16_t id;         /* session-local surface index */
	char  windows[TRINKET_MAX_WINDOWS][TRINKET_MAX_PATH];
	int   window_count;
	char  active_window[TRINKET_MAX_PATH];
	TrinkTree tree;
	facade_face_conn_t *face;
	uint8_t pending_dialect;
	char   *pending_style;
	uint32_t pending_style_len;
	int tree_ready;
	int rebuilding;
	/* Geometry saved across REPLACE rebuild so toplevels do not recenter. */
	int geom_valid;
	int geom_x, geom_y, geom_w, geom_h;
	/* User zoom (Ctrl+wheel): scale over stylesheet base font size.
	 * Tk's option database is global — zoom applies process-wide. */
	float zoom;
	int   base_font_size;
} TrinkSurface;

void trinket_tree_init(TrinkTree *tree);
TrinkWidget *trinket_add(TrinkTree *tree, uint32_t id, int32_t type);
TrinkWidget *trinket_find(TrinkTree *tree, uint32_t id);

void trinket_set_str(TrinkWidget *w, int32_t key, const char *val);
void trinket_set_int(TrinkWidget *w, int32_t key, int64_t val);
void trinket_set_bool(TrinkWidget *w, int32_t key, uint8_t val);

const char *trinket_get_str(const TrinkWidget *w, int32_t key, const char *def);
int64_t     trinket_get_int(const TrinkWidget *w, int32_t key, int64_t def);
uint8_t     trinket_get_bool(const TrinkWidget *w, int32_t key, uint8_t def);

typedef struct {
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	TrinkSurface *surface;
} TrinkCtx;

/* ── Tcl bridge ── */

extern Tcl_Interp *g_interp;
extern facade_face_conn_t *g_face;
extern uint32_t g_session_id;

/* Run a script; logs + returns Tcl result on error. 0 = ok. */
int trinket_eval(const char *script);
/* printf-formatted script into a TrinkSb, then eval. */
int trinket_evalf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* Define trinket_signal etc. — call once after Tk_Init. */
void trinket_script_init(void);

/* ── widget build / style / zoom ── */

void widget_build_tree(TrinkCtx *ctx);
void trinket_stylesheet_apply(TrinkSurface *surf, uint8_t dialect,
                              const char *content, uint32_t len);
void trinket_zoom_apply(void);
void trinket_zoom_step(TrinkSurface *surf, int dir);

/* ── markdown (markdown.c) ── */
/* Render source into text widget `tkpath` as one Tcl script (tags applied).
 * Returns malloc'd script; caller frees. */
char *trinket_md_script(const char *tkpath, const char *source);
/* Register trinket_md_render — call once after Tk_Init. */
void trinket_md_init(void);

/* Signal echo suppression: set around programmatic widget writes so the
 * widget's own -command does not bounce a signal back to the app. */
extern int g_suppress_sig;

#endif
