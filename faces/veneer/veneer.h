#ifndef VENEER_H
#define VENEER_H

#include <gtk/gtk.h>
#include <stdint.h>
#include <facade/opcodes.h>
#include <facade/face.h>
#include <facade/wire.h>

#define VENEER_MAX_WIDGETS 256
#define VENEER_MAX_CHILDREN 64
#define VENEER_MAX_PROPS 16
#define VENEER_MAX_STR 256
#define VENEER_MAX_SURFACES 64
#define VENEER_MAX_WINDOWS 16

typedef struct {
	uint32_t id;
	int32_t type;
	struct {
		int32_t key;
		uint8_t type;
		union { int64_t i; double f; uint8_t b; char s[VENEER_MAX_STR]; } val;
	} props[VENEER_MAX_PROPS];
	int prop_count;
	uint32_t children[VENEER_MAX_CHILDREN];
	int child_count;
	GtkWidget *gtk;
} VeneerWidget;

typedef struct {
	VeneerWidget widgets[VENEER_MAX_WIDGETS];
	int count;
	uint32_t root_id;
} VeneerTree;

typedef struct {
	uint16_t session_id;  /* Topology A: pair key */
	uint16_t id;          /* session-local surface index */
	GtkWidget *windows[VENEER_MAX_WINDOWS];
	int window_count;
	GtkWidget *active_window;
	VeneerTree tree;
	GtkCssProvider *css_provider;
	facade_face_conn_t *face;
	uint16_t surface_id;
	uint8_t  pending_dialect;
	char    *pending_style;
	uint32_t pending_style_len;
	int tree_ready;
	int rebuilding;
	/* Window geometry saved across REPLACE rebuild (language flip etc.)
	 * so gtk_window_new does not recenter. */
	int geom_valid;
	int geom_x, geom_y, geom_w, geom_h;
	/* User zoom (Ctrl+wheel): scale over stylesheet base font_size.
	 * In-process only — does not survive CMD_SWITCH_FACE. */
	float zoom;
	int   base_font_size;
	GtkCssProvider *zoom_provider;
} VeneerSurface;

void veneer_tree_init(VeneerTree *tree);
VeneerWidget *veneer_add(VeneerTree *tree, uint32_t id, int32_t type);
VeneerWidget *veneer_find(VeneerTree *tree, uint32_t id);

void veneer_set_str(VeneerWidget *w, int32_t key, const char *val);
void veneer_set_int(VeneerWidget *w, int32_t key, int64_t val);
void veneer_set_bool(VeneerWidget *w, int32_t key, uint8_t val);

const char *veneer_get_str(const VeneerWidget *w, int32_t key, const char *def);
int64_t      veneer_get_int(const VeneerWidget *w, int32_t key, int64_t def);
uint8_t      veneer_get_bool(const VeneerWidget *w, int32_t key, uint8_t def);

typedef struct {
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	VeneerSurface *surface;
} VeneerCtx;

void widget_build_tree(VeneerCtx *ctx);
void veneer_stylesheet_apply(VeneerSurface *surf, uint8_t dialect,
                             const char *content, uint32_t len);
void veneer_zoom_apply(VeneerSurface *surf);
void veneer_zoom_step(VeneerSurface *surf, int dir);

typedef struct {
	char *source_text;
	int editing;
	VeneerTree *tree;
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	uint32_t widget_id;
} MdWidgetData;

void md_render(GtkTextBuffer *buf, const char *source);

#endif
