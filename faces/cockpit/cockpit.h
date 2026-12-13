#ifndef COCKPIT_H
#define COCKPIT_H

#include <stdint.h>
#include <stdbool.h>
#include "raylib.h"

#include "../../facade/src/broker/parse/opcodes.h"
#include "../../facade/src/face/face.h"
#include "../../facade/src/com/wire.h"

#define COCKPIT_MAX_WIDGETS   256
#define COCKPIT_MAX_CHILDREN  64
#define COCKPIT_MAX_PROPS     16
#define COCKPIT_MAX_STR       256

typedef struct {
	int32_t key;
	uint8_t type;
	union {
		int64_t i;
		double f;
		uint8_t b;
		char s[COCKPIT_MAX_STR];
	} val;
} CockpitProp;

typedef struct {
	uint32_t id;
	int32_t type;
	CockpitProp props[COCKPIT_MAX_PROPS];
	int prop_count;
	uint32_t children[COCKPIT_MAX_CHILDREN];
	int child_count;

	/* 3D panel-space geometry & tactile state */
	Rectangle panel_rect;   /* x, y relative to panel centre; +Y is down in layout */
	float extrusion;        /* physical Z depth protruding from panel front */
	float press_z;          /* smoothed Z offset on press/active */
	bool hovered;
	bool pressed;

	/* Screen-space label anchor — fixed view: projected once when layout
	 * or window size changes, not every frame (see plan.md). */
	float sx, sy;
	int projected;
} CockpitWidget;

typedef struct {
	CockpitWidget widgets[COCKPIT_MAX_WIDGETS];
	int count;
	uint32_t root_id;
} CockpitTree;

typedef struct {
	Color bg;
	Color chassis;
	Color panel;
	Color bezel;
	Color widget;
	Color widget_hover;
	Color widget_press;
	Color accent;
	Color text;
	Color text_dim;
	float font_size;
} CockpitTheme;

/* Theme owned by stylesheet.c — defaults + facade-kv overrides */
extern CockpitTheme cockpit_theme;

typedef struct {
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	CockpitTree *tree;
} CockpitCtx;

/* cockpit.c — flat tree storage (veneer.c pattern) */
void cockpit_tree_init(CockpitTree *tree);
CockpitWidget *cockpit_add(CockpitTree *tree, uint32_t id, int32_t type);
CockpitWidget *cockpit_find(CockpitTree *tree, uint32_t id);

void cockpit_set_str(CockpitWidget *w, int32_t key, const char *val);
void cockpit_set_int(CockpitWidget *w, int32_t key, int64_t val);
void cockpit_set_bool(CockpitWidget *w, int32_t key, uint8_t val);

const char *cockpit_get_str(const CockpitWidget *w, int32_t key, const char *def);
int64_t     cockpit_get_int(const CockpitWidget *w, int32_t key, int64_t def);
uint8_t     cockpit_get_bool(const CockpitWidget *w, int32_t key, uint8_t def);

/* stylesheet.c — facade-kv → CockpitTheme */
void cockpit_stylesheet_apply(uint8_t dialect, const char *content, uint32_t len);

/* widget.c — layout, 3D draw, input */
void cockpit_layout(CockpitTree *tree, float panel_w, float panel_h);
/* Project widget centres to screen once (fixed camera/panel). Call after
 * layout and whenever screen size changes — not per frame. */
void cockpit_project(CockpitTree *tree, Camera3D cam, Matrix panel_rot);
void cockpit_update_input(CockpitTree *tree, CockpitCtx *ctx,
                          Camera3D cam, Matrix panel_inv,
                          float panel_w, float panel_h);
/* 3D geometry — inside BeginMode3D */
void cockpit_draw(CockpitTree *tree, Camera3D cam, Matrix panel_rot,
                  Vector3 light_dir, float panel_w, float panel_h,
                  float panel_thick);
/* 2D labels — after EndMode3D; uses precomputed sx/sy */
void cockpit_draw_labels(CockpitTree *tree);

#endif
