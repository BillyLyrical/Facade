/* stylesheet.c */
/* veneer — GTK CSS provider + facade-kv Pango fallback */

#include "veneer.h"
#include <facade/log.h>
#include <stdlib.h>
#include <string.h>
#include <gtk/gtk.h>

void veneer_stylesheet_apply(VeneerSurface *surf, uint8_t dialect,
                             const char *content, uint32_t len) {
	if (!surf || !surf->windows[0] || !content || len == 0) return;
	GtkWidget *window = surf->windows[0];
	GtkCssProvider **out_provider = &surf->css_provider;

	if (dialect == STYLE_DIALECT_CSS) {
		GdkScreen *screen = gdk_screen_get_default();

		/* Detach the previous provider from the screen before dropping our
		 * ref. add_provider_for_screen holds its own ref — unref alone leaves
		 * the old skin stacked under the new one (mtime hot-reload / skin
		 * flick would smear). */
		if (*out_provider) {
			gtk_style_context_remove_provider_for_screen(
				screen, GTK_STYLE_PROVIDER(*out_provider));
			g_object_unref(*out_provider);
			*out_provider = NULL;
		}

		*out_provider = gtk_css_provider_new();
		GError *err = NULL;
		if (!gtk_css_provider_load_from_data(*out_provider, content, (gssize)len, &err)) {
			log_error("veneer: CSS parse error: %s", err->message);
			g_error_free(err);
			g_object_unref(*out_provider);
			*out_provider = NULL;
			return;
		}

		gtk_style_context_add_provider_for_screen(screen,
		                   GTK_STYLE_PROVIDER(*out_provider),
		                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		log_info("veneer: CSS stylesheet applied globally (%u bytes)", len);
	} else if (dialect == STYLE_DIALECT_FACADE_KV) {
		facade_stylesheet_t *style = facade_stylesheet_alloc();
		if (!style) return;

		char *text = malloc(len + 1);
		if (text) {
			memcpy(text, content, len);
			text[len] = '\0';
			facade_parse_stylesheet(text, style);
			free(text);

			if (facade_stylesheet_has_font(style)) {
				surf->base_font_size = facade_stylesheet_font_size(style);
				char css[1024];
				snprintf(css, sizeof(css),
				         "* { font-family: %s; font-size: %dpt; }",
				         facade_stylesheet_font(style),
				         facade_stylesheet_font_size(style));

				if (*out_provider) {
					GtkStyleContext *ctx = gtk_widget_get_style_context(window);
					gtk_style_context_remove_provider(ctx, GTK_STYLE_PROVIDER(*out_provider));
					g_object_unref(*out_provider);
				}
				*out_provider = gtk_css_provider_new();
				gtk_css_provider_load_from_data(*out_provider, css, -1, NULL);
				GtkStyleContext *ctx = gtk_widget_get_style_context(window);
				gtk_style_context_add_provider(ctx, GTK_STYLE_PROVIDER(*out_provider),
				                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
				log_info("veneer: facade-kv font applied: %s %d",
				         facade_stylesheet_font(style),
				         facade_stylesheet_font_size(style));
			}
		}
		facade_stylesheet_free(style);
	}
	/* Hot-reload must re-apply at the current zoom, not reset. */
	veneer_zoom_apply(surf);
}

/* User zoom (Ctrl+wheel). Pure step + per-surface apply.
 * Applies * { font-size: base*zoom } at high priority so theme
 * and stylesheet font sizes track the human's reading scale. */
void veneer_zoom_step(VeneerSurface *surf, int dir) {
	if (!surf) return;
	float z = surf->zoom * (dir > 0 ? 1.1f : 1.0f / 1.1f);
	if (z < 0.5f) z = 0.5f;
	if (z > 3.0f) z = 3.0f;
	surf->zoom = z;
	veneer_zoom_apply(surf);
}

void veneer_zoom_apply(VeneerSurface *surf) {
	if (!surf || !surf->windows[0]) return;
	int sz = (int)(surf->base_font_size * surf->zoom + 0.5f);
	if (sz < 1) sz = 1;
	char css[128];
	snprintf(css, sizeof(css), "* { font-size: %dpt; }", sz);

	GdkScreen *screen = gtk_widget_get_screen(surf->windows[0]);
	if (!screen) screen = gdk_screen_get_default();
	if (surf->zoom_provider) {
		gtk_style_context_remove_provider_for_screen(
			screen, GTK_STYLE_PROVIDER(surf->zoom_provider));
		g_object_unref(surf->zoom_provider);
		surf->zoom_provider = NULL;
	}
	surf->zoom_provider = gtk_css_provider_new();
	gtk_css_provider_load_from_data(surf->zoom_provider, css, -1, NULL);
	gtk_style_context_add_provider_for_screen(screen,
	                   GTK_STYLE_PROVIDER(surf->zoom_provider),
	                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
	log_info("veneer: zoom %.2f → font-size %dpt", surf->zoom, sz);
}
