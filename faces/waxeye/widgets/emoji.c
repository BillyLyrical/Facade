#include "../waxeye.h"
#include "../widgets.h"
#include <wx/wx.h>
#include <wx/stattext.h>

void waxeye_create_emoji(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len) {
	(void)val; (void)len;
	wxWindow *parent = (wxWindow *)waxeye_current_sizer(sid);
	if (!parent) return;
	wxStaticText *st = new wxStaticText(parent, wxID_ANY, wxEmptyString);
	waxeye_node_add(sid, WTYPE_EMOJI, nid, st);
	waxeye_add_to_current_sizer(sid, st, 0, 4, 4);
}

void waxeye_prop_emoji(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len) {
	(void)type; (void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxStaticText *st = (wxStaticText *)n->wxobj;
	switch (key) {
	case PROP_CHAR:
		st->SetLabel(wxString::FromUTF8((const char *)val));
		break;
	case PROP_SIZE: {
		int sz = wxAtoi(wxString::FromUTF8((const char *)val));
		wxFont f = st->GetFont();
		f.SetPointSize(sz);
		st->SetFont(f);
		break;
	}
	case PROP_COLOUR: {
		wxColour c(wxString::FromUTF8((const char *)val));
		if (c.IsOk()) st->SetForegroundColour(c);
		break;
	}
	case PROP_TOOLTIP:
		st->SetToolTip(wxString::FromUTF8((const char *)val));
		break;
	default: break;
	}
}
