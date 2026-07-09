#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/hyperlink.h>

void waxeye_create_link(uint16_t sid, uint32_t nid,
                        const void *val, uint16_t len) {
	wxString label;
	if (val && len > 0)
		label = wxString::FromUTF8((const char *)val, len);
	wxHyperlinkCtrl *link = new wxHyperlinkCtrl(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, label, wxT(""));
	waxeye_node_add(sid, WTYPE_HYPERLINK, nid, link);
	waxeye_add_to_current_sizer(sid, link, 0, 4, 2);
}

void waxeye_prop_link(uint16_t sid, uint32_t nid, int32_t key,
                      uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxHyperlinkCtrl *link = (wxHyperlinkCtrl *)n->wxobj;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING)
			link->SetLabel(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_TARGET_URL:
		if (type == TAG_STRING)
			link->SetURL(wxString::FromUTF8((const char *)val, len));
		break;
	}
}
