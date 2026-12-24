/* capture.h — trinket: XGetImage window capture → PNG */
#ifndef TRINKET_CAPTURE_H
#define TRINKET_CAPTURE_H

#include <stdint.h>
#include "trinket.h"

/* Capture surf's first Tk toplevel via XGetImage, encode PNG.
 * Caller frees. Returns NULL on failure (window gone, X error, encode). */
uint8_t *trinket_capture_png(TrinkSurface *surf, uint32_t *out_len);

#endif
