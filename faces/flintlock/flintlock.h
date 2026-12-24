/* flintlock.h — FLTK face internal types (no FLTK includes here) */
#ifndef FLINTLOCK_H
#define FLINTLOCK_H

#include <cstdint>

extern "C" {
#include <facade/face.h>
#include <facade/opcodes.h>
#include <facade/wire.h>
}

#define FLINTLOCK_MAX_WIDGETS  256
#define FLINTLOCK_MAX_CHILDREN 64
#define FLINTLOCK_MAX_PROPS    24
#define FLINTLOCK_MAX_STR      256
#define FLINTLOCK_MAX_SURFACES 64
#define FLINTLOCK_MAX_WINDOWS  16

/* Bluesteel — built-in look. Light, not dark: bright blue-steel, honey
 * walnut, brass furniture, parchment ground. Think a polished flintlock
 * rifle stock in daylight, not a black-tactical gun. */
#define FLINTLOCK_COL_BG          0xe4e0d6u /* parchment ground */
#define FLINTLOCK_COL_SURFACE     0xf2eee6u /* raised panel */
#define FLINTLOCK_COL_STEEL       0x8a9babu /* blue-steel mid (chrome) */
#define FLINTLOCK_COL_STEEL_HI    0xb0c0ccu /* raised steel (buttons) */
#define FLINTLOCK_COL_WALNUT      0xa67c52u /* honey walnut (status) */
#define FLINTLOCK_COL_BRASS       0xb8860bu /* brass accents / links */
#define FLINTLOCK_COL_TEXT        0x2a3540u /* dark blue-steel ink */
#define FLINTLOCK_COL_TEXT_DIM    0x6b7c8au /* muted ink */

/* Opaque FLTK pointer — widget.cpp owns the cast to Fl_Widget*. */
struct FlintlockWidgetFl;

typedef struct {
	uint32_t id;
	int32_t  type;
	struct {
		int32_t key;
		uint8_t type;
		union {
			int64_t i;
			double  f;
			uint8_t b;
			char    s[FLINTLOCK_MAX_STR];
		} val;
	} props[FLINTLOCK_MAX_PROPS];
	int      prop_count;
	uint32_t children[FLINTLOCK_MAX_CHILDREN];
	int      child_count;
	FlintlockWidgetFl *fl;
} FlintlockWidget;

typedef struct {
	FlintlockWidget widgets[FLINTLOCK_MAX_WIDGETS];
	int         count;
	uint32_t    root_id;
} FlintlockTree;

typedef struct {
	uint16_t session_id; /* Topology A pair key */
	uint16_t id;
	void    *windows[FLINTLOCK_MAX_WINDOWS]; /* Fl_Double_Window* */
	int      window_count;
	void    *active_window;
	FlintlockTree tree;
	void    *style; /* facade_stylesheet_t* applied last, or NULL */
	facade_face_conn_t *face;
	uint8_t  pending_dialect;
	char    *pending_style;
	uint32_t pending_style_len;
	int      tree_ready;
	int      rebuilding;
	/* User zoom (Ctrl+wheel): scale over stylesheet base font_size.
	 * In-process only — does not survive CMD_SWITCH_FACE. */
	float    zoom;
	float    applied_zoom; /* last zoom painted; ratio-walk from this */
	int      base_font_size;
} FlintlockSurface;

void        flintlock_tree_init(FlintlockTree *tree);
FlintlockWidget *flintlock_add(FlintlockTree *tree, uint32_t id, int32_t type);
FlintlockWidget *flintlock_find(FlintlockTree *tree, uint32_t id);

void        flintlock_set_str(FlintlockWidget *w, int32_t key, const char *val);
void        flintlock_set_int(FlintlockWidget *w, int32_t key, int64_t val);
void        flintlock_set_bool(FlintlockWidget *w, int32_t key, uint8_t val);

const char *flintlock_get_str(const FlintlockWidget *w, int32_t key, const char *def);
int64_t     flintlock_get_int(const FlintlockWidget *w, int32_t key, int64_t def);
uint8_t     flintlock_get_bool(const FlintlockWidget *w, int32_t key, uint8_t def);

typedef struct {
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	FlintlockSurface *surface;
} FlintlockCtx;

void flintlock_stylesheet_apply(FlintlockSurface *surf, uint8_t dialect,
                            const char *content, uint32_t len);
void flintlock_zoom_apply(FlintlockSurface *surf);
void flintlock_zoom_step(FlintlockSurface *surf, int dir);

#endif /* FLINTLOCK_H */
