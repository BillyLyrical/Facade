#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/combobox.h>
#include <wx/tokenzr.h>

void waxeye_create_combobox(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	wxComboBox *cb = new wxComboBox(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, wxT(""), wxDefaultPosition, wxDefaultSize,
		0, NULL, wxCB_DROPDOWN);
	waxeye_node_add(sid, WTYPE_COMBOBOX, nid, cb);
	waxeye_add_to_current_sizer(sid, cb, 0, 4, 2);
}

void waxeye_prop_combobox(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxComboBox *cb = (wxComboBox *)n->wxobj;

	switch (key) {
	case PROP_OPTIONS:
		if (type == TAG_STRING) {
			cb->Clear();
			wxString opts = wxString::FromUTF8((const char *)val, len);
			wxStringTokenizer tk(opts, wxT(","));
			while (tk.HasMoreTokens())
				cb->Append(tk.GetNextToken());
		}
		break;
	case PROP_VALUE:
		if (type == TAG_STRING)
			cb->SetValue(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_SELECTED:
		if (type == TAG_INT)
			cb->SetSelection(*(int32_t *)val);
		break;
	case PROP_TOOLTIP:
		if (type == TAG_STRING)
			cb->SetToolTip(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
