/* stylesheet.c */
/* cockpit — facade-kv stylesheet → CockpitTheme (theme defaults live here) */

#include "cockpit.h"
#include "../../facade/src/log.h"
#include <stdlib.h>
#include <string.h>

CockpitTheme cockpit_theme = {
	.bg           = { 20,  22,  26, 255 },
	.chassis      = { 44,  48,  55, 255 },
	.panel        = { 58,  63,  72, 255 },
	.bezel        = { 86,  93, 105, 255 },
	.widget       = { 66, 118, 184, 255 },
	.widget_hover = { 92, 148, 218, 255 },
	.widget_press = { 42,  78, 128, 255 },
	.accent       = { 218, 165,  32, 255 },
	.text         = { 238, 241, 245, 255 },
	.text_dim     = { 154, 162, 174, 255 },
	.font_size    = 15.0f,
};

static Color color_from_u32(uint32_t c) {
	return (Color){ (unsigned char)((c >> 16) & 0xFF),
	                (unsigned char)((c >> 8) & 0xFF),
	                (unsigned char)(c & 0xFF),
	                255 };
}

void cockpit_stylesheet_apply(uint8_t dialect, const char *content, uint32_t len) {
	if (dialect != STYLE_DIALECT_FACADE_KV || !content || len == 0)
		return;

	char *buf = malloc((size_t)len + 1);
	if (!buf) return;
	memcpy(buf, content, len);
	buf[len] = '\0';

	facade_stylesheet_t *style = facade_stylesheet_alloc();
	if (!style) {
		free(buf);
		return;
	}

	if (facade_parse_stylesheet(buf, style) == 0) {
		uint32_t c;
		if ((c = facade_stylesheet_color(style, "bg", 0)))
			cockpit_theme.bg = color_from_u32(c);
		if ((c = facade_stylesheet_color(style, "surface", 0)))
			cockpit_theme.panel = color_from_u32(c);
		if ((c = facade_stylesheet_color(style, "accent", 0)))
			cockpit_theme.accent = color_from_u32(c);
		if ((c = facade_stylesheet_color(style, "text", 0)))
			cockpit_theme.text = color_from_u32(c);
		if (facade_stylesheet_has_font(style)) {
			int sz = facade_stylesheet_font_size(style);
			if (sz > 6) cockpit_theme.font_size = (float)sz;
		}
		log_info("cockpit: facade-kv stylesheet applied");
	} else {
		log_warn("cockpit: stylesheet parse failed");
	}

	facade_stylesheet_free(style);
	free(buf);
}
