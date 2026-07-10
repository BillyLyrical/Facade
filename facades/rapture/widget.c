/* widget.c */
/* Clay render functions for each widget type */

#define CLAY_IMPLEMENTATION
#define _DEFAULT_SOURCE
#include "clay.h"
#include "renderers/raylib/clay_renderer_raylib.c"
#include "widget.h"
#include "rapture.h"
#include "../../masque/src/face/face.h"
#include "../../masque/src/com/wire.h"
#include "../../masque/src/log.h"
#include <string.h>
#include <stdlib.h>

#define C_BG_R 255
#define C_BG_G 248
#define C_BG_B 220
#define C_BG_A 255

#define C_BG        (Clay_Color){C_BG_R, C_BG_G, C_BG_B, C_BG_A}
#define C_SURFACE   (Clay_Color){255, 253, 240, 255}
#define C_TEXT      (Clay_Color){139, 90, 0, 255}
#define C_TEXT_DIM  (Clay_Color){160, 130, 80, 255}
#define C_BORDER    (Clay_Color){218, 165, 32, 255}
#define C_ACCENT    (Clay_Color){184, 134, 11, 255}
#define C_HOVER     (Clay_Color){255, 240, 180, 255}
#define C_PRESSED   (Clay_Color){218, 165, 32, 255}
#define C_SEP       (Clay_Color){218, 165, 32, 80}

static RaptureTree *g_tree;
static RenderFn g_table[WIDGET_DIALOG + 1];

void render_children(RaptureWidget *w) {
	for (int i = 0; i < w->child_count; i++) {
		RaptureWidget *child = rapture_find(g_tree, w->children[i]);
		if (child) {
			int op = child->type;
			if (op >= 0 && op <= WIDGET_DIALOG && g_table[op])
				g_table[op](child);
		}
	}
}

static void r_window(RaptureWidget *w) {
	CLAY(CLAY_IDI("window", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(16), .childGap = 8 },
		.backgroundColor = C_BG,
	}) {
		render_children(w);
	}
}

static void r_app(RaptureWidget *w) {
	render_children(w);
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

	CLAY(CLAY_IDI("box", w->id), { .layout = layout, .backgroundColor = C_SURFACE, .cornerRadius = CLAY_CORNER_RADIUS(6), .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_label(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("label", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 18, .fontId = FONT_BODY, .textColor = C_TEXT }));
	}
}

static void r_button(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "Button");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("button", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 12, 12, 4, 6 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = Clay_Hovered() ? (IsMouseButtonDown(MOUSE_LEFT_BUTTON) ? C_PRESSED : C_HOVER) : C_SURFACE,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = C_BORDER, .width = {1, 1, 1, 1} },
	}) {
		if (Clay_Hovered()) SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
		int pressed = IsMouseButtonDown(MOUSE_LEFT_BUTTON);
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 18, .fontId = FONT_BODY, .textColor = pressed ? C_SURFACE : C_TEXT }));
	}
}

static void r_entry(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("entry", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 10, 10, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = C_SURFACE,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = C_BORDER, .width = {1, 1, 1, 1} },
	}) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 18, .fontId = FONT_BODY, .textColor = C_TEXT_DIM }));
	}
}

static void r_link(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "link");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("link", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		if (Clay_Hovered()) SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 18, .fontId = FONT_BODY, .textColor = Clay_Hovered() ? C_ACCENT : (Clay_Color){140, 100, 30, 255} }));
	}
}

static void r_separator(RaptureWidget *w) {
	const char *orient = rapture_get_str(w, PROP_ORIENTATION, NULL);
	if (orient && strcmp(orient, "vertical") == 0)
		CLAY(CLAY_IDI("sep", w->id), { .layout = { .sizing = { CLAY_SIZING_FIXED(1), CLAY_SIZING_GROW(0) } }, .backgroundColor = C_SEP }) {}
	else
		CLAY(CLAY_IDI("sep", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = C_SEP }) {}
}

static void r_scroll(RaptureWidget *w) {
	CLAY(CLAY_IDI("scroll", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } }, .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
		render_children(w);
	}
}

static void r_statusbar(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("status", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(24) }, .padding = { 8, 8, 2, 2 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } }, .backgroundColor = C_SURFACE, .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 14, .fontId = FONT_BODY, .textColor = C_TEXT_DIM }));
	}
}

static void r_menubar(RaptureWidget *w) {
	CLAY(CLAY_IDI("menubar", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4, .layoutDirection = CLAY_LEFT_TO_RIGHT }, .backgroundColor = C_SURFACE, .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_menuitem(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "item");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_IDI("menuitem", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = { 10, 10, 2, 2 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } }, .backgroundColor = Clay_Hovered() ? C_HOVER : C_SURFACE }) {
		if (Clay_Hovered()) SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 16, .fontId = FONT_BODY, .textColor = C_TEXT }));
	}
}

static void r_toolbar(RaptureWidget *w) {
	CLAY(CLAY_IDI("toolbar", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4, .layoutDirection = CLAY_LEFT_TO_RIGHT }, .backgroundColor = C_SURFACE, .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_image(RaptureWidget *w) {
	int64_t pw = rapture_get_int(w, PROP_WIDTH, 32);
	int64_t ph = rapture_get_int(w, PROP_HEIGHT, 32);
	CLAY(CLAY_IDI("image", w->id), { .layout = { .sizing = { CLAY_SIZING_FIXED(pw), CLAY_SIZING_FIXED(ph) } }, .backgroundColor = C_SEP }) {}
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
		.backgroundColor = C_SURFACE,
		.cornerRadius = CLAY_CORNER_RADIUS(8),
		.border = { .color = C_ACCENT, .width = {2, 2, 2, 2} },
	}) {
		CLAY(CLAY_IDI("dialog-title", w->id), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
			CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 18, .fontId = FONT_BODY, .textColor = C_ACCENT }));
		}
		render_children(w);
	}
}

static void r_filepicker(RaptureWidget *w) {
	const char *label = rapture_get_str(w, PROP_TEXT, "Browse...");
	Clay_String ct = { .chars = label, .length = strlen(label) };
	CLAY(CLAY_IDI("filepicker", w->id), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 12, 12, 4, 6 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = Clay_Hovered() ? (IsMouseButtonDown(MOUSE_LEFT_BUTTON) ? C_PRESSED : C_HOVER) : C_SURFACE,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = C_BORDER, .width = {1, 1, 1, 1} },
	}) {
		if (Clay_Hovered()) SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
		int pressed = IsMouseButtonDown(MOUSE_LEFT_BUTTON);
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 18, .fontId = FONT_BODY, .textColor = pressed ? C_SURFACE : C_TEXT }));
	}
}

static RenderFn render_table_default[WIDGET_DIALOG + 1] = {
	[WIDGET_APP]              = r_app,
	[WIDGET_WINDOW]           = r_window,
	[WIDGET_BOX]              = r_box,
	[WIDGET_LABEL]            = r_label,
	[WIDGET_BUTTON]           = r_button,
	[WIDGET_ENTRY]            = r_entry,
	[WIDGET_LINK]             = r_link,
	[WIDGET_SEPARATOR]        = r_separator,
	[WIDGET_SCROLLEDVIEWPORT] = r_scroll,
	[WIDGET_STATUSBAR]        = r_statusbar,
	[WIDGET_MENUBAR]          = r_menubar,
	[WIDGET_MENUITEM]         = r_menuitem,
	[WIDGET_TOOLBAR]          = r_toolbar,
	[WIDGET_IMAGE]            = r_image,
	[WIDGET_GRID]             = r_grid,
	[WIDGET_FILEPICKER]       = r_filepicker,
	[WIDGET_DIALOG]           = r_dialog,
};

void render_table_init(RenderFn *table) {
	g_tree = NULL;
	memcpy(table, render_table_default, sizeof(render_table_default));
}

void render_set_tree(RaptureTree *tree) {
	g_tree = tree;
	for (int i = 0; i <= WIDGET_DIALOG; i++)
		g_table[i] = render_table_default[i];
}

static Font g_fonts[1];
static masque_stylesheet_t *g_style = NULL;
static int g_style_loaded = 0;

static void apply_stylesheet(void) {
	if (!g_style_loaded || !g_style) return;

	if (masque_stylesheet_has_font(g_style)) {
		g_fonts[FONT_BODY] = LoadFontEx(masque_stylesheet_font(g_style),
		                                masque_stylesheet_font_size(g_style),
		                                NULL, 0);
		if (g_fonts[FONT_BODY].glyphCount == 0) {
			log_warn("rapture: failed to load font '%s', using default",
			         masque_stylesheet_font(g_style));
			g_fonts[FONT_BODY] = GetFontDefault();
		} else {
			log_info("rapture: loaded font '%s' size=%d",
			         masque_stylesheet_font(g_style),
			         masque_stylesheet_font_size(g_style));
		}
	} else {
		g_fonts[FONT_BODY] = GetFontDefault();
		log_info("rapture: using default font");
	}

	Clay_SetMeasureTextFunction(Raylib_MeasureText, g_fonts);
}

void render_apply_stylesheet(uint8_t dialect, const char *content, uint32_t len) {
	if (dialect == STYLE_DIALECT_MASQUE_KV) {
		char *text = malloc(len + 1);
		if (text) {
			memcpy(text, content, len);
			text[len] = '\0';
			if (!g_style) g_style = masque_stylesheet_alloc();
			if (g_style) {
				masque_parse_stylesheet(text, g_style);
				g_style_loaded = 1;
			}
			free(text);
			log_info("rapture: stylesheet received (%u bytes)", len);
		}
	}
}

int render_init(RaptureWidget *root, masque_face_conn_t *face) {
	uint64_t clayMemSize = Clay_MinMemorySize();
	Clay_Arena clayArena = Clay_CreateArenaWithCapacityAndMemory(clayMemSize, malloc(clayMemSize));

	int win_w = root ? (int)rapture_get_int(root, PROP_WIDTH, 400) : 400;
	int win_h = root ? (int)rapture_get_int(root, PROP_HEIGHT, 300) : 300;
	const char *title = root ? rapture_get_str(root, PROP_TITLE, "Rapture") : "Rapture";

	Clay_Initialize(clayArena, (Clay_Dimensions){(float)win_w, (float)win_h},
	                (Clay_ErrorHandler){NULL, 0});
	Clay_Raylib_Initialize(win_w, win_h, title, FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);

	/* Use default font until stylesheet arrives */
	g_fonts[FONT_BODY] = GetFontDefault();
	Clay_SetMeasureTextFunction(Raylib_MeasureText, g_fonts);
	log_info("window: %dx%d '%s'", win_w, win_h, title);
	return 0;
}

void render_loop(RaptureTree *tree, masque_face_conn_t *face, uint16_t surface_id) {
	apply_stylesheet();
	while (!WindowShouldClose()) {
		masque_face_drain(face);

		Clay_SetLayoutDimensions((Clay_Dimensions){ (float)GetScreenWidth(), (float)GetScreenHeight() });
		Clay_SetPointerState((Clay_Vector2){ GetMousePosition().x, GetMousePosition().y }, IsMouseButtonDown(0));
		Clay_UpdateScrollContainers(true, (Clay_Vector2){ GetMouseWheelMoveV().x, GetMouseWheelMoveV().y }, GetFrameTime());

		if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
			for (int i = 0; i < tree->count; i++) {
				RaptureWidget *w = &tree->widgets[i];
				if (w->type == WIDGET_BUTTON || w->type == WIDGET_FILEPICKER) {
					const char *sig = rapture_get_str(w, w->type == WIDGET_BUTTON ? PROP_ONCLICK : PROP_ONCHANGE, NULL);
					if (sig && surface_id)
						masque_face_send_signal_string(face, surface_id, sig, NULL);
				}
			}
		}

		Clay_BeginLayout();
		RaptureWidget *root = rapture_find(tree, tree->root_id);
		if (root && root->type >= 0 && root->type <= WIDGET_DIALOG && g_table[root->type])
			g_table[root->type](root);
		Clay_RenderCommandArray cmds = Clay_EndLayout(GetFrameTime());

		BeginDrawing();
		ClearBackground((Color){C_BG_R, C_BG_G, C_BG_B, C_BG_A});
		Clay_Raylib_Render(cmds, g_fonts);
		EndDrawing();
	}

	Clay_Raylib_Close();
}
