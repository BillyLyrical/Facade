#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/slider.h>

void waxeye_create_slider(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len) {
	wxSlider *slider = new wxSlider(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, 0, 0, 100);
	waxeye_node_add(sid, WTYPE_SLIDER, nid, slider);
	waxeye_add_to_current_sizer(sid, slider, 0, 4, 2);
}

void waxeye_prop_slider(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxSlider *slider = (wxSlider *)n->wxobj;

	switch (key) {
	case PROP_VALUE:
		if (type == TAG_INT)
			slider->SetValue(*(int32_t *)val);
		break;
	case PROP_MIN:
		if (type == TAG_INT)
			slider->SetMin(*(int32_t *)val);
		break;
	case PROP_MAX:
		if (type == TAG_INT)
			slider->SetMax(*(int32_t *)val);
		break;
	case PROP_ORIENTATION:
		if (type == TAG_STRING) {
			const char *s = (const char *)val;
			if (len == 4 && memcmp(s, "horiz", 4) == 0)
				slider->SetWindowStyleFlag(wxSL_HORIZONTAL);
			else
				slider->SetWindowStyleFlag(wxSL_VERTICAL);
		}
		break;
	}
}
