#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/sizer.h>

void waxeye_create_box(uint16_t sid, uint32_t nid,
                       const void *val, uint16_t len) {
	wxBoxSizer *sizer = new wxBoxSizer(wxVERTICAL);
	waxeye_node_add(sid, WTYPE_BOXSIZER, nid, sizer);
	waxeye_push_sizer(sid, sizer);
}

void waxeye_prop_box(uint16_t sid, uint32_t nid, int32_t key,
                     uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxBoxSizer *sizer = (wxBoxSizer *)n->wxobj;

	switch (key) {
	case PROP_ORIENTATION:
		if (type == TAG_STRING) {
			const char *s = (const char *)val;
			if (len == 4 && memcmp(s, "horiz", 4) == 0)
				sizer->SetOrientation(wxHORIZONTAL);
			else
				sizer->SetOrientation(wxVERTICAL);
		}
		break;
	case PROP_ROW_SPACING:
		if (type == TAG_INT)
			sizer->AddSpacer(*(int32_t *)val);
		break;
	case PROP_COL_SPACING:
		if (type == TAG_INT)
			sizer->AddSpacer(*(int32_t *)val);
		break;
	}
}
