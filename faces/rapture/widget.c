/* widget.c */
/* Clay render functions for each widget type */

#define CLAY_IMPLEMENTATION
#define _DEFAULT_SOURCE
#include "clay.h"
#include "renderers/raylib/clay_renderer_raylib.c"
#include "widget.h"
#include "rapture.h"
#include "../../facade/src/face/face.h"
#include <unistd.h>
#include "../../facade/src/com/wire.h"
#include "../../facade/src/log.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "GLFW/glfw3.h"
#include "rlgl.h"

extern volatile int g_capture_pending;
extern volatile uint16_t g_capture_surface;
extern volatile int g_running;
extern volatile int g_shutdown;
extern volatile int g_close_acked;

/* --- Per-window input ---
 * Raylib only tracks the primary OS window. Secondary GLFW windows set
 * this snapshot before their Clay layout; widgets must use these helpers
 * instead of raylib mouse/cursor APIs (those hit the wrong window). */
static int g_in_down;
static int g_in_pressed;
static int g_in_hand;
static int g_in_wheel_x, g_in_wheel_y;

int render_input_down(void) { return g_in_down; }
int render_input_pressed(void) { return g_in_pressed; }
void render_input_hand(void) { g_in_hand = 1; }

static void set_input(int down, int pressed) {
	g_in_down = down;
	g_in_pressed = pressed;
	g_in_hand = 0;
	g_in_wheel_x = 0;
	g_in_wheel_y = 0;
}

/* --- Theme --- */

typedef struct {
	Clay_Color bg;
	Clay_Color surface;
	Clay_Color text;
	Clay_Color text_dim;
	Clay_Color border;
	Clay_Color accent;
	Clay_Color hover;
	Clay_Color pressed;
	Clay_Color sep;
	int body_size;
	int small_size;
	int tiny_size;
} RaptureTheme;

static RaptureTheme g_theme = {
	.bg        = { 255, 248, 232, 255 },
	.surface   = { 255, 253, 240, 255 },
	.text      = { 139,  90,   0, 255 },
	.text_dim  = { 160, 130,  80, 255 },
	.border    = { 218, 165,  32, 255 },
	.accent    = { 184, 134,  11, 255 },
	.hover     = { 255, 240, 180, 255 },
	.pressed   = { 218, 165,  32, 255 },
	.sep       = { 218, 165,  32,  80 },
	.body_size = 18,
	.small_size = 16,
	.tiny_size = 14,
};

static Clay_Color hex_color(uint32_t hex, uint8_t alpha) {
	return (Clay_Color){
		(float)((hex >> 16) & 0xFF),
		(float)((hex >> 8) & 0xFF),
		(float)(hex & 0xFF),
		(float)alpha
	};
}

static Clay_Color parse_colour(const char *s, Clay_Color def) {
	if (!s || !*s) return def;
	if (s[0] == '#') {
		unsigned int r = 0, g = 0, b = 0;
		if (sscanf(s + 1, "%02x%02x%02x", &r, &g, &b) == 3)
			return (Clay_Color){ (float)r, (float)g, (float)b, 255 };
	}
	return def;
}

/* --- Globals --- */

static RaptureTree *g_tree;
static facade_face_conn_t *g_face;
static uint16_t g_session_id;
static uint16_t g_surface_id;
static RenderFn g_table[WIDGET_MARKDOWN + 1];

#define MAX_NOTEBOOKS 64
static int g_nb_active[MAX_NOTEBOOKS];

void render_children(RaptureWidget *w) {
	for (int i = 0; i < w->child_count; i++) {
		RaptureWidget *child = rapture_find(g_tree, w->children[i]);
		if (child) {
			int op = child->type;
			if (op >= 0 && op <= WIDGET_MARKDOWN && g_table[op])
				g_table[op](child);
		}
	}
}

static void send_signal(RaptureWidget *w, int32_t prop) {
	const char *sig = rapture_get_str(w, prop, NULL);
	if (sig && g_face && g_surface_id)
		facade_face_send_signal_string(g_face, g_session_id, g_surface_id, sig, NULL);
}

/* --- Widget render functions --- */

static void r_app(RaptureWidget *w) {
	render_children(w);
}

static void r_window(RaptureWidget *w) {
	CLAY(CLAY_IDI("window", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(16), .childGap = 8 },
		.backgroundColor = g_theme.bg,
	}) {
		render_children(w);
	}
}

static void r_box(RaptureWidget *w) {
	Clay_LayoutConfig layout = {
		.sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
		.padding = CLAY_PADDING_ALL(8),
		.childGap = 8,
	};
	const char *orient = rapture_get_str(w, PROP_ORIENTATION, NULL);
	layout.layoutDirection = (orient && strcmp(orient, "horizontal") == 0)
		? CLAY_LEFT_TO_RIGHT : CLAY_TOP_TO_BOTTOM;

	CLAY(CLAY_IDI("box", w->id), { .layout = layout, .backgroundColor = g_theme.surface, .cornerRadius = CLAY_CORNER_RADIUS(6), .border = { .color = g_theme.border, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_label(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("label", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
	}
}

static void r_button(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "Button");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("button", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 12, 12, 4, 6 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = Clay_Hovered() ? (render_input_down() ? g_theme.pressed : g_theme.hover) : g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		if (Clay_Hovered()) render_input_hand();
		if (Clay_Hovered() && render_input_pressed())
			send_signal(w, PROP_ONCLICK);
		int pressed = render_input_down();
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = pressed ? g_theme.surface : g_theme.text }));
	}
}

static void r_entry(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("entry", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 10, 10, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text_dim }));
	}
}

static void r_link(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "link");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("link", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		if (Clay_Hovered()) render_input_hand();
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = Clay_Hovered() ? g_theme.accent : (Clay_Color){140, 100, 30, 255} }));
	}
}

static void r_separator(RaptureWidget *w) {
	const char *orient = rapture_get_str(w, PROP_ORIENTATION, NULL);
	if (orient && strcmp(orient, "vertical") == 0)
		CLAY(CLAY_IDI("sep", w->id), { .layout = { .sizing = { CLAY_SIZING_FIXED(1), CLAY_SIZING_GROW(0) } }, .backgroundColor = g_theme.sep }) {}
	else
		CLAY(CLAY_IDI("sep", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = g_theme.sep }) {}
}

static void r_scroll(RaptureWidget *w) {
	CLAY(CLAY_IDI("scroll", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } }, .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
		render_children(w);
	}
}

static void r_notebook(RaptureWidget *w) {
	int idx = w->id % MAX_NOTEBOOKS;
	int active = g_nb_active[idx];
	if (active >= w->child_count) active = 0;

	CLAY(CLAY_IDI("nb-tabs", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .layoutDirection = CLAY_LEFT_TO_RIGHT, .childGap = 2, .padding = { 8, 8, 4, 4 } },
		.backgroundColor = g_theme.surface,
	}) {
		for (int i = 0; i < w->child_count; i++) {
			RaptureWidget *tab = rapture_find(g_tree, w->children[i]);
			const char *text = tab ? rapture_get_str(tab, PROP_TEXT, "Tab") : "Tab";
			Clay_String ct = { .chars = text, .length = strlen(text) };
			int is_active = (i == active);
			CLAY(CLAY_IDI("nb-tab", tab ? tab->id : w->id + i), {
				.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = { 12, 12, 4, 4 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
				.backgroundColor = is_active ? g_theme.accent : (Clay_Hovered() ? g_theme.hover : g_theme.surface),
				.cornerRadius = CLAY_CORNER_RADIUS(4),
			}) {
				if (Clay_Hovered()) render_input_hand();
				if (Clay_Hovered() && render_input_pressed())
					g_nb_active[idx] = i;
				CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = is_active ? g_theme.surface : g_theme.text }));
			}
		}
	}

	CLAY(CLAY_IDI("nb-body", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(8) }
	}) {
		RaptureWidget *child = rapture_find(g_tree, w->children[active]);
		if (child) {
			int op = child->type;
			if (op >= 0 && op <= WIDGET_MARKDOWN && g_table[op])
				g_table[op](child);
		}
	}
}

static void r_hspacer(RaptureWidget *w) {
	int64_t width = rapture_get_int(w, PROP_WIDTH, 20);
	CLAY(CLAY_IDI("hsp", w->id), { .layout = { .sizing = { CLAY_SIZING_FIXED(width), CLAY_SIZING_GROW(0) } } }) {}
}

static void r_vspacer(RaptureWidget *w) {
	int64_t height = rapture_get_int(w, PROP_HEIGHT, 20);
	CLAY(CLAY_IDI("vsp", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height) } } }) {}
}

static void r_image(RaptureWidget *w) {
	int64_t pw = rapture_get_int(w, PROP_WIDTH, 32);
	int64_t ph = rapture_get_int(w, PROP_HEIGHT, 32);
	CLAY(CLAY_IDI("image", w->id), { .layout = { .sizing = { CLAY_SIZING_FIXED(pw), CLAY_SIZING_FIXED(ph) } }, .backgroundColor = g_theme.sep }) {}
}

static void r_textarea(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("textarea", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(120) }, .padding = { 10, 10, 6, 6 } },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
	}
}

static void r_stepper(RaptureWidget *w) {
	int64_t val = rapture_get_int(w, PROP_VALUE, 0);
	char buf[32];
	snprintf(buf, sizeof(buf), "%ld", (long)val);
	Clay_String vt = { .chars = buf, .length = strlen(buf) };

	CLAY(CLAY_IDI("stepper", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .layoutDirection = CLAY_LEFT_TO_RIGHT, .childGap = 4, .padding = CLAY_PADDING_ALL(4) },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
	}) {
		Clay_String minus = { .chars = "-", .length = 1 };
		CLAY(CLAY_IDI("st-", w->id), {
			.layout = { .sizing = { CLAY_SIZING_FIXED(32), CLAY_SIZING_GROW(0) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
			.backgroundColor = Clay_Hovered() ? g_theme.hover : g_theme.surface,
			.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
			.cornerRadius = CLAY_CORNER_RADIUS(4),
		}) {
			if (Clay_Hovered()) render_input_hand();
			if (Clay_Hovered() && render_input_pressed()) {
				int64_t step = rapture_get_int(w, PROP_STEP, 1);
				int64_t min = rapture_get_int(w, PROP_MIN, 0);
				int64_t new_val = val - step;
				if (new_val < min) new_val = min;
				rapture_set_int(w, PROP_VALUE, new_val);
				send_signal(w, PROP_ONCHANGE);
			}
			CLAY_TEXT(minus, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
		}

		CLAY(CLAY_IDI("st-v", w->id), {
			.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } }
		}) {
			CLAY_TEXT(vt, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
		}

		Clay_String plus = { .chars = "+", .length = 1 };
		CLAY(CLAY_IDI("st+", w->id), {
			.layout = { .sizing = { CLAY_SIZING_FIXED(32), CLAY_SIZING_GROW(0) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
			.backgroundColor = Clay_Hovered() ? g_theme.hover : g_theme.surface,
			.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
			.cornerRadius = CLAY_CORNER_RADIUS(4),
		}) {
			if (Clay_Hovered()) render_input_hand();
			if (Clay_Hovered() && render_input_pressed()) {
				int64_t step = rapture_get_int(w, PROP_STEP, 1);
				int64_t max = rapture_get_int(w, PROP_MAX, 100);
				int64_t new_val = val + step;
				if (new_val > max) new_val = max;
				rapture_set_int(w, PROP_VALUE, new_val);
				send_signal(w, PROP_ONCHANGE);
			}
			CLAY_TEXT(plus, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
		}
	}
}

static void r_slider(RaptureWidget *w) {
	int64_t val = rapture_get_int(w, PROP_VALUE, 0);
	int64_t min = rapture_get_int(w, PROP_MIN, 0);
	int64_t max = rapture_get_int(w, PROP_MAX, 100);
	float ratio = (max > min) ? (float)(val - min) / (float)(max - min) : 0.0f;
	if (ratio < 0) ratio = 0;
	if (ratio > 1) ratio = 1;

	CLAY(CLAY_IDI("slider", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(24) }, .padding = { 4, 4, 8, 8 } },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		CLAY(CLAY_IDI("sl-fill", w->id), {
			.layout = { .sizing = { CLAY_SIZING_PERCENT(ratio), CLAY_SIZING_GROW(0) } },
			.backgroundColor = g_theme.accent,
			.cornerRadius = CLAY_CORNER_RADIUS(4),
		}) {}
	}
}

static void r_checkbox(RaptureWidget *w) {
	int checked = rapture_get_bool(w, PROP_CHECKED, 0);
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };

	CLAY(CLAY_IDI("checkbox", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .layoutDirection = CLAY_LEFT_TO_RIGHT, .childGap = 8, .padding = { 8, 8, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
	}) {
		CLAY(CLAY_IDI("chk-box", w->id), {
			.layout = { .sizing = { CLAY_SIZING_FIXED(24), CLAY_SIZING_FIXED(24) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
			.backgroundColor = checked ? g_theme.accent : g_theme.surface,
			.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
			.cornerRadius = CLAY_CORNER_RADIUS(4),
		}) {
			if (Clay_Hovered()) render_input_hand();
			if (Clay_Hovered() && render_input_pressed()) {
				rapture_set_bool(w, PROP_CHECKED, !checked);
				checked = !checked;
				send_signal(w, PROP_ONCHANGE);
			}
			if (checked) {
				Clay_String mark = { .chars = "\xe2\x9c\x93", .length = 3 };
				CLAY_TEXT(mark, CLAY_TEXT_CONFIG({ .fontSize = g_theme.small_size, .fontId = FONT_BODY, .textColor = g_theme.surface }));
			}
		}
		if (text[0]) {
			CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
		}
	}
}

static void r_radio(RaptureWidget *w) {
	int checked = rapture_get_bool(w, PROP_CHECKED, 0);
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };

	CLAY(CLAY_IDI("radio", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .layoutDirection = CLAY_LEFT_TO_RIGHT, .childGap = 8, .padding = { 8, 8, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
	}) {
		CLAY(CLAY_IDI("rad-circ", w->id), {
			.layout = { .sizing = { CLAY_SIZING_FIXED(24), CLAY_SIZING_FIXED(24) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
			.backgroundColor = g_theme.surface,
			.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
			.cornerRadius = CLAY_CORNER_RADIUS(12),
		}) {
			if (Clay_Hovered()) render_input_hand();
			if (Clay_Hovered() && render_input_pressed()) {
				rapture_set_bool(w, PROP_CHECKED, 1);
				checked = 1;
				send_signal(w, PROP_ONCHANGE);
			}
			if (checked) {
				CLAY(CLAY_IDI("rad-fill", w->id), {
					.layout = { .sizing = { CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12) } },
					.backgroundColor = g_theme.accent,
					.cornerRadius = CLAY_CORNER_RADIUS(6),
				}) {}
			}
		}
		if (text[0]) {
			CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
		}
	}
}

static void r_combobox(RaptureWidget *w) {
	const char *options = rapture_get_str(w, PROP_OPTIONS, "");
	int selected = (int)rapture_get_int(w, PROP_SELECTED, 0);

	char buf[256];
	buf[0] = '\0';
	const char *p = options;
	int idx = 0;
	while (*p && idx < selected) {
		const char *comma = strchr(p, ',');
		if (!comma) { p = ""; break; }
		p = comma + 1;
		idx++;
	}
	if (*p) {
		const char *end = strchr(p, ',');
		int len = end ? (int)(end - p) : (int)strlen(p);
		if (len >= (int)sizeof(buf)) len = (int)sizeof(buf) - 1;
		memcpy(buf, p, len);
		buf[len] = '\0';
	}

	Clay_String ct = { .chars = buf, .length = strlen(buf) };
	CLAY(CLAY_IDI("combobox", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 10, 10, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = Clay_Hovered() ? g_theme.hover : g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		if (Clay_Hovered()) render_input_hand();
		if (Clay_Hovered() && render_input_pressed()) {
			int count = 1;
			for (const char *c = options; *c; c++) if (*c == ',') count++;
			int next = (selected + 1) % count;
			rapture_set_int(w, PROP_SELECTED, next);
			send_signal(w, PROP_ONCHANGE);
			const char *np = options;
			for (int i = 0; i < next && *np; i++) {
				np = strchr(np, ',');
				if (np) np++;
			}
			if (np && *np) {
				const char *ne = strchr(np, ',');
				int nl = ne ? (int)(ne - np) : (int)strlen(np);
				if (nl >= (int)sizeof(buf)) nl = (int)sizeof(buf) - 1;
				memcpy(buf, np, nl);
				buf[nl] = '\0';
				ct.chars = buf;
				ct.length = nl;
			}
		}
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
	}
}

static void r_progressbar(RaptureWidget *w) {
	int64_t val = rapture_get_int(w, PROP_VALUE, 0);
	int64_t max = rapture_get_int(w, PROP_MAX, 100);
	float ratio = (max > 0) ? (float)val / (float)max : 0.0f;
	if (ratio < 0) ratio = 0;
	if (ratio > 1) ratio = 1;

	CLAY(CLAY_IDI("progress", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(20) }, .padding = CLAY_PADDING_ALL(2) },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		CLAY(CLAY_IDI("prog-fill", w->id), {
			.layout = { .sizing = { CLAY_SIZING_PERCENT(ratio), CLAY_SIZING_GROW(0) } },
			.backgroundColor = g_theme.accent,
			.cornerRadius = CLAY_CORNER_RADIUS(4),
		}) {}
	}
}

static void r_menubar(RaptureWidget *w) {
	CLAY(CLAY_IDI("menubar", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4, .layoutDirection = CLAY_LEFT_TO_RIGHT }, .backgroundColor = g_theme.surface, .border = { .color = g_theme.border, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_menu(RaptureWidget *w) {
	CLAY(CLAY_IDI("menu", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(4), .childGap = 2 }, .backgroundColor = g_theme.surface, .cornerRadius = CLAY_CORNER_RADIUS(4), .border = { .color = g_theme.border, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_menuitem(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "item");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("menuitem", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = { 10, 10, 2, 2 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } }, .backgroundColor = Clay_Hovered() ? g_theme.hover : g_theme.surface }) {
		if (Clay_Hovered()) render_input_hand();
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.small_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
	}
}

static void r_toolbar(RaptureWidget *w) {
	CLAY(CLAY_IDI("toolbar", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4, .layoutDirection = CLAY_LEFT_TO_RIGHT }, .backgroundColor = g_theme.surface, .border = { .color = g_theme.border, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_toolitem(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("toolitem", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = { 8, 8, 2, 2 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = Clay_Hovered() ? g_theme.hover : g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
	}) {
		if (Clay_Hovered()) render_input_hand();
		if (Clay_Hovered() && render_input_pressed())
			send_signal(w, PROP_ONCLICK);
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.small_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
	}
}

static void r_statusbar(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("status", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(24) }, .padding = { 8, 8, 2, 2 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } }, .backgroundColor = g_theme.surface, .border = { .color = g_theme.border, .width = {1, 1, 1, 1} } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.tiny_size, .fontId = FONT_BODY, .textColor = g_theme.text_dim }));
	}
}

static void r_grid(RaptureWidget *w) {
	CLAY(CLAY_IDI("grid", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4 } }) {
		render_children(w);
	}
}

static void r_dialog(RaptureWidget *w) {
	const char *title = rapture_get_str(w, PROP_TITLE, "Dialog");
	Clay_String ct = { .chars = title, .length = strlen(title) };
	CLAY(CLAY_IDI("dialog", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(16), .childGap = 8 },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(8),
		.border = { .color = g_theme.accent, .width = {2, 2, 2, 2} },
	}) {
		CLAY(CLAY_IDI("dialog-title", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
			CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.accent }));
		}
		render_children(w);
	}
}

static void r_filepicker(RaptureWidget *w) {
	const char *label = rapture_get_str(w, PROP_TEXT, "Browse...");
	Clay_String ct = { .chars = label, .length = strlen(label) };
	CLAY(CLAY_IDI("filepicker", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 12, 12, 4, 6 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = Clay_Hovered() ? (render_input_down() ? g_theme.pressed : g_theme.hover) : g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		if (Clay_Hovered()) render_input_hand();
		if (Clay_Hovered() && render_input_pressed())
			send_signal(w, PROP_ONCHANGE);
		int pressed = render_input_down();
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = pressed ? g_theme.surface : g_theme.text }));
	}
}

static void r_markdown(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("markdown", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(200) }, .padding = { 10, 10, 6, 6 } },
		.backgroundColor = g_theme.surface,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
	}) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
	}
}

static void r_emoji(RaptureWidget *w) {
	const char *emoji = rapture_get_str(w, PROP_CHAR, "");
	int64_t sz = rapture_get_int(w, PROP_SIZE, 24);
	const char *colour = rapture_get_str(w, PROP_COLOUR, NULL);
	Clay_Color fg = parse_colour(colour, g_theme.text);
	int font_sz = (int)(sz * 0.8);

	CLAY(CLAY_IDI("emoji", w->id), {
		.layout = { .sizing = { CLAY_SIZING_FIXED((int)sz), CLAY_SIZING_FIXED((int)sz) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
	}) {
		if (Clay_Hovered()) render_input_hand();
		if (Clay_Hovered() && render_input_pressed())
			send_signal(w, PROP_ONCLICK);
		Clay_String ct = { .chars = emoji, .length = strlen(emoji) };
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = font_sz > 0 ? font_sz : 16, .fontId = FONT_BODY, .textColor = fg }));
	}
}

static void r_title(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	int64_t sz = rapture_get_int(w, PROP_SIZE, 14);
	const char *colour = rapture_get_str(w, PROP_COLOUR, NULL);
	const char *bg = rapture_get_str(w, PROP_BG_COLOUR, NULL);
	const char *align = rapture_get_str(w, PROP_ALIGN, "left");
	Clay_Color fg = parse_colour(colour, g_theme.text);
	Clay_Color bgc = parse_colour(bg, (Clay_Color){ 0, 0, 0, 0 });

	Clay_ChildAlignment ca = { .y = CLAY_ALIGN_Y_CENTER };
	if (strcmp(align, "center") == 0) ca.x = CLAY_ALIGN_X_CENTER;
	else if (strcmp(align, "right") == 0) ca.x = CLAY_ALIGN_X_RIGHT;

	CLAY(CLAY_IDI("title", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED((int)(sz + 16)) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = ca },
		.backgroundColor = bgc.a > 0 ? bgc : g_theme.surface,
	}) {
		Clay_String ct = { .chars = text, .length = strlen(text) };
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = (int)sz, .fontId = FONT_BODY, .textColor = fg }));
	}
}

static void r_expander(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "Expand");
	int expanded = rapture_get_bool(w, PROP_EXPANDED, 0);
	(void)expanded;

	CLAY(CLAY_IDI("expander", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 4 },
	}) {
		CLAY(CLAY_IDI("exp-header", w->id), {
			.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .padding = { 8, 8, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
			.backgroundColor = Clay_Hovered() ? g_theme.hover : g_theme.surface,
			.cornerRadius = CLAY_CORNER_RADIUS(4),
			.border = { .color = g_theme.border, .width = {1, 1, 1, 1} },
		}) {
			if (Clay_Hovered()) render_input_hand();
			if (Clay_Hovered() && render_input_pressed())
				send_signal(w, PROP_ONCHANGE);
			const char *arrow = expanded ? "▼ " : "▶ ";
			char buf[256];
			snprintf(buf, sizeof(buf), "%s%s", arrow, text);
			Clay_String ct = { .chars = buf, .length = strlen(buf) };
			CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = g_theme.body_size, .fontId = FONT_BODY, .textColor = g_theme.text }));
		}
		if (expanded)
			render_children(w);
	}
}

/* --- Render table --- */

static RenderFn render_table_default[WIDGET_MARKDOWN + 1] = {
	[WIDGET_APP]              = r_app,
	[WIDGET_WINDOW]           = r_window,
	[WIDGET_BOX]              = r_box,
	[WIDGET_LABEL]            = r_label,
	[WIDGET_SCROLLEDVIEWPORT] = r_scroll,
	[WIDGET_NOTEBOOK]         = r_notebook,
	[WIDGET_HSPACER]          = r_hspacer,
	[WIDGET_VSPACER]          = r_vspacer,
	[WIDGET_IMAGE]            = r_image,
	[WIDGET_SEPARATOR]        = r_separator,
	[WIDGET_LINK]             = r_link,
	[WIDGET_ENTRY]            = r_entry,
	[WIDGET_TEXTAREA]         = r_textarea,
	[WIDGET_STEPPER]          = r_stepper,
	[WIDGET_SLIDER]           = r_slider,
	[WIDGET_BUTTON]           = r_button,
	[WIDGET_CHECKBOX]         = r_checkbox,
	[WIDGET_RADIO]            = r_radio,
	[WIDGET_COMBOBOX]         = r_combobox,
	[WIDGET_PROGRESSBAR]      = r_progressbar,
	[WIDGET_MENUBAR]          = r_menubar,
	[WIDGET_MENU]             = r_menu,
	[WIDGET_MENUITEM]         = r_menuitem,
	[WIDGET_TOOLBAR]          = r_toolbar,
	[WIDGET_TOOLITEM]         = r_toolitem,
	[WIDGET_STATUSBAR]        = r_statusbar,
	[WIDGET_GRID]             = r_grid,
	[WIDGET_FILEPICKER]       = r_filepicker,
	[WIDGET_DIALOG]           = r_dialog,
	[WIDGET_EMOJI]            = r_emoji,
	[WIDGET_TITLE]            = r_title,
	[WIDGET_EXPANDER]         = r_expander,
	[WIDGET_MARKDOWN]         = r_markdown,
};

void render_table_init(RenderFn *table) {
	g_tree = NULL;
	memcpy(table, render_table_default, sizeof(render_table_default));
}

void render_set_tree(RaptureTree *tree) {
	g_tree = tree;
	for (int i = 0; i <= WIDGET_MARKDOWN; i++)
		g_table[i] = render_table_default[i];
}

void render_set_face(facade_face_conn_t *face, uint16_t session_id, uint16_t surface_id) {
	g_session_id = session_id;
	g_face = face;
	g_surface_id = surface_id;
}

/* --- Font / stylesheet --- */

static Font g_fonts[1];
static facade_stylesheet_t *g_style = NULL;
static int g_style_loaded = 0;

static void apply_stylesheet(void) {
	if (!g_style_loaded || !g_style) return;

	uint32_t c;
	if ((c = facade_stylesheet_color(g_style, "bg", 0)))
		g_theme.bg = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "surface", 0)))
		g_theme.surface = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "text", 0)))
		g_theme.text = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "text_dim", 0)))
		g_theme.text_dim = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "border", 0)))
		g_theme.border = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "accent", 0)))
		g_theme.accent = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "hover", 0)))
		g_theme.hover = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "pressed", 0)))
		g_theme.pressed = hex_color(c, 255);
	if ((c = facade_stylesheet_color(g_style, "sep", 0)))
		g_theme.sep = hex_color(c, 80);

	if (facade_stylesheet_has_font(g_style)) {
		int sz = facade_stylesheet_font_size(g_style);
		g_theme.body_size = sz;
		g_theme.small_size = sz > 2 ? sz - 2 : sz;
		g_theme.tiny_size = sz > 4 ? sz - 4 : sz;
		g_fonts[FONT_BODY] = LoadFontEx(facade_stylesheet_font(g_style), sz, NULL, 0);
		if (g_fonts[FONT_BODY].glyphCount == 0) {
			log_warn("rapture: failed to load font '%s', using default", facade_stylesheet_font(g_style));
			g_fonts[FONT_BODY] = GetFontDefault();
		} else {
			log_info("rapture: loaded font '%s' size=%d", facade_stylesheet_font(g_style), sz);
		}
	} else {
		g_fonts[FONT_BODY] = GetFontDefault();
		log_info("rapture: using default font");
	}

	Clay_SetMeasureTextFunction(Raylib_MeasureText, g_fonts);
}

void render_apply_stylesheet(uint8_t dialect, const char *content, uint32_t len) {
	if (dialect == STYLE_DIALECT_FACADE_KV) {
		char *text = malloc(len + 1);
		if (text) {
			memcpy(text, content, len);
			text[len] = '\0';
			if (!g_style) g_style = facade_stylesheet_alloc();
			if (g_style) {
				facade_parse_stylesheet(text, g_style);
				g_style_loaded = 1;
			}
			free(text);
			log_info("rapture: stylesheet received (%u bytes)", len);
		}
	}
}

/* --- Init / loop --- */

/* One OS window per top-level Window[] (same rule as veneer). */
typedef struct {
	void *glfw;       /* secondary GLFWwindow*; NULL → raylib primary */
	uint32_t wid;     /* Window widget id */
	int open;
	int w, h;
} RaptureOSWin;

static RaptureOSWin g_os[RAPTURE_MAX_OS_WINDOWS];
static int g_os_count;
static int g_primary_open = 1;

static int collect_windows(RaptureTree *tree, uint32_t *ids, int max) {
	RaptureWidget *root = rapture_find(tree, tree->root_id);
	if (!root) return 0;
	if (root->type == WIDGET_WINDOW) {
		if (max < 1) return 0;
		ids[0] = root->id;
		return 1;
	}
	if (root->type == WIDGET_APP) {
		int n = 0;
		for (int i = 0; i < root->child_count && n < max; i++) {
			RaptureWidget *c = rapture_find(tree, root->children[i]);
			if (c && c->type == WIDGET_WINDOW)
				ids[n++] = c->id;
		}
		/* Fallback: App with no Window children — treat first child as content window. */
		if (n == 0 && root->child_count > 0 && max > 0) {
			ids[0] = root->children[0];
			return 1;
		}
		return n;
	}
	/* Non-App/non-Window root: single window. */
	if (max < 1) return 0;
	ids[0] = root->id;
	return 1;
}

static void set_2d_projection(int w, int h) {
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	rlViewport(0, 0, w, h);
	rlMatrixMode(RL_PROJECTION);
	rlLoadIdentity();
	rlOrtho(0, w, h, 0, 0.0f, 1.0f);
	rlMatrixMode(RL_MODELVIEW);
	rlLoadIdentity();
}

static void window_props(RaptureWidget *win, int *w, int *h, const char **title) {
	*w = win ? (int)rapture_get_int(win, PROP_WIDTH, 800) : 800;
	*h = win ? (int)rapture_get_int(win, PROP_HEIGHT, 600) : 600;
	*title = win ? rapture_get_str(win, PROP_TITLE, "Rapture") : "Rapture";
}

int render_init(RaptureWidget *root, facade_face_conn_t *face) {
	(void)root;
	(void)face;
	uint64_t clayMemSize = Clay_MinMemorySize();
	Clay_Arena clayArena = Clay_CreateArenaWithCapacityAndMemory(clayMemSize, malloc(clayMemSize));

	uint32_t ids[RAPTURE_MAX_OS_WINDOWS];
	int n = collect_windows(g_tree, ids, RAPTURE_MAX_OS_WINDOWS);
	if (n <= 0) {
		ids[0] = g_tree->root_id;
		n = 1;
	}

	int win_w = 800, win_h = 600;
	const char *title = "Rapture";
	RaptureWidget *first = rapture_find(g_tree, ids[0]);
	window_props(first, &win_w, &win_h, &title);

	Clay_Initialize(clayArena, (Clay_Dimensions){(float)win_w, (float)win_h},
	                (Clay_ErrorHandler){NULL, 0});
	Clay_Raylib_Initialize(win_w, win_h, title, FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);

	g_fonts[FONT_BODY] = GetFontDefault();
	Clay_SetMeasureTextFunction(Raylib_MeasureText, g_fonts);

	memset(g_os, 0, sizeof(g_os));
	g_os_count = n;
	g_primary_open = 1;

	for (int i = 0; i < n; i++) {
		g_os[i].wid = ids[i];
		g_os[i].open = 1;
		RaptureWidget *w = rapture_find(g_tree, ids[i]);
		window_props(w, &g_os[i].w, &g_os[i].h, &title);
		if (i == 0) {
			g_os[i].glfw = NULL; /* raylib primary */
			log_info("window[0]: %dx%d '%s' (primary)", g_os[i].w, g_os[i].h, title);
		} else {
			void *share = GetWindowHandle();
			GLFWwindow *sec = glfwCreateWindow(g_os[i].w, g_os[i].h, title, NULL,
			                                   (GLFWwindow *)share);
			if (!sec) {
				log_error("window[%d]: glfwCreateWindow failed", i);
				g_os[i].open = 0;
				continue;
			}
			/* Cascade so both are visible and grabbable. */
			int px = 0, py = 0, pw = 0, ph = 0;
			glfwGetWindowPos((GLFWwindow *)share, &px, &py);
			glfwGetWindowSize((GLFWwindow *)share, &pw, &ph);
			glfwSetWindowPos(sec, px + pw + 24 + (i - 1) * 24, py + (i - 1) * 24);
			g_os[i].glfw = sec;
			log_info("window[%d]: %dx%d '%s' (secondary)", i, g_os[i].w, g_os[i].h, title);
		}
	}
	return 0;
}

static void destroy_secondary(RaptureOSWin *ow) {
	if (ow->glfw) {
		glfwDestroyWindow((GLFWwindow *)ow->glfw);
		ow->glfw = NULL;
	}
	ow->open = 0;
}

static int os_open_count(void) {
	int n = 0;
	if (g_primary_open) n++;
	for (int i = 1; i < g_os_count; i++)
		if (g_os[i].open) n++;
	return n;
}

static RaptureWidget *window_widget(RaptureTree *tree, uint32_t wid) {
	return rapture_find(tree, wid);
}

static void draw_window_widget(RaptureTree *tree, uint32_t wid) {
	RaptureWidget *w = window_widget(tree, wid);
	if (!w) return;
	int op = w->type;
	if (op >= 0 && op <= WIDGET_MARKDOWN && g_table[op])
		g_table[op](w);
}

/* Render one OS window's subtree. Assumes the correct GL context is current
 * and the projection already matches that window's framebuffer. */
static Clay_RenderCommandArray layout_window(RaptureTree *tree, uint32_t wid,
                                            int fbw, int fbh,
                                            Clay_Vector2 pointer, int pointer_down,
                                            int wheel_x, int wheel_y) {
	Clay_SetLayoutDimensions((Clay_Dimensions){ (float)fbw, (float)fbh });
	Clay_SetPointerState(pointer, pointer_down);
	if (wheel_x || wheel_y)
		Clay_UpdateScrollContainers(true, (Clay_Vector2){ (float)wheel_x, (float)wheel_y }, GetFrameTime());
	Clay_BeginLayout();
	draw_window_widget(tree, wid);
	return Clay_EndLayout(GetFrameTime());
}

void render_loop(RaptureTree *tree, facade_face_conn_t *face, uint16_t session_id, uint16_t surface_id) {
	g_face = face;
	g_session_id = session_id;
	g_surface_id = surface_id;
	apply_stylesheet();

	int multi = g_os_count > 1;

	while (g_running) {
		facade_face_drain(face);
		if (!g_running) break;

		/* --- Close bookkeeping --- */
		if (multi) {
			if (g_primary_open && WindowShouldClose()) {
				if (os_open_count() > 1) {
					/* Not the last window: hide primary, keep surface alive. */
					glfwHideWindow((GLFWwindow *)GetWindowHandle());
					g_primary_open = 0;
					log_info("rapture: primary closed, %d window(s) remain", os_open_count());
				} else {
					g_primary_open = 0;
					break; /* last window → user-close handshake below */
				}
			}
			for (int i = 1; i < g_os_count; i++) {
				RaptureOSWin *ow = &g_os[i];
				if (!ow->open || !ow->glfw) continue;
				if (glfwWindowShouldClose((GLFWwindow *)ow->glfw)) {
					int remain = os_open_count(); /* includes this window */
					destroy_secondary(ow);
					log_info("rapture: window[%d] closed, %d remain", i, os_open_count());
					if (remain <= 1)
						break; /* last OS window → exit after this pass */
				}
			}
			if (os_open_count() == 0)
				break;
		} else if (WindowShouldClose()) {
			break;
		}

		int any_drawn = 0;

		/* --- Primary (raylib) --- */
		if (g_primary_open && IsWindowReady() && !IsWindowMinimized()) {
			int pw = GetScreenWidth();
			int ph = GetScreenHeight();
			Vector2 mp = GetMousePosition();
			int down = IsMouseButtonDown(MOUSE_LEFT_BUTTON);
			int pressed = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
			Vector2 wheel = GetMouseWheelMoveV();

			set_input(down, pressed);
			g_in_wheel_x = (int)wheel.x;
			g_in_wheel_y = (int)wheel.y;

			Clay_RenderCommandArray cmds =
				layout_window(tree, g_os[0].wid, pw, ph,
				              (Clay_Vector2){ mp.x, mp.y }, down,
				              g_in_wheel_x, g_in_wheel_y);

			BeginDrawing();
			ClearBackground((Color){ (int)g_theme.bg.r, (int)g_theme.bg.g, (int)g_theme.bg.b, (int)g_theme.bg.a });
			Clay_Raylib_Render(cmds, g_fonts);
			if (g_in_hand) SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
			EndDrawing();
			any_drawn = 1;
		} else if (g_primary_open && IsWindowReady() && IsWindowMinimized()) {
			/* Minimized primary: keep draining IPC without drawing (VSYNC stall). */
			usleep(10000);
		}

		/* --- Secondaries (raw GLFW + shared GL context) --- */
		for (int i = 1; i < g_os_count; i++) {
			RaptureOSWin *ow = &g_os[i];
			if (!ow->open || !ow->glfw) continue;
			GLFWwindow *sec = (GLFWwindow *)ow->glfw;
			if (glfwWindowShouldClose(sec)) continue;

			int fbw = 0, fbh = 0;
			glfwGetFramebufferSize(sec, &fbw, &fbh);
			if (fbw < 1 || fbh < 1) continue;

			double mx = 0, my = 0;
			glfwGetCursorPos(sec, &mx, &my);
			int down = glfwGetMouseButton(sec, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
			static int sec_was_down[RAPTURE_MAX_OS_WINDOWS];
			int pressed = down && !sec_was_down[i];
			sec_was_down[i] = down;

			/* Flush primary batch before switching contexts. */
			if (g_primary_open)
				rlDrawRenderBatchActive();

			glfwMakeContextCurrent(sec);
			set_2d_projection(fbw, fbh);
			set_input(down, pressed);

			Clay_RenderCommandArray cmds =
				layout_window(tree, ow->wid, fbw, fbh,
				              (Clay_Vector2){ (float)mx, (float)my }, down, 0, 0);

			ClearBackground((Color){ (int)g_theme.bg.r, (int)g_theme.bg.g, (int)g_theme.bg.b, (int)g_theme.bg.a });
			Clay_Raylib_Render(cmds, g_fonts);
			if (g_in_hand) {
				static GLFWcursor *hand_cur = NULL;
				if (!hand_cur) hand_cur = glfwCreateStandardCursor(GLFW_POINTING_HAND_CURSOR);
				glfwSetCursor(sec, hand_cur);
			}
			rlDrawRenderBatchActive();
			glfwSwapBuffers(sec);

			/* Restore primary context + projection for raylib EndDrawing path. */
			glfwMakeContextCurrent((GLFWwindow *)GetWindowHandle());
			if (g_primary_open)
				set_2d_projection(GetScreenWidth(), GetScreenHeight());
			any_drawn = 1;
		}

		/* Primary hidden/minimized: raylib is not polling — pump GLFW here. */
		if (!g_primary_open || (IsWindowReady() && IsWindowMinimized()))
			glfwPollEvents();

		if (!any_drawn && multi && g_running) {
			usleep(10000);
		}

		if (g_capture_pending) {
			g_capture_pending = 0;
			uint16_t cap_sid = g_capture_surface;
			/* Capture the primary framebuffer (raylib screen). */
			Image img = LoadImageFromScreen();
			int png_len = 0;
			unsigned char *png = ExportImageToMemory(img, ".png", &png_len);
			UnloadImage(img);
			if (png && png_len > 0) {
				log_info("rapture: surface %u captured %d bytes PNG", cap_sid, png_len);
				facade_face_send_capture_image(g_face, g_session_id, cap_sid, png, (uint32_t)png_len);
				MemFree(png);
			} else {
				log_warn("rapture: capture PNG encode failed for surface %u", cap_sid);
				facade_face_send_capture_image(g_face, g_session_id, cap_sid, NULL, 0);
			}
		}
	}

	/* User closed the last OS window: hide now (responsive), then CLOSE handshake.
	 * session_id MUST be the real one — 0 makes FACE_CLOSE miss the surface,
	 * process exits, crash recovery respawns the window (zombie loop). */
	int user_closed = !g_shutdown &&
	                  (multi ? (os_open_count() == 0) : WindowShouldClose());
	if (user_closed) {
		render_hide();
		facade_face_send_signal_string(face, session_id, surface_id, "exit", NULL);
		facade_face_close(face, session_id, surface_id);
		log_info("rapture: user close s%u/%u — waiting for CLOSE_ACK...",
		         session_id, surface_id);
		for (int i = 0; i < 200 && !g_close_acked; i++) {
			facade_face_drain(face);
			usleep(10000);
		}
		if (!g_close_acked)
			log_warn("rapture: close ACK timeout, forcing exit");
	} else if (g_shutdown && !g_close_acked) {
		/* Broker-initiated close: brief drain then gone. */
		for (int i = 0; i < 5; i++) {
			facade_face_drain(face);
			usleep(10000);
		}
	}

	/* Tear down secondaries before closing the raylib primary. */
	for (int i = 1; i < g_os_count; i++)
		if (g_os[i].open) destroy_secondary(&g_os[i]);

	Clay_Raylib_Close();
}

/* on_done can fire before render_init creates the raylib window —
 * RestoreWindow/MinimizeWindow assert on a NULL GLFW handle. */
void render_hide(void) {
	if (IsWindowReady()) MinimizeWindow();
	for (int i = 1; i < g_os_count; i++) {
		if (g_os[i].open && g_os[i].glfw)
			glfwHideWindow((GLFWwindow *)g_os[i].glfw);
	}
}
void render_show(void) {
	if (IsWindowReady()) RestoreWindow();
	for (int i = 1; i < g_os_count; i++) {
		if (g_os[i].open && g_os[i].glfw)
			glfwShowWindow((GLFWwindow *)g_os[i].glfw);
	}
}
