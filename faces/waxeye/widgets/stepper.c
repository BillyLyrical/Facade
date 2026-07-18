#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/spinctrl.h>

void waxeye_create_stepper(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len) {
	wxSpinCtrl *sc = new wxSpinCtrl(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, wxT(""), wxDefaultPosition, wxDefaultSize,
		wxSP_ARROW_KEYS, 0, 100, 0);
	waxeye_node_add(sid, WTYPE_SPINCTRL, nid, sc);
	waxeye_add_to_current_sizer(sid, sc, 0, 4, 2);
}

void waxeye_prop_stepper(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxSpinCtrl *sc = (wxSpinCtrl *)n->wxobj;

	switch (key) {
	case PROP_VALUE:
		if (type == TAG_INT)
			sc->SetValue(*(int32_t *)val);
		break;
	case PROP_MIN:
		if (type == TAG_INT)
			sc->SetRange(*(int32_t *)val, sc->GetMax());
		break;
	case PROP_MAX:
		if (type == TAG_INT)
			sc->SetRange(sc->GetMin(), *(int32_t *)val);
		break;
	case PROP_STEP:
		if (type == TAG_INT)
			sc->SetIncrement(*(int32_t *)val);
		break;
	}
}
