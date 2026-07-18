#include "../waxeye.h"
#include <wx/wx.h>
#include <wx/sizer.h>

void waxeye_create_hspacer(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len) {
	waxeye_node_add(sid, WTYPE_NONE, nid, NULL);
}

void waxeye_prop_hspacer(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len) {
	(void)sid; (void)nid; (void)key; (void)type; (void)val; (void)len;
}

void waxeye_create_vspacer(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len) {
	waxeye_node_add(sid, WTYPE_NONE, nid, NULL);
}

void waxeye_prop_vspacer(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len) {
	(void)sid; (void)nid; (void)key; (void)type; (void)val; (void)len;
}
