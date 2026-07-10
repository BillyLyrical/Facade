#define CLAY_IMPLEMENTATION
#define _DEFAULT_SOURCE
#include "clay.h"
#include "renderers/raylib/clay_renderer_raylib.c"
#include "rapture.h"
#include "../../masque/src/face/face.h"
#include "../../masque/src/log.h"
#include "../../masque/src/masqued/parse/opcodes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#define MASQUE_LOG_FILE

#define C_BG_R 245
#define C_BG_G 245
#define C_BG_B 248
#define C_BG_A 255

#define C_BG      (Clay_Color){C_BG_R, C_BG_G, C_BG_B, C_BG_A}
#define C_SURFACE (Clay_Color){255, 255, 255, 255}
#define C_TEXT    (Clay_Color){40, 40, 45, 255}
#define C_TEXT_DIM (Clay_Color){120, 120, 130, 255}
#define C_BORDER  (Clay_Color){220, 220, 225, 255}
#define C_ACCENT  (Clay_Color){70, 100, 180, 255}
#define C_HOVER   (Clay_Color){235, 238, 248, 255}
#define C_SEP     (Clay_Color){230, 230, 235, 255}

static RaptureTree tree;
static masque_face_conn_t *face = NULL;
static Font fonts[1];
static uint16_t g_surface_id = 0;

#define FONT_BODY 0

typedef void (*RenderFn)(RaptureWidget *w);
static RenderFn render_table[WIDGET_GRID + 1];

static void render_children(RaptureWidget *w) {
	for (int i = 0; i < w->child_count; i++) {
		RaptureWidget *child = rapture_find(&tree, w->children[i]);
		if (child) {
			log_debug("rapture: render child[%d] id=%u type=%d", i, w->children[i], child->type);
			int op = child->type;
			if (op >= 0 && op <= WIDGET_GRID && render_table[op])
				render_table[op](child);
		} else {
			log_debug("rapture: render child[%d] id=%u NOT FOUND", i, w->children[i]);
		}
	}
}

static void r_window(RaptureWidget *w) {
	CLAY(CLAY_ID("Window"), {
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

	CLAY(CLAY_ID("Box"), { .layout = layout, .backgroundColor = C_SURFACE, .cornerRadius = CLAY_CORNER_RADIUS(6), .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_label(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_ID("Label"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 14, .fontId = FONT_BODY, .textColor = C_TEXT }));
	}
}

static void r_button(RaptureWidget *w) {
	int hovered = Clay_Hovered();
	Clay_Color bg = hovered ? C_HOVER : C_SURFACE;
	const char *text = rapture_get_str(w, PROP_TEXT, "Button");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_ID("Button"), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 12, 12, 4, 4 }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = bg,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = C_BORDER, .width = {1, 1, 1, 1} },
	}) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 14, .fontId = FONT_BODY, .textColor = C_TEXT }));
	}
}

static void r_entry(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_ID("Entry"), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = { 10, 10, 4, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = C_SURFACE,
		.cornerRadius = CLAY_CORNER_RADIUS(4),
		.border = { .color = C_BORDER, .width = {1, 1, 1, 1} },
	}) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 14, .fontId = FONT_BODY, .textColor = C_TEXT_DIM }));
	}
}

static void r_link(RaptureWidget *w) {
	int hovered = Clay_Hovered();
	const char *text = rapture_get_str(w, PROP_TEXT, "link");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_ID("Link"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = CLAY_PADDING_ALL(8), .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 14, .fontId = FONT_BODY, .textColor = hovered ? C_ACCENT : (Clay_Color){70, 90, 160, 255} }));
	}
}

static void r_separator(RaptureWidget *w) {
	const char *orient = rapture_get_str(w, PROP_ORIENTATION, NULL);
	if (orient && strcmp(orient, "vertical") == 0)
		CLAY(CLAY_ID("Sep"), { .layout = { .sizing = { CLAY_SIZING_FIXED(1), CLAY_SIZING_GROW(0) } }, .backgroundColor = C_SEP }) {}
	else
		CLAY(CLAY_ID("Sep"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = C_SEP }) {}
}

static void r_scroll(RaptureWidget *w) {
	CLAY(CLAY_ID("Scroll"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } }, .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
		render_children(w);
	}
}

static void r_statusbar(RaptureWidget *w) {
	const char *text = rapture_get_str(w, PROP_TEXT, "");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_ID("Status"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(24) }, .padding = { 8, 8, 2, 2 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } }, .backgroundColor = C_SURFACE, .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 12, .fontId = FONT_BODY, .textColor = C_TEXT_DIM }));
	}
}

static void r_menubar(RaptureWidget *w) {
	CLAY(CLAY_ID("MenuBar"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(32) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4, .layoutDirection = CLAY_LEFT_TO_RIGHT }, .backgroundColor = C_SURFACE, .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_menuitem(RaptureWidget *w) {
	int hovered = Clay_Hovered();
	const char *text = rapture_get_str(w, PROP_TEXT, "item");
	Clay_String ct = { .chars = text, .length = strlen(text) };
	CLAY(CLAY_ID("MenuItem"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(28) }, .padding = { 10, 10, 2, 2 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } }, .backgroundColor = hovered ? C_HOVER : C_SURFACE }) {
		CLAY_TEXT(ct, CLAY_TEXT_CONFIG({ .fontSize = 13, .fontId = FONT_BODY, .textColor = C_TEXT }));
	}
}

static void r_toolbar(RaptureWidget *w) {
	CLAY(CLAY_ID("ToolBar"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4, .layoutDirection = CLAY_LEFT_TO_RIGHT }, .backgroundColor = C_SURFACE, .border = { .color = C_BORDER, .width = {1, 1, 1, 1} } }) {
		render_children(w);
	}
}

static void r_image(RaptureWidget *w) {
	int64_t pw = rapture_get_int(w, PROP_WIDTH, 32);
	int64_t ph = rapture_get_int(w, PROP_HEIGHT, 32);
	CLAY(CLAY_ID("Image"), { .layout = { .sizing = { CLAY_SIZING_FIXED(pw), CLAY_SIZING_FIXED(ph) } }, .backgroundColor = C_SEP }) {}
}

static void r_grid(RaptureWidget *w) {
	CLAY(CLAY_ID("Grid"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(4), .childGap = 4 } }) {
		render_children(w);
	}
}

static RenderFn render_table_init[WIDGET_GRID + 1] = {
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
};

static void on_widget(uint16_t sid, int32_t wtype, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
	(void)sid;
	RaptureTree *t = ud;
	RaptureWidget *w = rapture_add(t, nid, wtype);
	if (t->count == 1) t->root_id = nid;
	if (w && child_ids && child_count > 0) {
		int n = child_count < RAPTURE_MAX_CHILDREN ? child_count : RAPTURE_MAX_CHILDREN;
		memcpy(w->children, child_ids, n * sizeof(uint32_t));
		w->child_count = n;
	}
	log_debug("rapture: widget type=%d node=%u children=%d", wtype, nid, w->child_count);
}

static void on_prop(uint16_t sid, uint32_t nid, int32_t pkey,
                     uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)sid; (void)len;
	RaptureWidget *w = rapture_find(ud, nid);
	if (!w) return;
	switch (type) {
	case TAG_STRING:
		rapture_set_str(w, pkey, val ? (const char *)val : "");
		break;
	case TAG_INT:
		if (val && len >= 8) rapture_set_int(w, pkey, *(const int64_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= 8) rapture_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val) rapture_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	}
}

static void on_bind(uint16_t sid, uint32_t nid, int32_t pkey,
                     uint8_t btype, const char *var, void *ud) {
	(void)sid; (void)nid; (void)pkey; (void)btype; (void)var; (void)ud;
}

static void on_done(uint16_t sid, void *ud) {
	(void)ud;
	g_surface_id = sid;
	log_info("rapture: surface %u tree done", sid);
}

static void on_var(uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)sid; (void)len;
	RaptureWidget *w = rapture_find(ud, nid);
	if (!w) return;
	if (type == TAG_STRING && val)
		rapture_set_str(w, pkey, (const char *)val);
}

static void on_signal(uint16_t sid, const char *name, uint8_t type,
                       const void *val, uint16_t len, void *ud) {
	(void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("rapture: signal '%s'", name);
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	if (level >= 0 && level <= 3)
		fprintf(stderr, "[rapture %s] %s\n", lvl[level], msg);
}

static volatile int g_running = 1;
static void sighandler(int sig) { (void)sig; g_running = 0; }

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--masqued-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (!uri)
			uri = argv[i];
		else if (!session_id)
			session_id = (uint32_t)atoi(argv[i]);
	}

	if (!uri || !session_id) {
		fprintf(stderr, "usage: rapture --masqued-socket <uri> --session-id <id>\n");
		return 1;
	}

	char log_path[128];
	snprintf(log_path, sizeof(log_path), "/home/masque/dev/tmp/rapture-%u.log", session_id);
	log_init(log_path);
	log_info("rapture starting: uri=%s session=%u", uri, session_id);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	memcpy(render_table, render_table_init, sizeof(render_table));
	rapture_tree_init(&tree);

	log_info("connecting to masqued...");
	face = masque_face_connect(uri, session_id);
	if (!face) {
		log_error("failed to connect to %s", uri);
		return 1;
	}
	log_info("connected to masqued");

	masque_face_on_widget(face, on_widget, &tree);
	masque_face_on_prop(face, on_prop, &tree);
	masque_face_on_bind(face, on_bind, &tree);
	masque_face_on_done(face, on_done, &tree);
	masque_face_on_var(face, on_var, &tree);
	masque_face_on_signal(face, on_signal, &tree);
	masque_face_set_log(face, on_log, NULL);

	char listen_path[128];
	snprintf(listen_path, sizeof(listen_path),
	         "unix:///tmp/rapture-%u.sock", session_id);
	log_info("sending FACE_HELLO uri=%s", listen_path);
	masque_face_hello(face, listen_path);

	/* Wait for tree to arrive */
	log_info("waiting for tree...");
	for (int i = 0; i < 100; i++) {
		masque_face_drain(face);
		if (tree.count > 0) break;
		usleep(10000);
	}

	if (tree.count == 0) {
		log_error("no tree received");
		masque_face_disconnect(face);
		return 1;
	}

	/* Clay init */
	uint64_t clayMemSize = Clay_MinMemorySize();
	Clay_Arena clayArena = Clay_CreateArenaWithCapacityAndMemory(clayMemSize, malloc(clayMemSize));

	RaptureWidget *root = rapture_find(&tree, tree.root_id);
	int win_w = root ? (int)rapture_get_int(root, PROP_WIDTH, 400) : 400;
	int win_h = root ? (int)rapture_get_int(root, PROP_HEIGHT, 300) : 300;
	const char *title = root ? rapture_get_str(root, PROP_TITLE, "Rapture") : "Rapture";

	Clay_Initialize(clayArena, (Clay_Dimensions){(float)win_w, (float)win_h},
	                (Clay_ErrorHandler){NULL, 0});
	Clay_Raylib_Initialize(win_w, win_h, title, FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
	fonts[FONT_BODY] = GetFontDefault();
	Clay_SetMeasureTextFunction(Raylib_MeasureText, fonts);

	log_info("window: %dx%d '%s'", win_w, win_h, title);

	/* Render loop */
	while (!WindowShouldClose() && g_running) {
		masque_face_drain(face);

		Clay_SetLayoutDimensions((Clay_Dimensions){ (float)GetScreenWidth(), (float)GetScreenHeight() });
		Clay_SetPointerState((Clay_Vector2){ GetMousePosition().x, GetMousePosition().y }, IsMouseButtonDown(0));
		Clay_UpdateScrollContainers(true, (Clay_Vector2){ GetMouseWheelMoveV().x, GetMouseWheelMoveV().y }, GetFrameTime());

		if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
			for (int i = 0; i < tree.count; i++) {
				RaptureWidget *w = &tree.widgets[i];
				if (w->type == WIDGET_BUTTON) {
					const char *sig = rapture_get_str(w, PROP_ONCLICK, NULL);
					if (sig && g_surface_id)
						masque_face_send_signal_string(face, g_surface_id, sig, NULL);
				}
			}
		}

		Clay_BeginLayout();
		RaptureWidget *root = rapture_find(&tree, tree.root_id);
		if (root && root->type >= 0 && root->type <= WIDGET_GRID && render_table[root->type])
			render_table[root->type](root);
		Clay_RenderCommandArray cmds = Clay_EndLayout(GetFrameTime());

		BeginDrawing();
		ClearBackground((Color){C_BG_R, C_BG_G, C_BG_B, C_BG_A});
		Clay_Raylib_Render(cmds, fonts);
		EndDrawing();
	}

	Clay_Raylib_Close();
	masque_face_disconnect(face);
	log_close();
	return 0;
}
