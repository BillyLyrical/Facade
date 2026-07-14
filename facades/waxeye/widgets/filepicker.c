#include "../waxeye.h"
#include "../widgets.h"
#include <wx/wx.h>
#include <wx/filectrl.h>

void waxeye_create_filepicker(uint16_t sid, uint32_t nid,
                              const void *val, uint16_t len) {
	(void)val; (void)len;
	wxWindow *parent = (wxWindow *)waxeye_current_sizer(sid);
	if (!parent) return;
	wxFileCtrl *fc = new wxFileCtrl(parent, wxID_ANY, wxEmptyString,
		wxEmptyString, wxEmptyString,
		wxFD_OPEN | wxFD_FILE_MUST_EXIST);
	waxeye_node_add(sid, WTYPE_FILEPICKER, nid, fc);
	waxeye_add_to_current_sizer(sid, fc, 0, 4, 4);
}

void waxeye_prop_filepicker(uint16_t sid, uint32_t nid, int32_t key,
                            uint8_t type, const void *val, uint16_t len) {
	(void)type; (void)len;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxFileCtrl *fc = (wxFileCtrl *)n->wxobj;
	switch (key) {
	case PROP_TOOLTIP:
		fc->SetToolTip(wxString::FromUTF8((const char *)val));
		break;
	default: break;
	}
}
