#ifndef WAXEYE_DISPATCH_H
#define WAXEYE_DISPATCH_H

#include "waxeye.h"

typedef void (*waxeye_create_fn)(uint16_t surface_id, uint32_t node_id,
                                 const void *val, uint16_t val_len);
typedef void (*waxeye_prop_fn)(uint16_t surface_id, uint32_t node_id,
                               int32_t prop_key, uint8_t type,
                               const void *val, uint16_t val_len);

#define WAXEYE_OPCODE_COUNT 32

void waxeye_dispatch_init(void);

extern waxeye_create_fn waxeye_create_table[WAXEYE_OPCODE_COUNT];
extern waxeye_prop_fn   waxeye_prop_table[WAXEYE_OPCODE_COUNT];

#endif
