#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/textctrl.h>

void waxeye_create_entry(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len) {
	long style = wxTE_PROCESS_ENTER;
	wxString valstr;
	if (val && len > 0)
		valstr = wxString::FromUTF8((const char *)val, len);
	wxTextCtrl *tc = new wxTextCtrl(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, valstr, wxDefaultPosition, wxDefaultSize, style);
	waxeye_node_add(sid, WTYPE_TEXTCTRL, nid, tc);
	waxeye_add_to_current_sizer(sid, tc, 0, 4, 2);
}

void waxeye_prop_entry(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxTextCtrl *tc = (wxTextCtrl *)n->wxobj;

	switch (key) {
	case PROP_VALUE:
		if (type == TAG_STRING)
			tc->SetValue(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_PLACEHOLDER:
		if (type == TAG_STRING)
			tc->SetHint(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_PASSWORD:
		if (type == TAG_BOOL && *(uint8_t *)val)
			tc->SetWindowStyleFlag(tc->GetWindowStyleFlag() | wxTE_PASSWORD);
		break;
	case PROP_TOOLTIP:
		if (type == TAG_STRING)
			tc->SetToolTip(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
