#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/checkbox.h>

void waxeye_create_checkbox(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	wxString label;
	if (val && len > 0)
		label = wxString::FromUTF8((const char *)val, len);
	wxCheckBox *cb = new wxCheckBox(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, label);
	waxeye_node_add(sid, WTYPE_CHECKBOX, nid, cb);
	waxeye_add_to_current_sizer(sid, cb, 0, 4, 2);
}

void waxeye_prop_checkbox(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxCheckBox *cb = (wxCheckBox *)n->wxobj;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING)
			cb->SetLabel(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_CHECKED:
		if (type == TAG_BOOL)
			cb->SetValue(*(uint8_t *)val != 0);
		break;
	case PROP_TOOLTIP:
		if (type == TAG_STRING)
			cb->SetToolTip(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
