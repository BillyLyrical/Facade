/* capture.c — pewter: SLsmg grid snapshot → text / PNG
 *
 * AI trap: do not invent colours from slang. SLsmg_Color_Type is an
 * opaque palette index; RGB comes from our stylesheet name→RGB map so
 * the PNG matches what CSS promised. Text never carries colour.
 *
 * Read path is SLsmg_read_raw from each row — the same virtual screen
 * newtRefresh just painted. Capture runs from a drain callback, i.e.
 * after the last draw, so the grid is "what the user sees".
 */

#define _DEFAULT_SOURCE
#include "capture.h"
#include "style.h"

#include <facade/log.h>
#include <newt.h>
#include <slang.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── UTF-8 cell → bytes ── */

/* One screen cell is up to SLSMG_MAX_CHARS_PER_CELL wchars; the grid
 * text path takes wchars[0] (the visible glyph). Empty cell → space. */
static size_t cell_utf8(const SLsmg_Char_Type *c, char *dst, size_t dstsz)
{
	SLwchar_Type ch = (c->nchars > 0) ? c->wchars[0] : (SLwchar_Type)' ';
	if (ch == 0)
		ch = (SLwchar_Type)' ';
	SLuchar_Type buf[8];
	SLuchar_Type *end = SLutf8_encode(ch, buf, sizeof buf);
	if (!end || end <= buf)
		return 0;
	size_t n = (size_t)(end - buf);
	if (n > dstsz)
		n = dstsz;
	memcpy(dst, buf, n);
	return n;
}

/* ── grid snapshot ── */

/* Allocate rows*cols cells. Caller frees. Returns 0 on success. */
static int read_grid(SLsmg_Char_Type **out_cells, int *out_rows, int *out_cols)
{
	int rows = SLtt_Screen_Rows;
	int cols = SLtt_Screen_Cols;
	if (rows <= 0 || cols <= 0 || rows > 512 || cols > 512)
		return -1;

	SLsmg_Char_Type *cells = calloc((size_t)rows * (size_t)cols, sizeof *cells);
	if (!cells)
		return -1;

	for (int r = 0; r < rows; r++) {
		SLsmg_gotorc(r, 0);
		SLsmg_read_raw(cells + (size_t)r * (size_t)cols, (unsigned int)cols);
	}
	*out_cells = cells;
	*out_rows = rows;
	*out_cols = cols;
	return 0;
}

char *pew_capture_grid_text(size_t *out_len)
{
	SLsmg_Char_Type *cells = NULL;
	int rows = 0, cols = 0;
	if (read_grid(&cells, &rows, &cols) != 0)
		return NULL;

	/* Worst case: 4-byte UTF-8 per cell + '\n' per row. */
	size_t cap = (size_t)rows * ((size_t)cols * 4 + 1) + 1;
	char *out = malloc(cap);
	if (!out) {
		free(cells);
		return NULL;
	}

	size_t pos = 0;
	for (int r = 0; r < rows; r++) {
		/* Trailing blanks on a row are noise — keep the grid rectangular
		 * only up to the last non-space so lines stay readable. */
		int last = cols;
		while (last > 0) {
			const SLsmg_Char_Type *c = &cells[(size_t)r * (size_t)cols + (size_t)(last - 1)];
			SLwchar_Type ch = (c->nchars > 0) ? c->wchars[0] : (SLwchar_Type)' ';
			if (ch != (SLwchar_Type)' ' && ch != 0)
				break;
			last--;
		}
		for (int x = 0; x < last; x++)
			pos += cell_utf8(&cells[(size_t)r * (size_t)cols + (size_t)x],
			                 out + pos, cap - pos);
		out[pos++] = '\n';
	}
	out[pos] = '\0';
	free(cells);
	if (out_len)
		*out_len = pos;
	return out;
}

/* ── PNG (stylesheet RGB + embedded font) ── */

#include "png.h"
#include "font.h"

uint8_t *pew_capture_grid_png(uint32_t *out_len)
{
	SLsmg_Char_Type *cells = NULL;
	int rows = 0, cols = 0;
	if (read_grid(&cells, &rows, &cols) != 0)
		return NULL;

	int pw = cols * PEW_FONT_W;
	int ph = rows * PEW_FONT_H;
	uint8_t *rgb = malloc((size_t)pw * (size_t)ph * 3);
	if (!rgb) {
		free(cells);
		return NULL;
	}

	for (int r = 0; r < rows; r++) {
		for (int c = 0; c < cols; c++) {
			const SLsmg_Char_Type *cell = &cells[(size_t)r * (size_t)cols + (size_t)c];
			uint32_t fg = 0xE5E5E5, bg = 0x000000;
			/* SLsmg colour is an opaque palette index — newt stores the
			 * colourset number we set via newtSetColor. Map that to RGB. */
			pew_colorset_rgb((int)(cell->color & SLSMG_COLOR_MASK), &fg, &bg);
			SLwchar_Type ch = (cell->nchars > 0) ? cell->wchars[0] : (SLwchar_Type)' ';
			const uint8_t *glyph = pew_font_glyph(ch);
			for (int y = 0; y < PEW_FONT_H; y++) {
				uint8_t bits = glyph[y];
				for (int x = 0; x < PEW_FONT_W; x++) {
					uint32_t col = (bits & (0x80u >> x)) ? fg : bg;
					uint8_t *px = rgb + ((size_t)(r * PEW_FONT_H + y) * (size_t)pw
					                    + (size_t)(c * PEW_FONT_W + x)) * 3;
					px[0] = (uint8_t)(col >> 16);
					px[1] = (uint8_t)(col >> 8);
					px[2] = (uint8_t)col;
				}
			}
		}
	}
	free(cells);
	uint8_t *png = pew_png_encode_rgb(rgb, pw, ph, out_len);
	free(rgb);
	return png;
}

/* ── face callbacks ── */

static void on_capture_text(uint16_t session_id, uint16_t sid, void *ud)
{
	facade_face_conn_t *f = ud;
	size_t len = 0;
	char *text = pew_capture_grid_text(&len);
	if (!text) {
		log_warn("pewter: capture_text s%u/%u failed", session_id, sid);
		facade_face_send_capture_text(f, session_id, sid, NULL, 0);
		return;
	}
	log_info("pewter: capture_text s%u/%u %zu bytes", session_id, sid, len);
	facade_face_send_capture_text(f, session_id, sid, text, (uint32_t)len);
	free(text);
}

static void on_capture(uint16_t session_id, uint16_t sid, void *ud)
{
	facade_face_conn_t *f = ud;
	uint32_t len = 0;
	uint8_t *png = pew_capture_grid_png(&len);
	if (!png) {
		/* Until the raster lands, fail closed — empty PNG = unsupported. */
		log_warn("pewter: capture (PNG) s%u/%u unsupported", session_id, sid);
		facade_face_send_capture_image(f, session_id, sid, NULL, 0);
		return;
	}
	log_info("pewter: capture s%u/%u %u bytes PNG", session_id, sid, len);
	facade_face_send_capture_image(f, session_id, sid, png, len);
	free(png);
}

void pew_capture_register(facade_face_conn_t *f)
{
	facade_face_on_capture(f, on_capture, f);
	facade_face_on_capture_text(f, on_capture_text, f);
}
