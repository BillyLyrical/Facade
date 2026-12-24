#ifndef PEWTER_H
#define PEWTER_H

#include <stdint.h>
#include <stddef.h>
#include <facade/opcodes.h>
#include <facade/face.h>
#include <facade/wire.h>
#include <newt.h>

#define PEW_MAX_WIDGETS  256
#define PEW_MAX_CHILDREN 64
#define PEW_MAX_PROPS    16
#define PEW_MAX_STR      256
#define PEW_MAX_SURFACES 32
#define PEW_MAX_BINDS    8

/* ── widget model (veneer/trinket mirror) ── */

typedef struct {
	int32_t key;
	uint8_t type;
	union {
		int64_t i;
		double  f;
		uint8_t b;
		char   *s; /* heap — wire strings (docs bodies) exceed a fixed slot */
	} val;
} PewProp;

typedef struct {
	int32_t  pkey;
	uint8_t  btype;
	char     var[PEW_MAX_STR];
} PewBind;

typedef struct {
	uint32_t id;
	int32_t  type;
	PewProp  props[PEW_MAX_PROPS];
	int      prop_count;
	uint32_t children[PEW_MAX_CHILDREN];
	int      child_count;
	PewBind  binds[PEW_MAX_BINDS];
	int      bind_count;
	newtComponent co;      /* live newt handle, NULL if not created */
	int      x, y, w, h;   /* laid-out rect (cells) */
	int      visible;
} PewWidget;

typedef struct {
	PewWidget widgets[PEW_MAX_WIDGETS];
	int count;
	uint32_t root_id;
} PewTree;

typedef struct {
	uint16_t session_id; /* Topology A: key by (session, surface) */
	uint16_t id;
	PewTree  tree;
	int      tree_ready;
	int      rebuilding;
	int      need_ready; /* FACE_READY once after the form is placed */
	char     title[PEW_MAX_STR];
	facade_face_conn_t *face;
} PewSurface;

void pew_tree_init(PewTree *tree);
PewWidget *pew_add(PewTree *tree, uint32_t id, int32_t type);
PewWidget *pew_find(PewTree *tree, uint32_t id);

void pew_set_str(PewWidget *w, int32_t key, const char *val);
/* Wire strings are length-prefixed, not NUL-terminated. */
void pew_set_str_n(PewWidget *w, int32_t key, const void *val, size_t len);
void pew_set_int(PewWidget *w, int32_t key, int64_t val);
void pew_set_bool(PewWidget *w, int32_t key, uint8_t val);

const char *pew_get_str(const PewWidget *w, int32_t key, const char *def);
int64_t     pew_get_int(const PewWidget *w, int32_t key, int64_t def);
uint8_t     pew_get_bool(const PewWidget *w, int32_t key, uint8_t def);
PewProp    *pew_get_prop(PewWidget *w, int32_t key);

void pew_add_bind(PewWidget *w, int32_t pkey, uint8_t btype, const char *var);
PewWidget *pew_find_bound(PewTree *tree, const char *var, int32_t *pkey_out);

typedef struct {
	facade_face_conn_t *face;
	uint16_t session_id;
	uint16_t surface_id;
	PewSurface *surface;
} PewCtx;

/* ── widget build ── */

/* Destroy live newt components for this surface (not the model). */
void widget_teardown(PewSurface *surf);
/* Create/place newt widgets for the surface into `form`. */
void widget_build_tree(PewCtx *ctx, newtComponent form);
/* Apply one var update to any bound widget; redraw if anything moved. */
void widget_apply_var(PewSurface *surf, const char *var, uint8_t type,
                      const void *val, uint16_t len);
/* Refresh a single widget's display from its props (value/text). */
void widget_refresh(PewWidget *w);

/* ── shared state (main.c) ── */

extern facade_face_conn_t *g_face;
extern uint32_t g_session_id;
extern int g_suppress_sig;

/* Send helpers keyed by the active widget's surface. */
void pew_signal_str(PewSurface *surf, const char *name, const char *val);
void pew_var_str(PewSurface *surf, const char *var, const char *val);
void pew_on_redraw(void (*fn)(void));
void pew_request_redraw(void);

#endif
