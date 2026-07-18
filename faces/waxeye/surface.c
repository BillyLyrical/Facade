#include "waxeye.h"
#include <wx/wx.h>
#include <wx/frame.h>
#include <wx/panel.h>
#include <wx/sizer.h>

waxeye_t g_waxeye;

waxeye_t *waxeye_global(void) { return &g_waxeye; }

void waxeye_surface_create(uint16_t sid) {
	if (sid >= 64) return;
	waxeye_surface_t *s = &g_waxeye.surfaces[sid];
	memset(s, 0, sizeof(*s));
	s->next_node_id = 1;
	g_waxeye.surface_count++;
}

void waxeye_surface_destroy(uint16_t sid) {
	if (sid >= 64) return;
	waxeye_surface_t *s = &g_waxeye.surfaces[sid];
	if (s->frame) {
		((wxFrame *)s->frame)->Destroy();
		s->frame = NULL;
	}
	s->panel = NULL;
	s->sizer = NULL;
	s->menubar = NULL;
	s->toolbar = NULL;
	s->statusbar = NULL;
	s->node_count = 0;
	g_waxeye.surface_count--;
}

waxeye_surface_t *waxeye_surface_get(uint16_t sid) {
	if (sid >= 64) return NULL;
	return &g_waxeye.surfaces[sid];
}

void waxeye_node_add(uint16_t sid, waxeye_wtype_t type,
                     uint32_t nid, void *wxobj) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (!s || s->node_count >= WAXEYE_MAX_NODES) return;
	waxeye_node_t *n = &s->nodes[s->node_count++];
	n->wxobj = wxobj;
	n->type = type;
	n->node_id = nid;
	n->prop_applied = 0;
}

waxeye_node_t *waxeye_node_get(uint16_t sid, uint32_t nid) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (!s) return NULL;
	for (uint32_t i = 0; i < s->node_count; i++) {
		if (s->nodes[i].node_id == nid)
			return &s->nodes[i];
	}
	return NULL;
}

void waxeye_push_sizer(uint16_t sid, void *sizer) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (!s) return;
	/* Simple stack: repurpose sizer pointer chain */
	s->sizer = sizer;
}

void *waxeye_pop_sizer(uint16_t sid) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (!s) return NULL;
	void *old = s->sizer;
	return old;
}

void *waxeye_current_sizer(uint16_t sid) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	return s ? s->sizer : NULL;
}

void waxeye_add_to_current_sizer(uint16_t sid, void *wxobj,
                                 int expand, int hp, int vp) {
	wxSizer *sizer = (wxSizer *)waxeye_current_sizer(sid);
	if (!sizer || !wxobj) return;
	wxWindow *win = (wxWindow *)wxobj;
	int flags = 0;
	if (expand) flags |= wxEXPAND;
	flags |= wxALL;
	sizer->Add(win, 0, flags, wxBorder(hp));
}
