#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/frame.h>
#include <wx/panel.h>
#include <wx/sizer.h>

void waxeye_create_window(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len) {
	wxFrame *frame = new wxFrame(NULL, wxID_ANY, wxT(""),
	                             wxPoint(0,0), wxSize(640,480));
	wxPanel *panel = new wxPanel(frame);
	wxBoxSizer *sizer = new wxBoxSizer(wxVERTICAL);
	panel->SetSizer(sizer);

	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (s) {
		s->frame = frame;
		s->panel = panel;
		s->sizer = sizer;
	}
	waxeye_node_add(sid, WTYPE_FRAME, nid, frame);
}

void waxeye_prop_window(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxFrame *frame = (wxFrame *)n->wxobj;

	switch (key) {
	case PROP_TITLE:
		if (type == TAG_STRING)
			frame->SetTitle(wxString::FromUTF8((const char *)val, len));
		break;
	case PROP_WIDTH:
		if (type == TAG_INT) {
			int w = frame->GetSize().GetWidth();
			frame->SetSize(*(int32_t *)val, -1);
		}
		break;
	case PROP_HEIGHT:
		if (type == TAG_INT) {
			int h = frame->GetSize().GetHeight();
			frame->SetSize(-1, *(int32_t *)val);
		}
		break;
	case PROP_RESIZABLE:
		if (type == TAG_BOOL) {
			long style = frame->GetWindowStyleFlag();
			if (*(uint8_t *)val)
				style |= wxRESIZE_BORDER;
			else
				style &= ~wxRESIZE_BORDER;
			frame->SetWindowStyleFlag(style);
		}
		break;
	}
}
