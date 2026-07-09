#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/grid.h>

void waxeye_create_grid(uint16_t sid, uint32_t nid,
                        const void *val, uint16_t len) {
	wxGrid *grid = new wxGrid(
		(wxWindow *)waxeye_surface_get(sid)->panel,
		wxID_ANY);
	grid->CreateGrid(0, 0);
	waxeye_node_add(sid, WTYPE_GRID, nid, grid);
	waxeye_add_to_current_sizer(sid, grid, 1, 0, 0);
}

void waxeye_prop_grid(uint16_t sid, uint32_t nid, int32_t key,
                      uint8_t type, const void *val, uint16_t len) {
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n || !n->wxobj) return;
	wxGrid *grid = (wxGrid *)n->wxobj;

	switch (key) {
	case PROP_ROW:
		if (type == TAG_INT) {
			int rows = *(int32_t *)val;
			if (rows > grid->GetNumberRows())
				grid->AppendRows(rows - grid->GetNumberRows());
		}
		break;
	case PROP_COL:
		if (type == TAG_INT) {
			int cols = *(int32_t *)val;
			if (cols > grid->GetNumberCols())
				grid->AppendCols(cols - grid->GetNumberCols());
		}
		break;
	}
}
