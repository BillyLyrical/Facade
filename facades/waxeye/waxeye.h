#ifndef WAXEYE_H
#define WAXEYE_H

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
#include "../../masque/src/face/face.h"
#include "../../masque/src/masqued/parse/opcodes.h"
#ifdef __cplusplus
}
#endif

#define WAXEYE_MAX_NODES 1024

typedef enum {
	WTYPE_NONE,
	WTYPE_FRAME,
	WTYPE_PANEL,
	WTYPE_BOXSIZER,
	WTYPE_STATICTEXT,
	WTYPE_BUTTON,
	WTYPE_TEXTCTRL,
	WTYPE_CHECKBOX,
	WTYPE_RADIOBUTTON,
	WTYPE_COMBOBOX,
	WTYPE_GAUGE,
	WTYPE_SLIDER,
	WTYPE_SPINCTRL,
	WTYPE_HYPERLINK,
	WTYPE_STATICBITMAP,
	WTYPE_STATICLINE,
	WTYPE_SCROLLED,
	WTYPE_NOTEBOOK,
	WTYPE_GRID,
	WTYPE_MENUBAR,
	WTYPE_MENU,
	WTYPE_MENUITEM,
	WTYPE_TOOLBAR,
	WTYPE_STATUSBAR,
	WTYPE_FILEPICKER,
	WTYPE_DIALOG,
	WTYPE_EMOJI,
	WTYPE_TITLE,
	WTYPE_EXPANDER,
	WTYPE_MARKDOWN,
} waxeye_wtype_t;

typedef struct {
	void           *wxobj;
	waxeye_wtype_t  type;
	uint32_t        node_id;
	int             prop_applied;
} waxeye_node_t;

typedef struct {
	void           *frame;
	void           *panel;
	void           *sizer;
	void           *menubar;
	void           *toolbar;
	void           *statusbar;
	waxeye_node_t   nodes[WAXEYE_MAX_NODES];
	uint32_t        node_count;
	uint32_t        next_node_id;
	void           *surface_data;
} waxeye_surface_t;

typedef struct {
	masque_face_conn_t *face;
	waxeye_surface_t    surfaces[64];
	uint32_t            surface_count;
	void               *wxapp;
	void               *timer;
} waxeye_t;

waxeye_t *waxeye_global(void);

void waxeye_surface_create(uint16_t surface_id);
void waxeye_surface_destroy(uint16_t surface_id);
waxeye_surface_t *waxeye_surface_get(uint16_t surface_id);

void waxeye_node_add(uint16_t surface_id, waxeye_wtype_t type,
                     uint32_t node_id, void *wxobj);
waxeye_node_t *waxeye_node_get(uint16_t surface_id, uint32_t node_id);

void waxeye_push_sizer(uint16_t surface_id, void *sizer);
void *waxeye_pop_sizer(uint16_t surface_id);
void *waxeye_current_sizer(uint16_t surface_id);

void waxeye_add_to_current_sizer(uint16_t surface_id, void *wxobj,
                                 int expand, int hpadding, int vpadding);

#endif
