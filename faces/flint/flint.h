/* flint.h — FLTK face internal types (no FLTK includes here) */
#ifndef FLINT_H
#define FLINT_H

#include <cstdint>

extern "C" {
#include <facade/face.h>
#include <facade/opcodes.h>
#include <facade/wire.h>
}

#define FLINT_MAX_WIDGETS  256
#define FLINT_MAX_CHILDREN 64
#define FLINT_MAX_PROPS    24
#define FLINT_MAX_STR      256
#define FLINT_MAX_SURFACES 64
#define FLINT_MAX_WINDOWS  16

/* Opaque FLTK pointer — widget.cpp owns the cast to Fl_Widget*. */
struct FlintWidgetFl;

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
			char    s[FLINT_MAX_STR];
		} val;
	} props[FLINT_MAX_PROPS];
	int      prop_count;
	uint32_t children[FLINT_MAX_CHILDREN];
	int      child_count;
	FlintWidgetFl *fl;
} FlintWidget;

typedef struct {
	FlintWidget widgets[FLINT_MAX_WIDGETS];
	int         count;
	uint32_t    root_id;
} FlintTree;

typedef struct {
	uint16_t session_id; /* Topology A pair key */
	uint16_t id;
	void    *windows[FLINT_MAX_WINDOWS]; /* Fl_Double_Window* */
	int      window_count;
	void    *active_window;
	FlintTree tree;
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
} FlintSurface;

void        flint_tree_init(FlintTree *tree);
FlintWidget *flint_add(FlintTree *tree, uint32_t id, int32_t type);
FlintWidget *flint_find(FlintTree *tree, uint32_t id);

void        flint_set_str(FlintWidget *w, int32_t key, const char *val);
void        flint_set_int(FlintWidget *w, int32_t key, int64_t val);
void        flint_set_bool(FlintWidget *w, int32_t key, uint8_t val);

const char *flint_get_str(const FlintWidget *w, int32_t key, const char *def);
int64_t     flint_get_int(const FlintWidget *w, int32_t key, int64_t def);
uint8_t     flint_get_bool(const FlintWidget *w, int32_t key, uint8_t def);

typedef struct {
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	FlintSurface *surface;
} FlintCtx;

void flint_stylesheet_apply(FlintSurface *surf, uint8_t dialect,
                            const char *content, uint32_t len);
void flint_zoom_apply(FlintSurface *surf);
void flint_zoom_step(FlintSurface *surf, int dir);

#endif /* FLINT_H */
