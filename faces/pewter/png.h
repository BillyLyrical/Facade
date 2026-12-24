/* png.h — pewter: minimal RGB8 → PNG encoder (in-binary, no libpng) */
#ifndef PEWTER_PNG_H
#define PEWTER_PNG_H

#include <stddef.h>
#include <stdint.h>

/* Encode w*h RGB8 pixels (3 bytes/pixel, row-major) as a PNG.
 * Caller frees. Returns NULL on failure. */
uint8_t *pew_png_encode_rgb(const uint8_t *rgb, int w, int h, uint32_t *out_len);

#endif
