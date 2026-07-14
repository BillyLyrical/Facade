#include "../waxeye.h"
#include "../widgets.h"
#include <wx/wx.h>
#include <wx/textctrl.h>

void waxeye_create_markdown(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	(void)val; (void)len;
	wxWindow *parent = (wxWindow *)waxeye_current_sizer(sid);
	if (!parent) return;
	wxTextCtrl *tc = new wxTextCtrl(parent, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxDefaultSize,
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
	waxeye_node_add(sid, WTYPE_MARKDOWN, nid, tc);
	waxeye_add_to_current_sizer(sid, tc, 1, 4, 4);
}

void waxeye_prop_markdown(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	(void)type; (void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxTextCtrl *tc = (wxTextCtrl *)n->wxobj;
	switch (key) {
	case PROP_TEXT:
		tc->SetValue(wxString::FromUTF8((const char *)val));
		break;
	case PROP_TOOLTIP:
		tc->SetToolTip(wxString::FromUTF8((const char *)val));
		break;
	default: break;
	}
}
