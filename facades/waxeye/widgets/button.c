#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/button.h>

static waxeye_surface_t *get_surface(uint16_t sid) {
	return waxeye_surface_get(sid);
}

void waxeye_create_button(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len) {
	wxString label;
	if (val && len > 0)
		label = wxString::FromUTF8((const char *)val, len);
	wxButton *btn = new wxButton(
		(wxWindow *)get_surface(sid)->panel,
		wxID_ANY, label);
	waxeye_node_add(sid, WTYPE_BUTTON, nid, btn);
	waxeye_add_to_current_sizer(sid, btn, 0, 4, 2);
}

void waxeye_prop_button(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxButton *btn = (wxButton *)n->wxobj;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING)
			btn->SetLabel(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_TOOLTIP:
		if (type == TAG_STRING)
			btn->SetToolTip(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
