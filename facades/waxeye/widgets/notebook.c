#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/notebook.h>

void waxeye_create_notebook(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	wxNotebook *nb = new wxNotebook(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY);
	waxeye_node_add(sid, WTYPE_NOTEBOOK, nid, nb);
	waxeye_add_to_current_sizer(sid, nb, 1, 0, 0);
}

void waxeye_prop_notebook(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxNotebook *nb = (wxNotebook *)n->wxobj;

	switch (key) {
	case PROP_TAB_POSITION:
		if (type == TAG_STRING) {
			const char *s = (const char *)val;
			if (len == 3 && memcmp(s, "top", 3) == 0)
				nb->SetWindowStyleFlag(nb->GetWindowStyleFlag() & ~wxBK_BOTTOM);
			else if (len == 6 && memcmp(s, "bottom", 6) == 0)
				nb->SetWindowStyleFlag(nb->GetWindowStyleFlag() | wxBK_BOTTOM);
		}
		break;
	case PROP_SELECTED:
		if (type == TAG_INT)
			nb->SetSelection(*(int32_t *)val);
		break;
	}
}
