#include "../waxeye.h"
#include "../widgets.h"
#include <wx/wx.h>
#include <wx/collpane.h>

void waxeye_create_expander(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	(void)val; (void)len;
	wxWindow *parent = (wxWindow *)waxeye_current_sizer(sid);
	if (!parent) return;
	wxCollapsiblePane *cp = new wxCollapsiblePane(parent, wxID_ANY,
		wxEmptyString, wxDefaultPosition, wxDefaultSize,
		wxCP_NO_TLW_RESIZE);
	waxeye_node_add(sid, WTYPE_EXPANDER, nid, cp);
	waxeye_add_to_current_sizer(sid, cp, 1, 4, 4);
}

void waxeye_prop_expander(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	(void)type; (void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxCollapsiblePane *cp = (wxCollapsiblePane *)n->wxobj;
	switch (key) {
	case PROP_TEXT:
		cp->SetLabel(wxString::FromUTF8((const char *)val));
		break;
	case PROP_EXPANDED: {
	 wxString v = wxString::FromUTF8((const char *)val);
		cp->Collapse(v != "true");
		break;
	}
	case PROP_TOOLTIP:
		cp->SetToolTip(wxString::FromUTF8((const char *)val));
		break;
	default: break;
	}
}
