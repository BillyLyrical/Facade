#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/gauge.h>

void waxeye_create_progressbar(uint16_t sid, uint32_t nid,
                               const void *val, uint16_t len) {
	wxGauge *gauge = new wxGauge(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, 100);
	waxeye_node_add(sid, WTYPE_GAUGE, nid, gauge);
	waxeye_add_to_current_sizer(sid, gauge, 0, 4, 2);
}

void waxeye_prop_progressbar(uint16_t sid, uint32_t nid, int32_t key,
                             uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxGauge *gauge = (wxGauge *)n->wxobj;

	switch (key) {
	case PROP_VALUE:
		if (type == TAG_INT)
			gauge->SetValue(*(int32_t *)val);
		else if (type == TAG_FLOAT)
			gauge->SetValue((int)(*(double *)val));
		break;
	case PROP_MAX:
		if (type == TAG_INT)
			gauge->SetRange(*(int32_t *)val);
		break;
	}
}
