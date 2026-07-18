#include "../waxeye.h"
#include "../widgets.h"
#include <wx/wx.h>
#include <wx/dialog.h>

void waxeye_create_dialog(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len) {
	(void)val; (void)len;
	wxWindow *parent = (wxWindow *)waxeye_current_sizer(sid);
	if (!parent) {
		wxFrame *frame = (wxFrame *)waxeye_surface_get(sid)->frame;
		if (frame) parent = frame;
	}
	if (!parent) return;
	wxDialog *dlg = new wxDialog(parent, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	waxeye_node_add(sid, WTYPE_DIALOG, nid, dlg);
}

void waxeye_prop_dialog(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len) {
	(void)type; (void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxDialog *dlg = (wxDialog *)n->wxobj;
	switch (key) {
	case PROP_TITLE:
		dlg->SetTitle(wxString::FromUTF8((const char *)val));
		break;
	case PROP_WIDTH:
		dlg->SetSize(wxAtoi(wxString::FromUTF8((const char *)val)), -1);
		break;
	case PROP_HEIGHT:
		dlg->SetSize(-1, wxAtoi(wxString::FromUTF8((const char *)val)));
		break;
	default: break;
	}
}
