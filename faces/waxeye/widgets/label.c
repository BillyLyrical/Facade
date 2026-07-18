#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/stattext.h>

void waxeye_create_label(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len) {
	wxString text;
	if (val && len > 0)
		text = wxString::FromUTF8((const char *)val, len);
	wxStaticText *label = new wxStaticText(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, text);
	waxeye_node_add(sid, WTYPE_STATICTEXT, nid, label);
	waxeye_add_to_current_sizer(sid, label, 0, 4, 2);
}

void waxeye_prop_label(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxStaticText *label = (wxStaticText *)n->wxobj;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING)
			label->SetLabel(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_TOOLTIP:
		if (type == TAG_STRING)
			label->SetToolTip(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
