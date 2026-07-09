#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/menu.h>

void waxeye_create_menubar(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len) {
	wxMenuBar *mb = new wxMenuBar();
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (s) s->menubar = mb;
	waxeye_node_add(sid, WTYPE_MENUBAR, nid, mb);
}

void waxeye_prop_menubar(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len) {
	(void)sid; (void)nid; (void)key; (void)type; (void)val; (void)len;
}

void waxeye_create_menu(uint16_t sid, uint32_t nid,
                        const void *val, uint16_t len) {
	wxMenu *menu = new wxMenu();
	waxeye_node_add(sid, WTYPE_MENU, nid, menu);
}

void waxeye_prop_menu(uint16_t sid, uint32_t nid, int32_t key,
                      uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxMenu *menu = (wxMenu *)n->wxobj;

	switch (key) {
	case PROP_TITLE:
		if (type == TAG_STRING) {
			waxeye_surface_t *s = waxeye_surface_get(sid);
			if (s && s->menubar) {
				wxMenuBar *mb = (wxMenuBar *)s->menubar;
				mb->Append(menu, wxString::FromUTF8((const char *)val, len));
			}
		}
		break;
	}
}

void waxeye_create_menuitem(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len) {
	waxeye_node_add(sid, WTYPE_MENUITEM, nid, NULL);
}

void waxeye_prop_menuitem(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n) return;

	switch (key) {
	case PROP_TEXT:
		if (type == TAG_STRING) {
			wxString label = wxString::FromUTF8((const char *)val, len);
			n->wxobj = new wxMenuItem(NULL, wxID_ANY, label);
		}
		break;
	}
}
