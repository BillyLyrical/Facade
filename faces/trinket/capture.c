/* capture.c — trinket: XGetImage → RGB → PNG
 *
 * "What the user sees": the mapped Tk toplevel's X pixels, not a
 * widget-tree dump. XGetImage is the X11 analogue of veneer's
 * gdk_pixbuf_get_from_window.
 *
 * AI trap: use Tk's Display (Tk_Display), never XOpenDisplay — a second
 * connection races the paint and sees stale pixels. XSync before
 * XGetImage so the last Tcl draw has landed. X errors are async; a
 * temporary handler turns BadMatch (unmapped) into NULL instead of
 * killing the face.
 */

#define _DEFAULT_SOURCE
#include "capture.h"
#include "trinket.h"

#include <facade/log.h>
#include <tk.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <png.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_x_err;

static int on_x_error(Display *d, XErrorEvent *e)
{
	(void)d;
	g_x_err = e->error_code;
	return 0;
}

/* Expand a colour mask (e.g. 0xF800) to 0..255. */
static uint8_t mask_to_byte(unsigned long p, unsigned long mask)
{
	if (!mask)
		return 0;
	unsigned shift = 0;
	while (shift < 32 && !((mask >> shift) & 1ul))
		shift++;
	unsigned long v = (p & mask) >> shift;
	unsigned bits = 0;
	for (unsigned long m = mask >> shift; m; m >>= 1)
		bits++;
	if (bits == 0)
		return 0;
	if (bits >= 8)
		return (uint8_t)(v >> (bits - 8));
	return (uint8_t)((v * 255ul) / ((1ul << bits) - 1));
}

/* RGB8 → PNG via libpng (compression matters: Tk windows are large). */
static void png_write_buf(png_structp p, png_bytep data, size_t len)
{
	struct {
		uint8_t *buf;
		size_t len, cap;
	} *out = png_get_io_ptr(p);
	if (out->len + len > out->cap) {
		size_t cap = out->cap ? out->cap : 256;
		while (cap < out->len + len)
			cap *= 2;
		uint8_t *n = realloc(out->buf, cap);
		if (!n)
			png_error(p, "oom");
		out->buf = n;
		out->cap = cap;
	}
	memcpy(out->buf + out->len, data, len);
	out->len += len;
}

static void png_flush_buf(png_structp p) { (void)p; }

static uint8_t *encode_png(const uint8_t *rgb, int w, int h, uint32_t *out_len)
{
	png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING,
	                                          NULL, NULL, NULL);
	if (!png)
		return NULL;
	png_infop info = png_create_info_struct(png);
	if (!info) {
		png_destroy_write_struct(&png, NULL);
		return NULL;
	}
	if (setjmp(png_jmpbuf(png))) {
		png_destroy_write_struct(&png, &info);
		return NULL;
	}

	struct {
		uint8_t *buf;
		size_t len, cap;
	} out = { NULL, 0, 0 };
	png_set_write_fn(png, &out, png_write_buf, png_flush_buf);
	png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8,
	             PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
	             PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
	png_write_info(png, info);

	/* Row pointers — filter rows must be non-const for libpng. */
	png_bytep *rows = malloc((size_t)h * sizeof *rows);
	if (!rows) {
		png_destroy_write_struct(&png, &info);
		return NULL;
	}
	for (int y = 0; y < h; y++)
		rows[y] = (png_bytep)(rgb + (size_t)y * (size_t)w * 3);
	png_write_image(png, rows);
	png_write_end(png, info);
	free(rows);
	png_destroy_write_struct(&png, &info);

	if (out_len)
		*out_len = (uint32_t)out.len;
	return out.buf;
}

uint8_t *trinket_capture_png(TrinkSurface *surf, uint32_t *out_len)
{
	if (!surf || !surf->windows[0][0]) {
		log_warn("trinket: capture — no window");
		return NULL;
	}

	const char *path = surf->windows[0];
	if (trinket_evalf("list [winfo id %s] [winfo width %s] [winfo height %s]",
	                  path, path, path) != 0)
		return NULL;
	const char *r = Tcl_GetStringResult(g_interp);
	/* winfo id is hex on X11 ("0x04200003 640 360") — strtoul base 0. */
	char *end = NULL;
	unsigned long xid = strtoul(r, &end, 0);
	while (end && *end == ' ')
		end++;
	int w = 0, h = 0;
	if (!end || sscanf(end, "%d %d", &w, &h) != 2 || !xid || w <= 0 || h <= 0) {
		log_warn("trinket: capture — bad geometry '%s'", r);
		return NULL;
	}
	/* Cap: a full-screen Tk window is already megapixels. */
	if (w > 4096 || h > 4096) {
		log_warn("trinket: capture — %dx%d too large", w, h);
		return NULL;
	}

	Tk_Window tkw = Tk_MainWindow(g_interp);
	if (!tkw) {
		log_warn("trinket: capture — no Tk main window");
		return NULL;
	}
	Display *dpy = Tk_Display(tkw);
	if (!dpy) {
		log_warn("trinket: capture — no Display");
		return NULL;
	}

	/* Land the last draw, then read pixels. Errors are async. */
	XSync(dpy, False);
	int (*prev)(Display *, XErrorEvent *) = XSetErrorHandler(on_x_error);
	g_x_err = 0;
	XImage *im = XGetImage(dpy, (Window)xid, 0, 0, (unsigned)w, (unsigned)h,
	                       AllPlanes, ZPixmap);
	XSync(dpy, False);
	XSetErrorHandler(prev);
	if (!im || g_x_err) {
		log_warn("trinket: capture — XGetImage failed (err=%d)", g_x_err);
		if (im)
			XDestroyImage(im);
		return NULL;
	}

	uint8_t *rgb = malloc((size_t)w * (size_t)h * 3);
	if (!rgb) {
		XDestroyImage(im);
		return NULL;
	}
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			unsigned long p = XGetPixel(im, x, y);
			uint8_t *px = rgb + ((size_t)y * (size_t)w + (size_t)x) * 3;
			px[0] = mask_to_byte(p, im->red_mask);
			px[1] = mask_to_byte(p, im->green_mask);
			px[2] = mask_to_byte(p, im->blue_mask);
		}
	}
	XDestroyImage(im);

	uint8_t *png = encode_png(rgb, w, h, out_len);
	free(rgb);
	return png;
}
