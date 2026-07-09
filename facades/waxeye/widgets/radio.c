#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/radiobut.h>

void waxeye_create_radio(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len) {
	wxString label;
	if (val && len > 0)
		label = wxString::FromUTF8((const char *)val, len);
	wxRadioButton *rb = new wxRadioButton(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, label);
	waxeye_node_add(sid, WTYPE_RADIOBUTTON, nid, rb);
	waxeye_add_to_current_sizer(sid, rb, 0, 4, 2);
}

void waxeye_prop_radio(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxRadioButton *rb = (wxRadioButton *)n->wxobj;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING)
			rb->SetLabel(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_CHECKED:
		if (type == TAG_BOOL)
			rb->SetValue(*(uint8_t *)val != 0);
		break;
	case PROP_TOOLTIP:
		if (type == TAG_STRING)
			rb->SetToolTip(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
