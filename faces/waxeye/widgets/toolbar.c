#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/toolbar.h>

void waxeye_create_toolbar(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (!s || !s->frame) return;
	wxFrame *frame = (wxFrame *)s->frame;
	wxToolBar *tb = frame->CreateToolBar();
	s->toolbar = tb;
	waxeye_node_add(sid, WTYPE_TOOLBAR, nid, tb);
}

void waxeye_prop_toolbar(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len) {
	(void)sid; (void)nid; (void)key; (void)type; (void)val; (void)len;
}

void waxeye_create_toolitem(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	waxeye_node_add(sid, WTYPE_NONE, nid, NULL);
}

void waxeye_prop_toolitem(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	(void)sid; (void)nid; (void)key; (void)type; (void)val; (void)len;
}

void waxeye_create_statusbar(uint16_t sid, uint32_t nid,
                             const void *val, uint16_t len) {
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (!s || !s->frame) return;
	wxFrame *frame = (wxFrame *)s->frame;
	wxStatusBar *sb = frame->CreateStatusBar();
	s->statusbar = sb;
	waxeye_node_add(sid, WTYPE_STATUSBAR, nid, sb);
}

void waxeye_prop_statusbar(uint16_t sid, uint32_t nid, int32_t key,
                           uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxStatusBar *sb = (wxStatusBar *)n->wxobj;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING)
			sb->SetStatusText(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
