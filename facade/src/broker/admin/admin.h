#ifndef ADMIN_H
#define ADMIN_H

#include <stdint.h>
#include "../facaded.h"

int admin_handle(facaded_t *m, int handle, uint8_t cmd,
                 const uint8_t *payload, uint16_t len);

#endif
