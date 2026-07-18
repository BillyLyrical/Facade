#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/statbmp.h>
#include <wx/image.h>

void waxeye_create_image(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len) {
	wxStaticBitmap *bmp = new wxStaticBitmap(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, wxNullBitmap);
	waxeye_node_add(sid, WTYPE_STATICBITMAP, nid, bmp);
	waxeye_add_to_current_sizer(sid, bmp, 0, 4, 2);
}

void waxeye_prop_image(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxStaticBitmap *bmp = (wxStaticBitmap *)n->wxobj;

	switch (key) {
	case PROP_URI:
		if (type == TAG_STRING) {
			wxString path = wxString::FromUTF8((const char *)val, len);
			wxImage img(path);
			if (img.IsOk())
				bmp->SetBitmap(wxBitmap(img));
		}
		break;
	}
}
