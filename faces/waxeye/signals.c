#include "waxeye.h"
#include <wx/wx.h>
#include <wx/button.h>
#include <wx/textctrl.h>
#include <wx/checkbox.h>
#include <wx/radiobut.h>
#include <wx/combobox.h>
#include <wx/slider.h>
#include <wx/spinctrl.h>

extern waxeye_t g_waxeye;

void waxeye_signal_button_click(uint16_t sid, uint32_t nid) {
	(void)nid;
	facade_face_send_signal_none(g_waxeye.face, sid, "click");
}

void waxeye_signal_entry_change(uint16_t sid, uint32_t nid) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxTextCtrl *tc = (wxTextCtrl *)n->wxobj;
	wxString val = tc->GetValue();
	facade_face_send_signal_string(g_waxeye.face, sid, "change",
	                               val.utf8_str().data());
}

void waxeye_signal_checkbox_toggle(uint16_t sid, uint32_t nid) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxCheckBox *cb = (wxCheckBox *)n->wxobj;
	facade_face_send_signal_int(g_waxeye.face, sid, "toggle",
	                            cb->GetValue() ? 1 : 0);
}

void waxeye_signal_radio_select(uint16_t sid, uint32_t nid) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxRadioButton *rb = (wxRadioButton *)n->wxobj;
	facade_face_send_signal_int(g_waxeye.face, sid, "select",
	                            rb->GetValue() ? 1 : 0);
}

void waxeye_signal_combobox_select(uint16_t sid, uint32_t nid) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxComboBox *cb = (wxComboBox *)n->wxobj;
	wxString val = cb->GetValue();
	facade_face_send_signal_string(g_waxeye.face, sid, "select",
	                               val.utf8_str().data());
}

void waxeye_signal_slider_change(uint16_t sid, uint32_t nid) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxSlider *sl = (wxSlider *)n->wxobj;
	facade_face_send_signal_int(g_waxeye.face, sid, "change",
	                            sl->GetValue());
}

void waxeye_signal_stepper_change(uint16_t sid, uint32_t nid) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxSpinCtrl *sc = (wxSpinCtrl *)n->wxobj;
	facade_face_send_signal_int(g_waxeye.face, sid, "change",
	                            sc->GetValue());
}
