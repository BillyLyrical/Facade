/* capture.h — pewter: surface capture (text grid + PNG)
 *
 * Capture is "what the user sees": the live SLsmg grid, chrome included.
 * Text is plain UTF-8 rows (no ANSI). PNG is that same grid rasterised
 * with stylesheet RGB. See facade/doc/writing_facades.md.
 */
#ifndef PEWTER_CAPTURE_H
#define PEWTER_CAPTURE_H

#include <stddef.h>
#include <stdint.h>
#include <facade/face.h>

/* Snapshot the live SLsmg grid as UTF-8 lines (chrome on, no ANSI).
 * Caller frees. Returns NULL on failure. */
char *pew_capture_grid_text(size_t *out_len);

/* Rasterise the live grid to an in-binary PNG (stylesheet RGB).
 * Caller frees. Returns NULL on failure. */
uint8_t *pew_capture_grid_png(uint32_t *out_len);

/* Register on_capture + on_capture_text on the face connection. */
void pew_capture_register(facade_face_conn_t *f);

#endif
