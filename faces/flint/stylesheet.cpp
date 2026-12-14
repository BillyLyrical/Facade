/* stylesheet.cpp — facade-kv fonts/colours; CSS is not supported on FLTK */
#include "flint.h"

#include <FL/Fl.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>

#include <cstdlib>
#include <cstring>
#include <string>

extern "C" {
#include <facade/log.h>
}

static Fl_Color hex_color(uint32_t rgb, uint32_t def) {
	if (rgb == 0 && def) rgb = def;
	return (Fl_Color)fl_rgb_color((rgb >> 16) & 0xff, (rgb >> 8) & 0xff,
	                              rgb & 0xff);
}

static void walk_labels(Fl_Widget *w, Fl_Font face, Fl_Fontsize size,
                        Fl_Color fg, bool apply_font, bool apply_size,
                        bool apply_fg) {
	if (apply_font) w->labelfont(face);
	if (apply_size) w->labelsize(size);
	if (apply_fg) w->labelcolor(fg);
	if (auto *g = w->as_group()) {
		for (int i = 0; i < g->children(); i++)
			walk_labels(g->child(i), face, size, fg, apply_font, apply_size,
			            apply_fg);
	}
}

void flint_stylesheet_apply(void *window, uint8_t dialect,
                            const char *content, uint32_t len) {
	auto *win = static_cast<Fl_Window *>(window);
	if (!win || !content || len == 0) return;

	if (dialect == STYLE_DIALECT_CSS) {
		/* FLTK has no CSS engine — facade-kv is the preferred dialect. */
		log_info("flint: CSS stylesheet ignored (%u bytes) — "
		         "set dialect priority to FACADE_KV", len);
		return;
	}
	if (dialect != STYLE_DIALECT_FACADE_KV) return;

	facade_stylesheet_t *style = facade_stylesheet_alloc();
	if (!style) return;

	std::string text(content, len);
	facade_parse_stylesheet(text.c_str(), style);

	bool apply_font = false;
	Fl_Font face = win->labelfont();
	Fl_Fontsize size = win->labelsize();
	if (facade_stylesheet_has_font(style)) {
		const char *fam = facade_stylesheet_font(style);
		if (fam) {
			if (strstr(fam, "Mono") || strstr(fam, "mono") ||
			    strstr(fam, "Courier"))
				face = FL_COURIER;
			else if (strstr(fam, "Serif") || strstr(fam, "serif") ||
			         strstr(fam, "Times"))
				face = FL_TIMES;
			else
				face = FL_HELVETICA;
			apply_font = true;
		}
		size = (Fl_Fontsize)facade_stylesheet_font_size(style);
		apply_font = true;
	}

	uint32_t text_rgb = facade_stylesheet_color(style, "text", 0);
	uint32_t bg_rgb = facade_stylesheet_color(style, "bg", 0);
	uint32_t surface_rgb = facade_stylesheet_color(style, "surface", 0);

	bool apply_fg = text_rgb != 0;
	Fl_Color fg = hex_color(text_rgb, 0);

	walk_labels(win, face, size, fg, apply_font, true, apply_fg);

	if (bg_rgb || surface_rgb) {
		win->color(hex_color(bg_rgb ? bg_rgb : surface_rgb, 0));
		/* children keep their own colours; surface tint on first content */
		if (win->children() > 0) {
			if (auto *g = win->child(0)->as_group())
				g->color(hex_color(surface_rgb ? surface_rgb : bg_rgb, 0));
		}
	}

	facade_stylesheet_free(style);
	log_info("flint: facade-kv stylesheet applied (font=%d size=%d)",
	         (int)face, (int)size);
}
