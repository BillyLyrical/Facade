#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/gtk/scrolwin.h>
#include <wx/sizer.h>

void waxeye_create_scrolled(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	(void)val; (void)len;
	wxScrolledWindow *sw = new wxScrolledWindow(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, wxDefaultPosition, wxDefaultSize,
		wxVSCROLL | wxHSCROLL);
	sw->SetScrollRate(10, 10);
	wxBoxSizer *inner = new wxBoxSizer(wxVERTICAL);
	sw->SetSizer(inner);
	waxeye_node_add(sid, WTYPE_SCROLLED, nid, sw);
	waxeye_add_to_current_sizer(sid, sw, 1, 0, 0);
}

void waxeye_prop_scrolled(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	(void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxScrolledWindow *sw = (wxScrolledWindow *)n->wxobj;

	int px = 0, py = 0;
	sw->GetScrollPixelsPerUnit(&px, &py);

	switch (key) {
	case PROP_H_SCROLL:
		if (type == TAG_BOOL)
			sw->SetScrollRate(*(uint8_t *)val ? 10 : 0, py);
		break;
	case PROP_V_SCROLL:
		if (type == TAG_BOOL)
			sw->SetScrollRate(px, *(uint8_t *)val ? 10 : 0);
		break;
	}
}
