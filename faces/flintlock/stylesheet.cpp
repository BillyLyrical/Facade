/* stylesheet.cpp — facade-kv fonts/colours; CSS is not supported on FLTK */
#include "flintlock.h"

#include <FL/Fl.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input_.H>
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

static void walk_fields(Fl_Widget *w, Fl_Color field, Fl_Color sel,
                        bool set_field, bool set_sel)
{
	if (!w) return;
	if (auto *in = dynamic_cast<Fl_Input_ *>(w)) {
		if (set_field) in->color(field);
		if (set_sel) in->selection_color(sel);
	}
	if (auto *g = w->as_group())
		for (int i = 0; i < g->children(); i++)
			walk_fields(g->child(i), field, sel, set_field, set_sel);
}

void flintlock_stylesheet_apply(FlintlockSurface *surf, uint8_t dialect,
                            const char *content, uint32_t len) {
	if (!surf || !surf->windows[0] || !content || len == 0) return;
	auto *win = static_cast<Fl_Window *>(surf->windows[0]);

	if (dialect == STYLE_DIALECT_CSS) {
		/* FLTK has no CSS engine — facade-kv is the preferred dialect. */
		log_info("flintlock: CSS stylesheet ignored (%u bytes) — "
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
		surf->base_font_size = facade_stylesheet_font_size(style);
		size = (Fl_Fontsize)(surf->base_font_size * surf->zoom + 0.5f);
		apply_font = true;
	}

	uint32_t text_rgb = facade_stylesheet_color(style, "text", 0);
	uint32_t bg_rgb = facade_stylesheet_color(style, "bg", 0);
	uint32_t surface_rgb = facade_stylesheet_color(style, "surface", 0);
	uint32_t field_rgb = facade_stylesheet_color(style, "fieldbg", 0);
	uint32_t select_rgb = facade_stylesheet_color(style, "selectbg", 0);

	bool apply_fg = text_rgb != 0;
	Fl_Color fg = hex_color(text_rgb, 0);

	walk_labels(win, face, size, fg, apply_font, true, apply_fg);
	surf->applied_zoom = surf->zoom;

	if (bg_rgb || surface_rgb) {
		win->color(hex_color(bg_rgb ? bg_rgb : surface_rgb, 0));
		/* children keep their own colours; surface tint on first content */
		if (win->children() > 0) {
			if (auto *g = win->child(0)->as_group())
				g->color(hex_color(surface_rgb ? surface_rgb : bg_rgb, 0));
		}
	}

	/* Role overrides on live widgets (fields / selection). */
	if (field_rgb || select_rgb)
		walk_fields(win, hex_color(field_rgb, FLINTLOCK_COL_SURFACE),
		            hex_color(select_rgb, FLINTLOCK_COL_STEEL_HI),
		            field_rgb != 0, select_rgb != 0);

	facade_stylesheet_free(style);
	log_info("flintlock: facade-kv stylesheet applied (font=%d size=%d zoom=%.2f)",
	         (int)face, (int)size, surf->zoom);
}

/* User zoom (Ctrl+wheel). Pure step + per-surface apply.
 * Scales every label/text size by zoom — preserves heft and PROP_SIZE. */
void flintlock_zoom_step(FlintlockSurface *surf, int dir) {
	if (!surf) return;
	float z = surf->zoom * (dir > 0 ? 1.1f : 1.0f / 1.1f);
	if (z < 0.5f) z = 0.5f;
	if (z > 3.0f) z = 3.0f;
	surf->zoom = z;
	flintlock_zoom_apply(surf);
}

/* Integer font sizes truncate; round so each 1.1 step still moves. */
static Fl_Fontsize scale_size(Fl_Fontsize sz, double ratio) {
	int v = (int)((double)sz * ratio + (ratio >= 1.0 ? 0.5 : -0.5));
	if (v < 1) v = 1;
	return (Fl_Fontsize)v;
}

static int scale_fonts(Fl_Widget *w, double ratio) {
	if (!w) return 0;
	int n = 0;
	if (w->labelsize() > 0) {
		w->labelsize(scale_size(w->labelsize(), ratio));
		n++;
	}
	if (auto *in = dynamic_cast<Fl_Input_ *>(w)) {
		if (in->textsize() > 0) {
			in->textsize(scale_size(in->textsize(), ratio));
			n++;
		}
	}
	if (auto *g = w->as_group()) {
		for (int i = 0; i < g->children(); i++)
			n += scale_fonts(g->child(i), ratio);
	}
	return n;
}

void flintlock_zoom_apply(FlintlockSurface *surf) {
	if (!surf) return;
	/* stylesheet_apply writes base*zoom. A later zoom change needs a
	 * ratio walk so heft / PROP_SIZE stay proportional. */
	float prev = surf->applied_zoom > 0.0f ? surf->applied_zoom : 1.0f;
	double ratio = (double)surf->zoom / (double)prev;
	if (ratio == 1.0) return;
	surf->applied_zoom = surf->zoom;

	int n = 0;
	for (int i = 0; i < surf->window_count; i++) {
		auto *win = static_cast<Fl_Window *>(surf->windows[i]);
		if (!win) continue;
		n += scale_fonts(win, ratio);
		/* labelsize() is a plain field — FLTK will not repaint without this. */
		win->redraw();
	}
	log_info("flintlock: zoom %.2f (x%.3f) n=%d win=%d",
	         surf->zoom, ratio, n, surf->window_count);
}
