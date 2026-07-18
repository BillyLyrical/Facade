#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/statline.h>

void waxeye_create_separator(uint16_t sid, uint32_t nid,
                             const void *val, uint16_t len) {
	wxStaticLine *line = new wxStaticLine(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLI_HORIZONTAL);
	waxeye_node_add(sid, WTYPE_STATICLINE, nid, line);
	waxeye_add_to_current_sizer(sid, line, 0, 4, 2);
}

void waxeye_prop_separator(uint16_t sid, uint32_t nid, int32_t key,
                           uint8_t type, const void *val, uint16_t len) {
	(void)sid; (void)nid; (void)key; (void)type; (void)val; (void)len;
}
