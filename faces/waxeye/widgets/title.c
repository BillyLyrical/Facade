#include "../waxeye.h"
#include "../widgets.h"
#include <wx/wx.h>
#include <wx/stattext.h>

void waxeye_create_title(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len) {
	(void)val; (void)len;
	wxWindow *parent = (wxWindow *)waxeye_current_sizer(sid);
	if (!parent) return;
	wxStaticText *st = new wxStaticText(parent, wxID_ANY, wxEmptyString);
	waxeye_node_add(sid, WTYPE_TITLE, nid, st);
	waxeye_add_to_current_sizer(sid, st, 0, 4, 4);
}

void waxeye_prop_title(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len) {
	(void)type; (void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxStaticText *st = (wxStaticText *)n->wxobj;
	switch (key) {
	case PROP_TEXT:
		st->SetLabel(wxString::FromUTF8((const char *)val));
		break;
	case PROP_SIZE: {
		int sz = wxAtoi(wxString::FromUTF8((const char *)val));
		wxFont f = st->GetFont();
		f.SetPointSize(sz);
		st->SetFont(f);
		break;
	}
	case PROP_FONT: {
		wxString fontname = wxString::FromUTF8((const char *)val);
		wxFont f = st->GetFont();
		if (fontname == "mono" || fontname == "led" || fontname == "pixel")
			f.SetFamily(wxFONTFAMILY_TELETYPE);
		else if (fontname == "serif")
			f.SetFamily(wxFONTFAMILY_ROMAN);
		else
			f.SetFamily(wxFONTFAMILY_SWISS);
		st->SetFont(f);
		break;
	}
	case PROP_STYLE: {
		wxString s = wxString::FromUTF8((const char *)val);
		wxFont f = st->GetFont();
		if (s == "bold" || s == "bold-italic")
			f.MakeBold();
		if (s == "italic" || s == "bold-italic")
			f.MakeItalic();
		st->SetFont(f);
		break;
	}
	case PROP_COLOUR: {
		wxColour c(wxString::FromUTF8((const char *)val));
		if (c.IsOk()) st->SetForegroundColour(c);
		break;
	}
	case PROP_BG_COLOUR: {
		wxColour c(wxString::FromUTF8((const char *)val));
		if (c.IsOk()) st->SetBackgroundColour(c);
		break;
	}
	case PROP_ALIGN: {
		wxString a = wxString::FromUTF8((const char *)val);
		/* wxStaticText alignment via window style — simplified */
		(void)a;
		break;
	}
	default: break;
	}
}
