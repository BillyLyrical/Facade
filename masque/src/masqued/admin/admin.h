#ifndef ADMIN_H
#define ADMIN_H

#include <stdint.h>
#include "../masqued.h"

int admin_handle(masqued_t *m, int handle, uint8_t type, uint8_t sub,
                 const uint8_t *payload, uint16_t len);

#endif
