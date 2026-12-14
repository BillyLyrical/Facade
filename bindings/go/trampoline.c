#include "bind.h"
#include <stdint.h>

extern void goSignalCB(void *ud, uint16_t surface_id, char *name,
                        uint8_t type, void *val, uint16_t val_len);
extern void goVarCB(void *ud, uint16_t surface_id, char *name,
                     uint8_t type, void *val, uint16_t val_len);
extern void goFaceCrashedCB(void *ud);
extern void goDisconnectedCB(void *ud);
extern void goAckCB(void *ud, int ok, char *msg);
extern void goStateCB(void *ud, uint8_t type, uint8_t sub, uint8_t *payload, uint16_t len);
extern void goCaptureCB(void *ud, uint16_t surface_id, uint8_t *png, uint32_t png_len);

void c_signal_trampoline(facade_bind_t *b, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val,
                         uint16_t val_len, void *ud) {
	goSignalCB(ud, surface_id, (char *)name, type, (void *)val, val_len);
}

void c_var_trampoline(facade_bind_t *b, uint16_t surface_id,
                      const char *name, uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	goVarCB(ud, surface_id, (char *)name, type, (void *)val, val_len);
}

void c_face_crashed_trampoline(facade_bind_t *b, void *ud) {
	goFaceCrashedCB(ud);
}

void c_disconnected_trampoline(facade_bind_t *b, void *ud) {
	goDisconnectedCB(ud);
}

void c_ack_trampoline(facade_bind_t *b, int ok, const char *msg, void *ud) {
	goAckCB(ud, ok, (char *)msg);
}

void c_state_trampoline(facade_bind_t *b, uint8_t type, uint8_t sub,
                        const uint8_t *payload, uint16_t len, void *ud) {
	goStateCB(ud, type, sub, (uint8_t *)payload, len);
}

void c_capture_trampoline(facade_bind_t *b, uint16_t surface_id,
                          const uint8_t *png, uint32_t png_len, void *ud) {
	goCaptureCB(ud, surface_id, (uint8_t *)png, png_len);
}

extern void goSurfaceClosedCB(void *ud, uint16_t surface_id, uint8_t reason,
                              uint32_t remaining, char *text);

void c_surface_closed_trampoline(facade_bind_t *b, uint16_t surface_id,
                                 uint8_t reason, uint32_t remaining,
                                 const char *text, void *ud) {
	goSurfaceClosedCB(ud, surface_id, reason, remaining, (char *)text);
}

extern void goSurfaceReadyCB(void *ud, uint16_t surface_id, uint8_t reason);

void c_surface_ready_trampoline(facade_bind_t *b, uint16_t surface_id,
                                uint8_t reason, void *ud) {
	goSurfaceReadyCB(ud, surface_id, reason);
}
