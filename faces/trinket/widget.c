/* widget.c — trinket: Tk/ttk widget creation dispatch (veneer mirror, no GLib)
 *
 * One big Tcl script is built per surface and evaluated once, after the
 * whole tree has been walked. Parent creation lines always precede child
 * lines, so Tk's parent-must-exist rule is satisfied by source order.
 *
 * Quoting rule: generated paths are our own (safe charset) and are pasted
 * raw; every app-supplied string goes through sbq().
 */

#include "widget.h"
#include "trinket.h"
#include <facade/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Tcl quoting ── */

/* App-supplied strings all funnel through the shared quoter. */
static void sbq(TrinkSb *sb, const char *s) {
	trinket_sb_append_quoted(sb, s);
}

/* ── paths ── */

/* Child pathname: parent.w{nodeid}. Node ids are unique per surface. */
static void child_path(char *out, size_t n, const char *parent, uint32_t id) {
	snprintf(out, n, "%s.w%u", parent, id);
}

/* Toplevel pathname. Includes the session id: two surfaces in different
 * sessions may share a surface id, and Tk paths are process-global. */
static void toplevel_path(char *out, size_t n, TrinkCtx *ctx, int is_dialog) {
	snprintf(out, n, "%s%u_%u_%u",
	         is_dialog ? ".td" : ".tw",
	         (unsigned)ctx->session_id, (unsigned)ctx->surface_id,
	         (unsigned)ctx->surface->window_count);
}

/* Named font for one widget: dots become underscores. */
static void font_name(char *out, size_t n, const char *path) {
	size_t len = (size_t)snprintf(out, n, "tf_");
	for (const char *p = path; *p && len < n - 1; p++)
		out[len++] = (*p == '.') ? '_' : *p;
	out[len] = '\0';
}

/* PROP_ALIGN → Tk pack anchor / label -anchor. */
static const char *align_anchor(const char *align) {
	if (!align) return NULL;
	if (!strcmp(align, "left") || !strcmp(align, "start")) return "w";
	if (!strcmp(align, "right") || !strcmp(align, "end")) return "e";
	if (!strcmp(align, "top")) return "n";
	if (!strcmp(align, "bottom")) return "s";
	if (!strcmp(align, "center") || !strcmp(align, "centre")) return "center";
	return NULL;
}

static const char *align_justify(const char *align) {
	if (!align) return "left";
	if (!strcmp(align, "right") || !strcmp(align, "end")) return "right";
	if (!strcmp(align, "center") || !strcmp(align, "centre")) return "center";
	return "left";
}

/* ── containers ── */

typedef enum {
	CK_PACK_V, CK_PACK_H, CK_GRID, CK_NOTEBOOK,
	CK_MENU, CK_MENUBAR, CK_SCROLL, CK_NONE
} ContainerKind;

static void widget_build(TrinkWidget *w, const char *path, ContainerKind ck,
                         TrinkCtx *ctx, TrinkSb *sb);

/* ── signal wiring ── */

/* -command [list trinket_signal sid sig]        — no payload (buttons) */
static void cmd_sig0(TrinkSb *sb, uint16_t sid, const char *sig) {
	trinket_sb_append(sb, "[list trinket_signal ");
	trinket_sb_appendf(sb, "%u ", (unsigned)sid);
	sbq(sb, sig);
	trinket_sb_append(sb, "]");
}

/* -command [list trinket_signal sid sig value]  — value is Tcl-quoted */
static void cmd_sig1(TrinkSb *sb, uint16_t sid, const char *sig, const char *value) {
	trinket_sb_append(sb, "[list trinket_signal ");
	trinket_sb_appendf(sb, "%u ", (unsigned)sid);
	sbq(sb, sig);
	trinket_sb_append(sb, " ");
	sbq(sb, value);
	trinket_sb_append(sb, "]");
}

/* bind ... [list trinket_entry_* path sid sig] */
static void cmd_entry(TrinkSb *sb, const char *proc, const char *path,
                      uint16_t sid, const char *sig) {
	trinket_sb_appendf(sb, "[list %s %s %u ", proc, path, (unsigned)sid);
	sbq(sb, sig);
	trinket_sb_append(sb, "]");
}

/* ── property handlers (jump table, veneer parity) ── */

typedef void (*PropHandler)(TrinkWidget *w, const char *path, TrinkSb *sb);

/* ttk::entry/button refuse -font/-foreground; only the label family takes
 * typography. Matches veneer (GTK_IS_LABEL). */
static int accepts_font(int32_t type) {
	return type == WIDGET_LABEL || type == WIDGET_TITLE ||
	       type == WIDGET_EMOJI  || type == WIDGET_LINK ||
	       type == WIDGET_STATUSBAR || type == WIDGET_TEXTAREA;
}

static void ph_tooltip(TrinkWidget *w, const char *path, TrinkSb *sb) {
	const char *tip = trinket_get_str(w, PROP_TOOLTIP, NULL);
	if (!tip) return;
	trinket_sb_appendf(sb, "trinket_tooltip %s ", path);
	sbq(sb, tip);
	trinket_sb_append(sb, "\n");
}

/* Muted look — one place for the colour so the build handler and live
 * on_var cannot drift. {} restores the theme default: a live unmute must
 * be reversible, unlike the one-shot build path. */
void trinket_emit_muted(TrinkWidget *w, const char *path, int muted, TrinkSb *sb) {
	if (!accepts_font(w->type)) return;
	trinket_sb_appendf(sb, "%s configure -foreground %s\n", path,
	                   muted ? "#888888" : "{}");
}

static void ph_muted(TrinkWidget *w, const char *path, TrinkSb *sb) {
	/* Build-time the theme colour is already the default, so configure
	 * only when actually muting — no {} noise on every widget. */
	if (!trinket_get_bool(w, PROP_MUTED, 0)) return;
	trinket_emit_muted(w, path, 1, sb);
}

static void ph_highlight(TrinkWidget *w, const char *path, TrinkSb *sb) {
	if (!trinket_get_bool(w, PROP_HIGHLIGHT, 0) || !accepts_font(w->type)) return;
	trinket_sb_appendf(sb, "%s configure -background #f5f5e8\n", path);
}

/* Pixel size request — frames and spacers only (label -width is chars). */
static void ph_width(TrinkWidget *w, const char *path, TrinkSb *sb) {
	int32_t t = w->type;
	if (t != WIDGET_BOX && t != WIDGET_GRID && t != WIDGET_HSPACER &&
	    t != WIDGET_VSPACER && t != WIDGET_TOOLBAR &&
	    t != WIDGET_SCROLLEDVIEWPORT)
		return;
	int64_t width = trinket_get_int(w, PROP_WIDTH, 0);
	int64_t height = trinket_get_int(w, PROP_HEIGHT, 0);
	if (width > 0)
		trinket_sb_appendf(sb, "%s configure -width %lld\n", path, (long long)width);
	if (height > 0)
		trinket_sb_appendf(sb, "%s configure -height %lld\n", path, (long long)height);
}

static void apply_typography(TrinkWidget *w, const char *path, TrinkSb *sb) {
	int bold = trinket_get_bool(w, PROP_BOLD, 0);
	int italic = trinket_get_bool(w, PROP_ITALIC, 0);
	int strike = trinket_get_bool(w, PROP_STRIKETHROUGH, 0);
	int under = trinket_get_bool(w, PROP_UNDERLINE, 0);
	const char *heft = trinket_get_str(w, PROP_HEFT, NULL);
	if (!bold && !italic && !strike && !under && !heft) return;
	if (!accepts_font(w->type)) return;

	char fname[TRINKET_MAX_PATH];
	font_name(fname, sizeof fname, path);
	/* Idempotent across REPLACE rebuilds. */
	trinket_sb_appendf(sb,
		"if {[lsearch -exact [font names] %s] < 0} "
		"{font create %s {*}[font actual TkDefaultFont]}\n",
		fname, fname);
	if (bold)   trinket_sb_appendf(sb, "font configure %s -weight bold\n", fname);
	if (italic) trinket_sb_appendf(sb, "font configure %s -slant italic\n", fname);
	if (strike) trinket_sb_appendf(sb, "font configure %s -overstrike 1\n", fname);
	if (under)  trinket_sb_appendf(sb, "font configure %s -underline 1\n", fname);
	if (heft) {
		double scale = 1.0;
		if (!strcmp(heft, "small")) scale = 0.8;
		else if (!strcmp(heft, "large")) scale = 1.2;
		if (scale != 1.0)
			trinket_sb_appendf(sb,
				"font configure %s -size "
				"[expr {round([font actual %s -size] * %g)}]\n",
				fname, fname, scale);
	}
	trinket_sb_appendf(sb, "%s configure -font %s\n", path, fname);
}

#define PROP_TABLE_SIZE 128
static PropHandler prop_handlers[PROP_TABLE_SIZE] = {
	[PROP_TOOLTIP]   = ph_tooltip,
	[PROP_WIDTH]     = ph_width,
	[PROP_HEIGHT]    = ph_width,
	[PROP_MUTED]     = ph_muted,
	[PROP_HIGHLIGHT] = ph_highlight,
};

static void apply_properties(TrinkWidget *w, const char *path, TrinkSb *sb) {
	apply_typography(w, path, sb);
	for (int i = 0; i < w->prop_count; i++) {
		int32_t key = w->props[i].key;
		if (key >= 0 && key < PROP_TABLE_SIZE && prop_handlers[key])
			prop_handlers[key](w, path, sb);
	}
}

/* ── child attach ── */

static void pack_child(TrinkWidget *parent, const char *container, ContainerKind ck,
                       TrinkWidget *cw, const char *path, int auto_idx,
                       TrinkSb *sb) {
	switch (ck) {
	case CK_NOTEBOOK: {
		const char *text = trinket_get_str(cw, PROP_TITLE, NULL);
		if (!text) text = trinket_get_str(cw, PROP_TEXT, "Tab");
		trinket_sb_appendf(sb, "%s add %s -text ", container, path);
		sbq(sb, text);
		trinket_sb_append(sb, "\n");
		return;
	}
	case CK_GRID: {
		int row = (int)trinket_get_int(cw, PROP_ROW, -1);
		int col = (int)trinket_get_int(cw, PROP_COL, -1);
		int rowspan = (int)trinket_get_int(cw, PROP_ROWSPAN, 1);
		int colspan = (int)trinket_get_int(cw, PROP_COLSPAN, 1);
		if (row < 0) row = auto_idx / 8;
		if (col < 0) col = auto_idx % 8;
		if (rowspan < 1) rowspan = 1;
		if (colspan < 1) colspan = 1;
		int rp = (int)trinket_get_int(parent, PROP_ROW_SPACING, 4);
		int cp = (int)trinket_get_int(parent, PROP_COL_SPACING, 4);
		trinket_sb_appendf(sb,
			"grid %s -row %d -column %d -rowspan %d -columnspan %d "
			"-sticky nsew -padx %d -pady %d\n",
			path, row, col, rowspan, colspan, cp / 2, rp / 2);
		return;
	}
	default:
		break;
	}

	/* pack (also the toplevel body) */
	int expand_default =
		(cw->type == WIDGET_HSPACER || cw->type == WIDGET_VSPACER ||
		 cw->type == WIDGET_SCROLLEDVIEWPORT || cw->type == WIDGET_MARKDOWN);
	int expand = trinket_get_bool(cw, PROP_EXPANDABLE, expand_default);
	int margin = (int)trinket_get_int(cw, PROP_MARGIN, 0);
	const char *fill = "none";
	if (expand) fill = "both";
	else if (cw->type == WIDGET_BOX || cw->type == WIDGET_STATUSBAR ||
	         cw->type == WIDGET_TOOLBAR || margin > 0)
		fill = "x";

	const char *side = (ck == CK_PACK_H) ? "left" : "top";
	trinket_sb_appendf(sb, "pack %s -side %s -fill %s -expand %d",
	                   path, side, fill, expand ? 1 : 0);
	if (margin > 0)
		trinket_sb_appendf(sb, " -padx %d -pady %d", margin, margin);
	const char *anchor = align_anchor(trinket_get_str(cw, PROP_ALIGN, NULL));
	if (anchor && !expand)
		trinket_sb_appendf(sb, " -anchor %s", anchor);
	trinket_sb_append(sb, "\n");
}

static void build_children(TrinkWidget *w, const char *container, ContainerKind ck,
                           TrinkCtx *ctx, TrinkSb *sb);

/* A Menu / MenuItem row is not a Tk widget of its own — the menu gets an
 * entry. MenuItems may carry a Menu child, which becomes the cascade target. */
static void build_menu_row(TrinkWidget *cw, const char *menu_path,
                           TrinkCtx *ctx, TrinkSb *sb) {
	TrinkTree *tree = &ctx->surface->tree;

	if (cw->type == WIDGET_MENU) {
		char path[TRINKET_MAX_PATH];
		child_path(path, sizeof path, menu_path, cw->id);
		snprintf(cw->tk, sizeof cw->tk, "%s", path);
		widget_build(cw, path, CK_NONE, ctx, sb);
		const char *text = trinket_get_str(cw, PROP_TEXT, "Menu");
		trinket_sb_appendf(sb, "%s add cascade -label ", menu_path);
		sbq(sb, text);
		trinket_sb_appendf(sb, " -menu %s\n", path);
		return;
	}

	if (cw->type != WIDGET_MENUITEM) {
		log_warn("trinket: widget type %d inside a menu — skipped", cw->type);
		return;
	}

	const char *hint = trinket_get_str(cw, PROP_HINT, NULL);
	if (hint && !strcmp(hint, "separator")) {
		trinket_sb_appendf(sb, "%s add separator\n", menu_path);
		return;
	}

	const char *text = trinket_get_str(cw, PROP_TEXT, "item");
	const char *sig = trinket_get_str(cw, PROP_SIGNAL, NULL);
	if (!sig) sig = trinket_get_str(cw, PROP_ONCLICK, NULL);

	/* Submenu? Build the first Menu child, then cascade into it. */
	for (int i = 0; i < cw->child_count; i++) {
		TrinkWidget *sub = trinket_find(tree, cw->children[i]);
		if (!sub || sub->type != WIDGET_MENU) continue;
		char subp[TRINKET_MAX_PATH];
		child_path(subp, sizeof subp, menu_path, sub->id);
		snprintf(sub->tk, sizeof sub->tk, "%s", subp);
		widget_build(sub, subp, CK_NONE, ctx, sb);
		trinket_sb_appendf(sb, "%s add cascade -label ", menu_path);
		sbq(sb, text);
		trinket_sb_appendf(sb, " -menu %s", subp);
		if (sig) {
			trinket_sb_append(sb, " -command ");
			cmd_sig1(sb, ctx->surface_id, sig, text);
		}
		trinket_sb_append(sb, "\n");
		return;
	}

	trinket_sb_appendf(sb, "%s add command -label ", menu_path);
	sbq(sb, text);
	if (sig) {
		trinket_sb_append(sb, " -command ");
		cmd_sig1(sb, ctx->surface_id, sig, text);
	}
	trinket_sb_append(sb, "\n");
}

static void build_children(TrinkWidget *w, const char *container, ContainerKind ck,
                           TrinkCtx *ctx, TrinkSb *sb) {
	TrinkTree *tree = &ctx->surface->tree;
	int auto_idx = 0;

	for (int i = 0; i < w->child_count; i++) {
		TrinkWidget *cw = trinket_find(tree, w->children[i]);
		if (!cw) continue;

		/* Passthrough nodes have no visual presence. */
		if (cw->type == WIDGET_APP || cw->type == WIDGET_VAR ||
		    cw->type == WIDGET_END || cw->type == WIDGET_ERROR) {
			build_children(cw, container, ck, ctx, sb);
			continue;
		}

		if (ck == CK_MENU || ck == CK_MENUBAR) {
			build_menu_row(cw, container, ctx, sb);
			continue;
		}
		if (cw->type == WIDGET_MENUITEM) {
			log_warn("trinket: MenuItem outside a menu — skipped (id %u)", cw->id);
			continue;
		}

		char path[TRINKET_MAX_PATH];
		child_path(path, sizeof path, container, cw->id);
		widget_build(cw, path, ck, ctx, sb);
		pack_child(w, container, ck, cw, path, auto_idx, sb);
		auto_idx++;
	}
}

/* ── widget builders ── */

static void w_window(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	int is_dialog = (w->type == WIDGET_DIALOG);
	trinket_sb_appendf(sb, "toplevel %s\n", path);
	trinket_sb_appendf(sb, "wm withdraw %s\n", path);

	const char *title = trinket_get_str(w, PROP_TITLE, is_dialog ? "Dialog" : "trinket");
	trinket_sb_appendf(sb, "wm title %s ", path);
	sbq(sb, title);
	trinket_sb_append(sb, "\n");

	TrinkSurface *surf = ctx->surface;
	if (surf->geom_valid) {
		trinket_sb_appendf(sb, "wm geometry %s %dx%d+%d+%d\n",
		                   path, surf->geom_w, surf->geom_h,
		                   surf->geom_x, surf->geom_y);
	} else {
		int64_t width = trinket_get_int(w, PROP_WIDTH, 400);
		int64_t height = trinket_get_int(w, PROP_HEIGHT, 300);
		trinket_sb_appendf(sb, "wm geometry %s %lldx%lld\n",
		                   path, (long long)width, (long long)height);
	}
	if (!trinket_get_bool(w, PROP_RESIZABLE, 1))
		trinket_sb_appendf(sb, "wm resizable %s 0 0\n", path);
	trinket_sb_appendf(sb, "wm protocol %s WM_DELETE_WINDOW "
	                       "[list trinket_wm_delete %u]\n",
	                   path, (unsigned)ctx->surface_id);
	if (is_dialog && surf->window_count > 0)
		trinket_sb_appendf(sb, "wm transient %s %s\n", path, surf->windows[0]);

	if (surf->window_count < TRINKET_MAX_WINDOWS) {
		snprintf(surf->windows[surf->window_count++], TRINKET_MAX_PATH, "%s", path);
		if (surf->window_count == 1)
			snprintf(surf->active_window, TRINKET_MAX_PATH, "%s", path);
	}

	apply_properties(w, path, sb);
	build_children(w, path, CK_PACK_V, ctx, sb);
}

static void w_box(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "ttk::frame %s\n", path);
	const char *orient = trinket_get_str(w, PROP_ORIENTATION, NULL);
	int horiz = (orient && !strcmp(orient, "horizontal"));
	apply_properties(w, path, sb);
	build_children(w, path, horiz ? CK_PACK_H : CK_PACK_V, ctx, sb);
}

static void w_label(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	trinket_sb_appendf(sb, "ttk::label %s -text ", path);
	sbq(sb, text);
	if (trinket_get_bool(w, PROP_WRAP, 0))
		trinket_sb_append(sb, " -wraplength 480");
	const char *anchor = align_anchor(trinket_get_str(w, PROP_ALIGN, NULL));
	if (anchor) trinket_sb_appendf(sb, " -anchor %s", anchor);
	else trinket_sb_append(sb, " -anchor w");
	trinket_sb_append(sb, "\n");
	apply_properties(w, path, sb);
}

static void w_title(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	trinket_sb_appendf(sb, "ttk::label %s -text ", path);
	sbq(sb, text);
	const char *align = trinket_get_str(w, PROP_ALIGN, NULL);
	const char *anchor = align_anchor(align);
	trinket_sb_appendf(sb, " -anchor %s -justify %s\n",
	                   anchor ? anchor : "w", align_justify(align));

	/* Font: family + size + style. Built before the configure that uses it. */
	char fname[TRINKET_MAX_PATH];
	font_name(fname, sizeof fname, path);
	trinket_sb_appendf(sb,
		"if {[lsearch -exact [font names] %s] < 0} "
		"{font create %s {*}[font actual TkDefaultFont]}\n",
		fname, fname);
	const char *family = "TkDefaultFont";
	const char *font = trinket_get_str(w, PROP_FONT, "system");
	if (!strcmp(font, "mono") || !strcmp(font, "led") || !strcmp(font, "pixel"))
		family = "Courier";
	else if (!strcmp(font, "serif")) family = "Times";
	else if (!strcmp(font, "sans") || !strcmp(font, "display")) family = "Helvetica";
	trinket_sb_appendf(sb, "font configure %s -family %s\n", fname, family);
	int64_t size = trinket_get_int(w, PROP_SIZE, 14);
	if (size > 0)
		trinket_sb_appendf(sb, "font configure %s -size %lld\n", fname, (long long)size);
	const char *style = trinket_get_str(w, PROP_STYLE, NULL);
	if (style) {
		if (strstr(style, "bold")) trinket_sb_appendf(sb, "font configure %s -weight bold\n", fname);
		if (strstr(style, "italic")) trinket_sb_appendf(sb, "font configure %s -slant italic\n", fname);
	}
	trinket_sb_appendf(sb, "%s configure -font %s\n", path, fname);

	const char *colour = trinket_get_str(w, PROP_COLOUR, NULL);
	if (colour) {
		trinket_sb_appendf(sb, "%s configure -foreground ", path);
		sbq(sb, colour);
		trinket_sb_append(sb, "\n");
	}
	const char *bg = trinket_get_str(w, PROP_BG_COLOUR, NULL);
	if (bg) {
		trinket_sb_appendf(sb, "%s configure -background ", path);
		sbq(sb, bg);
		trinket_sb_append(sb, "\n");
	}
	apply_properties(w, path, sb);
}

static void w_button(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "Button");
	trinket_sb_appendf(sb, "ttk::button %s -text ", path);
	sbq(sb, text);
	const char *sig = trinket_get_str(w, PROP_ONCLICK, NULL);
	if (sig) {
		trinket_sb_append(sb, " -command ");
		cmd_sig0(sb, ctx->surface_id, sig);
	}
	trinket_sb_append(sb, "\n");
	apply_properties(w, path, sb);
}

static void w_link(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	const char *text = trinket_get_str(w, PROP_TEXT, "link");
	const char *uri = trinket_get_str(w, PROP_TARGET_URL, NULL);
	trinket_sb_appendf(sb, "ttk::label %s -text ", path);
	sbq(sb, text);
	trinket_sb_append(sb, " -foreground #0066cc -anchor w\n");
	if (uri) {
		trinket_sb_appendf(sb, "bind %s <Button-1> [list trinket_open ", path);
		sbq(sb, uri);
		trinket_sb_append(sb, "]\n");
	}
	apply_properties(w, path, sb);
}

static void w_entry(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "ttk::entry %s\n", path);
	const char *text = trinket_get_str(w, PROP_TEXT, NULL);
	if (text && *text) {
		trinket_sb_appendf(sb, "%s insert 0 ", path);
		sbq(sb, text);
		trinket_sb_append(sb, "\n");
	}
	if (trinket_get_bool(w, PROP_PASSWORD, 0))
		trinket_sb_appendf(sb, "%s configure -show *\n", path);
	const char *ph = trinket_get_str(w, PROP_PLACEHOLDER, NULL);
	if (ph && *ph) {
		trinket_sb_appendf(sb, "trinket_placeholder %s ", path);
		sbq(sb, ph);
		trinket_sb_append(sb, "\n");
	}
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	if (sig) {
		const char *mode = trinket_get_str(w, PROP_SEND_MODE, NULL);
		if (mode && !strcmp(mode, "enter")) {
			trinket_sb_appendf(sb, "bind %s <Return> ", path);
			cmd_entry(sb, "trinket_entry_enter", path, ctx->surface_id, sig);
			trinket_sb_append(sb, "\n");
		} else if (mode && !strcmp(mode, "submit")) {
			trinket_sb_appendf(sb, "bind %s <Return> ", path);
			cmd_entry(sb, "trinket_entry_enter", path, ctx->surface_id, sig);
			trinket_sb_append(sb, "\n");
			trinket_sb_appendf(sb, "bind %s <FocusOut> ", path);
			cmd_entry(sb, "trinket_entry_focus", path, ctx->surface_id, sig);
			trinket_sb_append(sb, "\n");
		} else {
			trinket_sb_appendf(sb, "bind %s <KeyRelease> ", path);
			cmd_entry(sb, "trinket_entry_changed", path, ctx->surface_id, sig);
			trinket_sb_append(sb, "\n");
		}
	}
	apply_properties(w, path, sb);
}

static void w_textarea(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	const char *wrap = trinket_get_str(w, PROP_WRAP, NULL);
	const char *wrapmode = "word";
	if (wrap && !strcmp(wrap, "char")) wrapmode = "char";
	else if (wrap && (!strcmp(wrap, "none") || !strcmp(wrap, "false"))) wrapmode = "none";
	trinket_sb_appendf(sb, "text %s -wrap %s -height 8 -padx 4 -pady 4\n",
	                   path, wrapmode);
	const char *text = trinket_get_str(w, PROP_TEXT, NULL);
	if (text && *text) {
		trinket_sb_appendf(sb, "%s insert 1.0 ", path);
		sbq(sb, text);
		trinket_sb_append(sb, "\n");
	}
	const char *hint = trinket_get_str(w, PROP_HINT, NULL);
	if (hint && strstr(hint, "readonly"))
		trinket_sb_appendf(sb, "%s configure -state disabled\n", path);
	apply_properties(w, path, sb);
}

static void w_stepper(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	double min = (double)trinket_get_int(w, PROP_MIN, 0);
	double max = (double)trinket_get_int(w, PROP_MAX, 100);
	double step = (double)trinket_get_int(w, PROP_STEP, 1);
	double val = (double)trinket_get_int(w, PROP_VALUE, 0);
	trinket_sb_appendf(sb, "ttk::spinbox %s -from %g -to %g -increment %g\n",
	                   path, min, max, step);
	trinket_sb_appendf(sb, "%s set %g\n", path, val);
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	if (sig) {
		trinket_sb_appendf(sb, "%s configure -command [list trinket_spin %s %u ",
		                   path, path, (unsigned)ctx->surface_id);
		sbq(sb, sig);
		trinket_sb_append(sb, "]\n");
	}
	apply_properties(w, path, sb);
}

static void w_slider(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	double min = (double)trinket_get_int(w, PROP_MIN, 0);
	double max = (double)trinket_get_int(w, PROP_MAX, 100);
	double val = (double)trinket_get_int(w, PROP_VALUE, 0);
	/* Frame holds the scale plus its value label (ttk::scale shows none). */
	trinket_sb_appendf(sb, "ttk::frame %s\n", path);
	trinket_sb_appendf(sb, "ttk::scale %s.s -from %g -to %g\n", path, min, max);
	trinket_sb_appendf(sb, "ttk::label %s.v -width 6 -anchor e -text ", path);
	{
		char buf[32];
		snprintf(buf, sizeof buf, "%g", val);
		sbq(sb, buf);
	}
	trinket_sb_append(sb, "\n");
	trinket_sb_appendf(sb, "pack %s.s -side left -fill x -expand 1\n", path);
	trinket_sb_appendf(sb, "pack %s.v -side left -padx 4\n", path);
	trinket_sb_appendf(sb, "%s.s set %g\n", path, val);
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	if (sig) {
		trinket_sb_appendf(sb, "%s.s configure -command "
		                   "[list trinket_scale_cmd %s.s %s.v %u ",
		                   path, path, path, (unsigned)ctx->surface_id);
		sbq(sb, sig);
		trinket_sb_append(sb, "]\n");
	}
	apply_properties(w, path, sb);
}

static void w_checkbox(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	/* Unique Tcl variable per widget — grouping is not part of CheckBox. */
	trinket_sb_appendf(sb, "ttk::checkbutton %s -text ", path);
	sbq(sb, text);
	char var[TRINKET_MAX_PATH];
	snprintf(var, sizeof var, "trinket_ck_%u_%u",
	         (unsigned)ctx->surface_id, (unsigned)w->id);
	trinket_sb_appendf(sb, " -variable %s", var);
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	if (sig) {
		trinket_sb_append(sb, " -command [list trinket_check ");
		trinket_sb_appendf(sb, "%s %u ", path, (unsigned)ctx->surface_id);
		sbq(sb, sig);
		trinket_sb_append(sb, "]");
	}
	trinket_sb_append(sb, "\n");
	trinket_sb_appendf(sb, "set %s %d\n", var,
	                   trinket_get_bool(w, PROP_CHECKED, 0) ? 1 : 0);
	apply_properties(w, path, sb);
}

static void w_radio(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	/* Group variable is derived from the PARENT path so siblings share it
	 * (a var named after the child would be per-widget, not per-group). */
	char parent[TRINKET_MAX_PATH];
	snprintf(parent, sizeof parent, "%s", path);
	char *dot = strrchr(parent, '.');
	if (dot) *dot = '\0';
	char group[TRINKET_MAX_PATH];
	snprintf(group, sizeof group, "trinket_rg_%u", (unsigned)ctx->surface_id);
	for (const char *p = parent; *p && strlen(group) < sizeof group - 2; p++) {
		size_t n = strlen(group);
		group[n] = (*p == '.') ? '_' : *p;
		group[n + 1] = '\0';
	}
	char val[32];
	snprintf(val, sizeof val, "v%u", (unsigned)w->id);
	trinket_sb_appendf(sb, "ttk::radiobutton %s -text ", path);
	sbq(sb, text);
	trinket_sb_appendf(sb, " -variable %s -value %s\n", group, val);
	if (trinket_get_bool(w, PROP_CHECKED, 0))
		trinket_sb_appendf(sb, "set %s %s\n", group, val);
	apply_properties(w, path, sb);
}

static void w_combobox(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *options = trinket_get_str(w, PROP_OPTIONS, NULL);
	trinket_sb_appendf(sb, "ttk::combobox %s -state readonly -values [list",
	                   path);
	if (options) {
		const char *p = options;
		while (*p) {
			const char *comma = strchr(p, ',');
			size_t n = comma ? (size_t)(comma - p) : strlen(p);
			char item[TRINKET_MAX_STR];
			if (n >= sizeof item) n = sizeof item - 1;
			memcpy(item, p, n);
			item[n] = '\0';
			/* trim one leading space (veneer strtok behaviour) */
			char *t = item;
			while (*t == ' ') t++;
			trinket_sb_append(sb, " ");
			sbq(sb, t);
			if (!comma) break;
			p = comma + 1;
		}
	}
	trinket_sb_append(sb, "]\n");
	int32_t sel = (int32_t)trinket_get_int(w, PROP_SELECTED, -1);
	if (sel >= 0) trinket_sb_appendf(sb, "%s current %d\n", path, sel);
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	if (sig) {
		trinket_sb_appendf(sb, "bind %s <<ComboboxSelected>> ", path);
		trinket_sb_append(sb, "[list trinket_combo ");
		trinket_sb_appendf(sb, "%s %u ", path, (unsigned)ctx->surface_id);
		sbq(sb, sig);
		trinket_sb_append(sb, "]\n");
	}
	apply_properties(w, path, sb);
}

static void w_progressbar(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	double val = (double)trinket_get_int(w, PROP_VALUE, 0);
	double max = (double)trinket_get_int(w, PROP_MAX, 100);
	const char *orient = trinket_get_str(w, PROP_ORIENTATION, NULL);
	trinket_sb_appendf(sb, "ttk::progressbar %s -maximum %g -value %g",
	                   path, max > 0 ? max : 100.0, val);
	if (orient && !strcmp(orient, "vertical"))
		trinket_sb_append(sb, " -orient vertical");
	trinket_sb_append(sb, "\n");
	apply_properties(w, path, sb);
}

static void w_separator(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	const char *orient = trinket_get_str(w, PROP_ORIENTATION, NULL);
	trinket_sb_appendf(sb, "ttk::separator %s -orient %s\n", path,
	                   (orient && !strcmp(orient, "vertical")) ? "vertical"
	                                                          : "horizontal");
	apply_properties(w, path, sb);
}

static void w_spacer(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	int64_t n = trinket_get_int(w, w->type == WIDGET_HSPACER ? PROP_WIDTH
	                                                        : PROP_HEIGHT, 20);
	if (w->type == WIDGET_HSPACER)
		trinket_sb_appendf(sb, "ttk::frame %s -width %lld -height 1\n",
		                   path, (long long)n);
	else
		trinket_sb_appendf(sb, "ttk::frame %s -width 1 -height %lld\n",
		                   path, (long long)n);
	apply_properties(w, path, sb);
}

static void w_image(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *uri = trinket_get_str(w, PROP_URI, NULL);
	/* Photo name is stable across on_var URI updates: ip{sid}_{id}. */
	char photo[64];
	snprintf(photo, sizeof photo, "ip%u_%u",
	          (unsigned)ctx->surface_id, (unsigned)w->id);
	if (uri && *uri) {
		trinket_sb_appendf(sb, "catch {image delete %s}\n", photo);
		trinket_sb_appendf(sb, "image create photo %s -file ", photo);
		sbq(sb, uri);
		trinket_sb_append(sb, "\n");
		trinket_sb_appendf(sb, "ttk::label %s -image %s\n", path, photo);
	} else {
		trinket_sb_appendf(sb, "ttk::label %s -text { }\n", path);
	}
	apply_properties(w, path, sb);
}

static void w_scrolled(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "trinket_scrolled %s\n", path);
	apply_properties(w, path, sb);
	/* Children pack into the inner frame the proc created. */
	char inner[TRINKET_MAX_PATH];
	snprintf(inner, sizeof inner, "%s.inner", path);
	build_children(w, inner, CK_PACK_V, ctx, sb);
}

static void w_notebook(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "ttk::notebook %s\n", path);
	apply_properties(w, path, sb);
	build_children(w, path, CK_NOTEBOOK, ctx, sb);
}

static void w_menubar(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "menu %s -tearoff 0\n", path);
	apply_properties(w, path, sb);
	build_children(w, path, CK_MENUBAR, ctx, sb);
}

static void w_menu(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "menu %s -tearoff 0\n", path);
	apply_properties(w, path, sb);
	build_children(w, path, CK_MENU, ctx, sb);
}

/* Menu rows are emitted by build_menu_row; this is the out-of-place fallback. */
static void w_menuitem(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)w; (void)path; (void)ctx; (void)sb;
}

static void w_toolbar(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "ttk::frame %s\n", path);
	apply_properties(w, path, sb);
	build_children(w, path, CK_PACK_H, ctx, sb);
}

static void w_toolitem(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	const char *icon = trinket_get_str(w, PROP_ICON, NULL);
	trinket_sb_appendf(sb, "ttk::button %s -text ", path);
	sbq(sb, text);
	/* Icons need a Tk image lookup; text-only is the v1 toolbar. */
	(void)icon;
	const char *sig = trinket_get_str(w, PROP_ONCLICK, NULL);
	if (!sig) sig = trinket_get_str(w, PROP_SIGNAL, NULL);
	if (sig) {
		trinket_sb_append(sb, " -command ");
		cmd_sig0(sb, ctx->surface_id, sig);
	}
	trinket_sb_append(sb, "\n");
	apply_properties(w, path, sb);
}

static void w_statusbar(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	(void)ctx;
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	trinket_sb_appendf(sb, "ttk::label %s -text ", path);
	sbq(sb, text);
	trinket_sb_append(sb, " -relief sunken -anchor w\n");
	apply_properties(w, path, sb);
}

static void w_grid(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	trinket_sb_appendf(sb, "ttk::frame %s\n", path);
	apply_properties(w, path, sb);
	build_children(w, path, CK_GRID, ctx, sb);
}

static void w_filepicker(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "Browse...");
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	const char *filter = trinket_get_str(w, PROP_FILTER, "");
	int64_t mode = trinket_get_int(w, PROP_MODE, 0);
	trinket_sb_appendf(sb, "ttk::button %s -text ", path);
	sbq(sb, text);
	if (sig) {
		trinket_sb_appendf(sb, " -command [list trinket_filepick %u ",
		                   (unsigned)ctx->surface_id);
		sbq(sb, sig);
		trinket_sb_appendf(sb, " %lld ", (long long)mode);
		sbq(sb, filter ? filter : "");
		trinket_sb_append(sb, "]");
	}
	trinket_sb_append(sb, "\n");
	apply_properties(w, path, sb);
}

static void w_emoji(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *ch = trinket_get_str(w, PROP_CHAR, "");
	int64_t size = trinket_get_int(w, PROP_SIZE, 24);
	trinket_sb_appendf(sb, "ttk::label %s -text ", path);
	sbq(sb, ch);

	char fname[TRINKET_MAX_PATH];
	font_name(fname, sizeof fname, path);
	trinket_sb_appendf(sb,
		" -font {%s %lld}", "DejaVu Sans", (long long)size);

	const char *colour = trinket_get_str(w, PROP_COLOUR, NULL);
	if (colour) {
		trinket_sb_append(sb, " -foreground ");
		sbq(sb, colour);
	}
	trinket_sb_append(sb, "\n");
	const char *sig = trinket_get_str(w, PROP_ONCLICK, NULL);
	if (sig) {
		trinket_sb_appendf(sb, "bind %s <Button-1> ", path);
		cmd_sig0(sb, ctx->surface_id, sig);
		trinket_sb_append(sb, "\n");
	}
	apply_properties(w, path, sb);
}

static void w_expander(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);
	char var[TRINKET_MAX_PATH];
	snprintf(var, sizeof var, "trinket_ex_%u_%u",
	         (unsigned)ctx->surface_id, (unsigned)w->id);

	trinket_sb_appendf(sb, "ttk::frame %s\n", path);
	trinket_sb_appendf(sb, "ttk::checkbutton %s.h -text ", path);
	sbq(sb, text);
	trinket_sb_appendf(sb, " -variable %s", var);
	trinket_sb_appendf(sb, " -command [list trinket_ex_set %s.h %s.b ", path, path);
	sbq(sb, text);
	if (sig) {
		trinket_sb_appendf(sb, " %u ", (unsigned)ctx->surface_id);
		sbq(sb, sig);
	} else {
		trinket_sb_append(sb, " {} {}");
	}
	trinket_sb_append(sb, "]\n");
	trinket_sb_appendf(sb, "ttk::frame %s.b\n", path);
	trinket_sb_appendf(sb, "pack %s.h -fill x\n", path);
	trinket_sb_appendf(sb, "set %s %d\n", var,
	                   trinket_get_bool(w, PROP_EXPANDED, 0) ? 1 : 0);

	/* Children belong in the body frame, not the outer frame. */
	char body[TRINKET_MAX_PATH];
	snprintf(body, sizeof body, "%s.b", path);
	build_children(w, body, CK_PACK_V, ctx, sb);
	/* Sync the header glyph + body visibility; no signal on first layout. */
	trinket_sb_appendf(sb, "trinket_ex_set %s.h %s.b ", path, path);
	sbq(sb, text);
	trinket_sb_append(sb, " {} {}\n");
	apply_properties(w, path, sb);
}

static void w_markdown(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb) {
	const char *text = trinket_get_str(w, PROP_TEXT, "");
	int editable = trinket_get_bool(w, PROP_EDITABLE, 0);
	const char *sig = trinket_get_str(w, PROP_ONCHANGE, NULL);

	trinket_sb_appendf(sb, "ttk::frame %s\n", path);
	if (editable) {
		trinket_sb_appendf(sb, "text %s.ed -wrap word -width 40 -height 10\n", path);
		trinket_sb_appendf(sb, "text %s.rnd -wrap word -width 40 -height 10 "
		                   "-state normal\n", path);
		trinket_sb_appendf(sb, "%s.ed insert 1.0 ", path);
		sbq(sb, text);
		trinket_sb_append(sb, "\n");
		trinket_sb_appendf(sb, "ttk::button %s.btn -text {✎} "
		                   "-command [list trinket_md_toggle %s %s.rnd %s.ed %s.btn %u ",
		                   path, path, path, path, path, (unsigned)ctx->surface_id);
		if (sig) sbq(sb, sig);
		else trinket_sb_append(sb, "{}");
		trinket_sb_append(sb, "]\n");
		trinket_sb_appendf(sb, "pack %s.btn -anchor ne\n", path);
		trinket_sb_appendf(sb, "pack %s.rnd -fill both -expand 1\n", path);
		/* Store source on the frame; the render helper reads it back. */
		trinket_sb_appendf(sb, "set ::trinket_md_src(%s) ", path);
		sbq(sb, text);
		trinket_sb_append(sb, "\n");
		trinket_sb_appendf(sb, "trinket_md_render %s.rnd $::trinket_md_src(%s)\n",
		                   path, path);
	} else {
		trinket_sb_appendf(sb, "text %s.rnd -wrap word -width 40 -height 10\n", path);
		trinket_sb_appendf(sb, "pack %s.rnd -fill both -expand 1\n", path);
		trinket_sb_appendf(sb, "set ::trinket_md_src(%s) ", path);
		sbq(sb, text);
		trinket_sb_append(sb, "\n");
		trinket_sb_appendf(sb, "trinket_md_render %s.rnd $::trinket_md_src(%s)\n",
		                   path, path);
	}
	apply_properties(w, path, sb);
}

/* ── dispatch ── */

typedef void (*WidgetFn)(TrinkWidget *w, const char *path, TrinkCtx *ctx, TrinkSb *sb);

static WidgetFn dispatch[WIDGET_MARKDOWN + 1] = {
	[WIDGET_WINDOW]           = w_window,
	[WIDGET_BOX]              = w_box,
	[WIDGET_LABEL]            = w_label,
	[WIDGET_SCROLLEDVIEWPORT] = w_scrolled,
	[WIDGET_NOTEBOOK]         = w_notebook,
	[WIDGET_HSPACER]          = w_spacer,
	[WIDGET_VSPACER]          = w_spacer,
	[WIDGET_IMAGE]            = w_image,
	[WIDGET_SEPARATOR]        = w_separator,
	[WIDGET_LINK]             = w_link,
	[WIDGET_ENTRY]            = w_entry,
	[WIDGET_TEXTAREA]         = w_textarea,
	[WIDGET_STEPPER]          = w_stepper,
	[WIDGET_SLIDER]           = w_slider,
	[WIDGET_BUTTON]           = w_button,
	[WIDGET_CHECKBOX]         = w_checkbox,
	[WIDGET_RADIO]            = w_radio,
	[WIDGET_COMBOBOX]         = w_combobox,
	[WIDGET_PROGRESSBAR]      = w_progressbar,
	[WIDGET_MENUBAR]          = w_menubar,
	[WIDGET_MENU]             = w_menu,
	[WIDGET_MENUITEM]         = w_menuitem,
	[WIDGET_TOOLBAR]          = w_toolbar,
	[WIDGET_TOOLITEM]         = w_toolitem,
	[WIDGET_STATUSBAR]        = w_statusbar,
	[WIDGET_GRID]             = w_grid,
	[WIDGET_FILEPICKER]       = w_filepicker,
	[WIDGET_DIALOG]           = w_window,
	[WIDGET_EMOJI]            = w_emoji,
	[WIDGET_TITLE]            = w_title,
	[WIDGET_EXPANDER]         = w_expander,
	[WIDGET_MARKDOWN]         = w_markdown,
};

static void widget_build(TrinkWidget *w, const char *path, ContainerKind ck,
                         TrinkCtx *ctx, TrinkSb *sb) {
	(void)ck;
	snprintf(w->tk, sizeof w->tk, "%s", path);
	if (w->type < 0 || w->type > WIDGET_MARKDOWN || !dispatch[w->type]) {
		log_warn("trinket: no builder for widget type %d", w->type);
		return;
	}
	dispatch[w->type](w, path, ctx, sb);
}

void widget_build_tree(TrinkCtx *ctx) {
	TrinkTree *tree = &ctx->surface->tree;
	TrinkWidget *root = trinket_find(tree, tree->root_id);
	if (!root) {
		log_error("trinket: root widget %u not found", tree->root_id);
		return;
	}

	TrinkSb sb;
	trinket_sb_init(&sb);
	ctx->surface->window_count = 0;

	if (root->type == WIDGET_APP) {
		for (int i = 0; i < root->child_count; i++) {
			TrinkWidget *cw = trinket_find(tree, root->children[i]);
			if (!cw) continue;
			if (cw->type == WIDGET_WINDOW || cw->type == WIDGET_DIALOG) {
				char path[TRINKET_MAX_PATH];
				toplevel_path(path, sizeof path, ctx, cw->type == WIDGET_DIALOG);
				widget_build(cw, path, CK_PACK_V, ctx, &sb);
			} else {
				/* Non-window App child: host it in a synthetic toplevel.
				 * The chrome widget has no children of its own — building
				 * a copy of cw into it would emit cw's subtree twice. */
				char path[TRINKET_MAX_PATH];
				toplevel_path(path, sizeof path, ctx, 0);
				TrinkWidget chrome;
				memset(&chrome, 0, sizeof chrome);
				chrome.type = WIDGET_WINDOW;
				trinket_set_str(&chrome, PROP_TITLE, "trinket");
				trinket_set_int(&chrome, PROP_WIDTH, 400);
				trinket_set_int(&chrome, PROP_HEIGHT, 300);
				trinket_set_bool(&chrome, PROP_RESIZABLE, 1);
				w_window(&chrome, path, ctx, &sb);
				char cpath[TRINKET_MAX_PATH];
				child_path(cpath, sizeof cpath, path, cw->id);
				widget_build(cw, cpath, CK_PACK_V, ctx, &sb);
				pack_child(&chrome, path, CK_PACK_V, cw, cpath, 0, &sb);
			}
		}
	} else if (root->type == WIDGET_WINDOW || root->type == WIDGET_DIALOG) {
		char path[TRINKET_MAX_PATH];
		toplevel_path(path, sizeof path, ctx, root->type == WIDGET_DIALOG);
		widget_build(root, path, CK_PACK_V, ctx, &sb);
	} else {
		/* Bare root widget: wrap it in a toplevel so it can be shown. */
		char path[TRINKET_MAX_PATH];
		toplevel_path(path, sizeof path, ctx, 0);
		TrinkWidget frame;
		memset(&frame, 0, sizeof frame);
		frame.type = WIDGET_WINDOW;
		snprintf(frame.tk, sizeof frame.tk, "%s", path);
		trinket_set_str(&frame, PROP_TITLE, "trinket");
		trinket_set_int(&frame, PROP_WIDTH, 400);
		trinket_set_int(&frame, PROP_HEIGHT, 300);
		trinket_set_bool(&frame, PROP_RESIZABLE, 1);
		/* Emit only the toplevel chrome, not a full w_window child walk. */
		w_window(&frame, path, ctx, &sb);
		char cpath[TRINKET_MAX_PATH];
		child_path(cpath, sizeof cpath, path, root->id);
		widget_build(root, cpath, CK_PACK_V, ctx, &sb);
		pack_child(&frame, path, CK_PACK_V, root, cpath, 0, &sb);
	}

	/* Hide-until-built: the tree is complete, now show. */
	for (int i = 0; i < ctx->surface->window_count; i++)
		trinket_sb_appendf(&sb, "wm deiconify %s\n", ctx->surface->windows[i]);

	int rc = trinket_eval(sb.buf);
	if (rc != 0)
		log_error("trinket: surface %u build script failed", ctx->surface_id);
	else
		log_info("trinket: surface %u built %d window(s)",
		         ctx->surface_id, ctx->surface->window_count);
	trinket_sb_free(&sb);
}
