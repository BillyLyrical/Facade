/* stylesheet.c */
/* veneer — GTK CSS provider + masque-kv Pango fallback */

#include "veneer.h"
#include "../../masque/src/log.h"
#include <stdlib.h>
#include <string.h>

void veneer_stylesheet_apply(GtkWidget *window, uint8_t dialect,
                             const char *content, uint32_t len,
                             GtkCssProvider **out_provider) {
	if (!window || !content || len == 0) return;

	if (dialect == STYLE_DIALECT_CSS) {
		if (*out_provider) {
			GtkStyleContext *ctx = gtk_widget_get_style_context(window);
			gtk_style_context_remove_provider(ctx, GTK_STYLE_PROVIDER(*out_provider));
			g_object_unref(*out_provider);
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

		GtkStyleContext *ctx = gtk_widget_get_style_context(window);
		gtk_style_context_add_provider(ctx, GTK_STYLE_PROVIDER(*out_provider),
		                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		log_info("veneer: CSS stylesheet applied (%u bytes)", len);
	} else if (dialect == STYLE_DIALECT_MASQUE_KV) {
		masque_stylesheet_t *style = masque_stylesheet_alloc();
		if (!style) return;

		char *text = malloc(len + 1);
		if (text) {
			memcpy(text, content, len);
			text[len] = '\0';
			masque_parse_stylesheet(text, style);
			free(text);

			if (masque_stylesheet_has_font(style)) {
				char css[1024];
				snprintf(css, sizeof(css),
				         "* { font-family: %s; font-size: %dpt; }",
				         masque_stylesheet_font(style),
				         masque_stylesheet_font_size(style));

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
				log_info("veneer: masque-kv font applied: %s %d",
				         masque_stylesheet_font(style),
				         masque_stylesheet_font_size(style));
			}
		}
		masque_stylesheet_free(style);
	}
}
