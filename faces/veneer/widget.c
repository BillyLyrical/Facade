/* widget.c */
/* veneer — GTK3 widget creation dispatch */

#define _DEFAULT_SOURCE
#include "widget.h"
#include "veneer.h"
#include <facade/log.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <cmark-gfm.h>
#include <cmark-gfm-core-extensions.h>

typedef GtkWidget* (*WidgetFn)(VeneerWidget *w, VeneerCtx *ctx);

static GtkWidget *widget_build(VeneerWidget *w, VeneerCtx *ctx);
static void on_filepicker_clicked(GtkButton *button, gpointer user_data);

static void pack_child(GtkWidget *container, GtkWidget *child,
                       VeneerWidget *cw) {
	/* Spacers take leftover space by default (spec: expandable true).
	 * ScrolledViewport/Markdown are content panes — same default, or they
	 * shrink to a few rows inside a Window. Box is a layout row/column:
	 * fill so the row spans the parent (top-bar HSpacer can then push
	 * trailing widgets right). */
	int32_t expand_default =
		(cw->type == WIDGET_HSPACER || cw->type == WIDGET_VSPACER ||
		 cw->type == WIDGET_SCROLLEDVIEWPORT || cw->type == WIDGET_MARKDOWN) ? 1 : 0;
	int32_t expand = veneer_get_bool(cw, PROP_EXPANDABLE, expand_default);
	int32_t margin = veneer_get_int(cw, PROP_MARGIN, 0);

	if (GTK_IS_BOX(container)) {
		/* fill must follow expand. Tying fill to margin>0 (old heuristic)
		 * left expanded panes natural-size and centred in a tall
		 * allocation — the "tiny Markdown" symptom. */
		gboolean expand_b = expand ? TRUE : FALSE;
		gboolean fill_b = (expand || margin > 0 || cw->type == WIDGET_BOX)
			? TRUE : FALSE;
		gtk_box_pack_start(GTK_BOX(container), child,
		                   expand_b, fill_b, (guint)margin);
	} else if (GTK_IS_GRID(container)) {
		int row = (int)veneer_get_int(cw, PROP_ROW, -1);
		int col = (int)veneer_get_int(cw, PROP_COL, -1);
		int rowspan = (int)veneer_get_int(cw, PROP_ROWSPAN, 1);
		int colspan = (int)veneer_get_int(cw, PROP_COLSPAN, 1);
		if (row < 0 || col < 0) {
			int n = gtk_grid_get_child_at(GTK_GRID(container), 0, 0) ? 0 : 0;
			(void)n;
			int existing = 0;
			GList *children = gtk_container_get_children(GTK_CONTAINER(container));
			existing = (int)g_list_length(children);
			g_list_free(children);
			row = existing / 8;
			col = existing % 8;
		}
		gtk_grid_attach(GTK_GRID(container), child, col, row,
		                (guint)colspan, (guint)rowspan);
	} else if (GTK_IS_SCROLLED_WINDOW(container)) {
		gtk_container_add(GTK_CONTAINER(container), child);
	} else if (GTK_IS_NOTEBOOK(container)) {
		const char *text = veneer_get_str(cw, PROP_TITLE, NULL);
		if (!text) text = veneer_get_str(cw, PROP_TEXT, "Tab");
		gtk_notebook_append_page(GTK_NOTEBOOK(container), child,
		                         gtk_label_new(text));
	} else if (GTK_IS_MENU_ITEM(container) && GTK_IS_MENU(child)) {
		/* MenuItem containing a Menu = submenu. */
		gtk_menu_item_set_submenu(GTK_MENU_ITEM(container), child);
	} else if (GTK_IS_MENU(container)) {
		/* GtkMenuShell wants GtkMenuItem rows. FilePicker etc. wrap. */
		if (GTK_IS_MENU_ITEM(child))
			gtk_menu_shell_append(GTK_MENU_SHELL(container), child);
		else {
			GtkWidget *item = gtk_menu_item_new();
			gtk_container_add(GTK_CONTAINER(item), child);
			gtk_menu_shell_append(GTK_MENU_SHELL(container), item);
		}
	} else if (GTK_IS_MENU_BAR(container)) {
		/* Menu widget builds a GtkMenu popup — it needs a label row
		 * in the bar. (Never-tested path before brochure: Menu was
		 * appended raw and GTK dropped it.) */
		if (GTK_IS_MENU(child)) {
			const char *text = veneer_get_str(cw, PROP_TEXT, "");
			GtkWidget *item = gtk_menu_item_new_with_label(text);
			gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), child);
			gtk_menu_shell_append(GTK_MENU_SHELL(container), item);
		} else if (GTK_IS_MENU_ITEM(child)) {
			gtk_menu_shell_append(GTK_MENU_SHELL(container), child);
		} else {
			/* ComboBox / FilePicker sitting in the bar (brochure).
			 * GtkMenuShell only hosts menu items — wrap. */
			GtkWidget *item = gtk_menu_item_new();
			gtk_container_add(GTK_CONTAINER(item), child);
			gtk_menu_shell_append(GTK_MENU_SHELL(container), item);
		}
	} else if (GTK_IS_TOOLBAR(container)) {
		if (GTK_IS_TOOL_ITEM(child))
			gtk_toolbar_insert(GTK_TOOLBAR(container), GTK_TOOL_ITEM(child), -1);
		else {
			GtkToolItem *item = gtk_tool_item_new();
			gtk_container_add(GTK_CONTAINER(item), child);
			gtk_toolbar_insert(GTK_TOOLBAR(container), item, -1);
		}
	} else {
		gtk_container_add(GTK_CONTAINER(container), child);
	}
}

static void build_children(VeneerWidget *w, GtkWidget *container, VeneerCtx *ctx) {
	for (int i = 0; i < w->child_count; i++) {
		VeneerWidget *cw = veneer_find(&ctx->surface->tree, w->children[i]);
		if (!cw) continue;
		if (cw->type == WIDGET_APP || cw->type == WIDGET_VAR ||
		    cw->type == WIDGET_BLUEPRINT || cw->type == WIDGET_MACRO ||
		    cw->type == WIDGET_END || cw->type == WIDGET_ERROR) {
			build_children(cw, container, ctx);
			continue;
		}
		GtkWidget *child = widget_build(cw, ctx);
		if (!child) continue;
		cw->gtk = child;
		pack_child(container, child, cw);
	}
}

static void on_button_clicked(GtkButton *button, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(button), "veneer-onclick");
	log_info("CLICK: veneer got button click, signal='%s' ctx=%p face=%p sid=%u",
	         sig ? sig : "(null)", ctx,
	         ctx ? (void *)ctx->face : NULL,
	         ctx ? ctx->surface_id : 0);
	if (sig && ctx && ctx->face && ctx->surface_id) {
		int rc = facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, NULL);
		log_info("CLICK: send '%s' rc=%d", sig, rc);
	} else {
		log_warn("CLICK: dropped signal='%s' (bad ctx/face/sid)",
		         sig ? sig : "(null)");
	}
}

static void on_entry_changed(GtkEntry *entry, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(entry), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		const char *text = gtk_entry_get_text(entry);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, text);
	}
}

static void on_entry_activate(GtkEntry *entry, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(entry), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		const char *text = gtk_entry_get_text(entry);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, text);
	}
}

static gboolean on_entry_focus_out(GtkEntry *entry, GdkEventFocus *ev, gpointer data) {
	(void)ev;
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(entry), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		const char *text = gtk_entry_get_text(entry);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, text);
	}
	return FALSE;
}

static void on_toggle_changed(GtkToggleButton *toggle, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(toggle), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		gboolean active = gtk_toggle_button_get_active(toggle);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id,
		                               sig, active ? "true" : "false");
	}
}

/* Bound var name for (node, prop), or NULL. The face library already keeps
 * one face_binding per (node, prop_key) — look it up rather than keeping a
 * second table here. Returns a pointer into the face's binding slot. */
static const char *bind_var_name(facade_face_conn_t *f, uint16_t session_id,
                                 uint16_t surface_id, uint32_t nid, int32_t pkey) {
	uint32_t n = face_binding_count(f, session_id, surface_id);
	for (uint32_t i = 0; i < n; i++) {
		face_binding_t *b = face_binding_at(f, session_id, surface_id, i);
		if (b && face_binding_node_id(b) == nid && face_binding_prop_key(b) == pkey)
			return face_binding_var_name(b);
	}
	return NULL;
}

static void on_scale_changed(GtkRange *range, gpointer data) {
	VeneerCtx *ctx = data;
	if (g_object_get_data(G_OBJECT(range), "veneer-suppress-onchange"))
		return;
	gdouble val = gtk_range_get_value(range);
	char buf[64];
	snprintf(buf, sizeof(buf), "%g", val);
	const char *sig = g_object_get_data(G_OBJECT(range), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id)
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, buf);
	/* Slider/Stepper carry no onchange in the spec, so a drag would be
	 * silent. The value binding is the documented face→Logic channel
	 * ("Receiving" in writing_apps.md — signals or variable updates);
	 * dandy already writes Slider edits back the same way. */
	if (ctx->face && ctx->surface_id) {
		uint32_t nid = GPOINTER_TO_UINT(
			g_object_get_data(G_OBJECT(range), "veneer-node-id"));
		const char *vn = bind_var_name(ctx->face, ctx->session_id,
		                              ctx->surface_id, nid, PROP_VALUE);
		if (vn)
			facade_face_send_var_string(ctx->face, ctx->session_id,
			                           ctx->surface_id, vn, buf);
	}
}

static void on_spin_changed(GtkSpinButton *spin, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(spin), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		gdouble val = gtk_spin_button_get_value(spin);
		char buf[64];
		snprintf(buf, sizeof(buf), "%g", val);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, buf);
	}
}

/* TextArea: full buffer text on every edit (spec onchange). Wire on the
 * buffer — the public widget is a GtkScrolledWindow, which has no "changed". */
static void on_textarea_changed(GtkTextBuffer *buf, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(buf), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		GtkTextIter start, end;
		gtk_text_buffer_get_bounds(buf, &start, &end);
		char *text = gtk_text_buffer_get_text(buf, &start, &end, TRUE);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id,
		                               sig, text);
		g_free(text);
	}
}

static void on_combo_changed(GtkComboBox *combo, gpointer data) {
	VeneerCtx *ctx = data;
	/* Programmatic OPTIONS rebuild sets active index without notifying. */
	if (g_object_get_data(G_OBJECT(combo), "veneer-suppress-onchange"))
		return;
	const char *sig = g_object_get_data(G_OBJECT(combo), "veneer-onchange");
	if (sig && ctx->face && ctx->surface_id) {
		gint idx = gtk_combo_box_get_active(combo);
		char buf[32];
		snprintf(buf, sizeof(buf), "%d", idx);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, buf);
	}
}

static void wire_signal(VeneerWidget *w, GtkWidget *gtk, VeneerCtx *ctx,
                         const char *prop_key_str) {
	int32_t prop_key = PROP_ONCLICK;
	if (strcmp(prop_key_str, "onclick") == 0) prop_key = PROP_ONCLICK;
	else if (strcmp(prop_key_str, "onchange") == 0) prop_key = PROP_ONCHANGE;

	const char *sig = veneer_get_str(w, prop_key, NULL);
	if (!sig) return;

	char *key = g_strdup_printf("veneer-%s", prop_key_str);
	g_object_set_data_full(G_OBJECT(gtk), key, g_strdup(sig), g_free);
	g_free(key);

	/* Heap-copy ctx: rebuild_tree's stack ctx dies when the idle callback
	 * returns; dangling pointer made post-reload clicks a no-op. */
	VeneerCtx *ctx_copy = g_new(VeneerCtx, 1);
	*ctx_copy = *ctx;
	g_object_set_data_full(G_OBJECT(gtk), "veneer-ctx", ctx_copy, g_free);

	if (GTK_IS_BUTTON(gtk) && prop_key == PROP_ONCLICK)
		g_signal_connect(gtk, "clicked", G_CALLBACK(on_button_clicked), ctx_copy);
	else if (GTK_IS_ENTRY(gtk) && prop_key == PROP_ONCHANGE)
		g_signal_connect(gtk, "changed", G_CALLBACK(on_entry_changed), ctx_copy);
	else if (GTK_IS_TOGGLE_BUTTON(gtk) && prop_key == PROP_ONCHANGE)
		g_signal_connect(gtk, "toggled", G_CALLBACK(on_toggle_changed), ctx_copy);
	else if (GTK_IS_SCALE(gtk) && prop_key == PROP_ONCHANGE)
		g_signal_connect(gtk, "value-changed", G_CALLBACK(on_scale_changed), ctx_copy);
	else if (GTK_IS_SPIN_BUTTON(gtk) && prop_key == PROP_ONCHANGE)
		g_signal_connect(gtk, "value-changed", G_CALLBACK(on_spin_changed), ctx_copy);
	else if (GTK_IS_COMBO_BOX(gtk) && prop_key == PROP_ONCHANGE)
		g_signal_connect(gtk, "changed", G_CALLBACK(on_combo_changed), ctx_copy);
}

/* Property handler jump table — indexed by opcode.
 * Each handler reads its value from the widget and applies to the GTK widget.
 * NULL entries are silently skipped. */

typedef void (*PropHandler)(VeneerWidget *w, GtkWidget *gtk);

/* Attr list we may unref after gtk_label_set_attributes. get_attributes
 * is borrowed (label holds the only ref); without our own ref, the
 * usual set+unref pair frees the list under the label — UAF on show.
 * Tricky: second attr prop on a label (bold+italic, …) and rebuild
 * (toggle 2w→1w) both hit the borrowed path. Fix: always hold one ref. */
static PangoAttrList *label_attrs_own(GtkLabel *gtk) {
	PangoAttrList *attrs = gtk_label_get_attributes(gtk);
	if (attrs) {
		pango_attr_list_ref(attrs);
		return attrs;
	}
	return pango_attr_list_new();
}

static void ph_bold(VeneerWidget *w, GtkWidget *gtk) {
	if (!GTK_IS_LABEL(gtk) || !veneer_get_bool(w, PROP_BOLD, 0)) return;
	PangoAttrList *attrs = label_attrs_own(GTK_LABEL(gtk));
	pango_attr_list_insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
	gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
	pango_attr_list_unref(attrs);
}

static void ph_italic(VeneerWidget *w, GtkWidget *gtk) {
	if (!GTK_IS_LABEL(gtk) || !veneer_get_bool(w, PROP_ITALIC, 0)) return;
	PangoAttrList *attrs = label_attrs_own(GTK_LABEL(gtk));
	pango_attr_list_insert(attrs, pango_attr_style_new(PANGO_STYLE_ITALIC));
	gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
	pango_attr_list_unref(attrs);
}

static void ph_strikethrough(VeneerWidget *w, GtkWidget *gtk) {
	if (!GTK_IS_LABEL(gtk) || !veneer_get_bool(w, PROP_STRIKETHROUGH, 0)) return;
	PangoAttrList *attrs = label_attrs_own(GTK_LABEL(gtk));
	pango_attr_list_insert(attrs, pango_attr_strikethrough_new(TRUE));
	gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
	pango_attr_list_unref(attrs);
}

static void ph_muted(VeneerWidget *w, GtkWidget *gtk) {
	int muted = veneer_get_bool(w, PROP_MUTED, 0);
	if (GTK_IS_LABEL(gtk)) {
		/* Insert-only: the label's attr list is rebuilt wholesale by
		 * widget_apply_muted, which is what makes an unmute reversible. */
		if (!muted) return;
		PangoAttrList *attrs = label_attrs_own(GTK_LABEL(gtk));
		PangoAttribute *a = pango_attr_foreground_new(0x8888, 0x8888, 0x8888);
		a->start_index = 0; a->end_index = G_MAXUINT;
		pango_attr_list_insert(attrs, a);
		gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
		pango_attr_list_unref(attrs);
	} else {
		/* Dim the widget itself. A ComboBox's bin child is a GtkCellView,
		 * not a label, so the inner-label trick never reached the cells we
		 * need to grey out; opacity covers combo, button and entry alike.
		 * Two-way: a live unmute has to put the opacity back. */
		gtk_widget_set_opacity(gtk, muted ? 0.5 : 1.0);
	}
}

static void ph_heft(VeneerWidget *w, GtkWidget *gtk) {
	if (!GTK_IS_LABEL(gtk)) return;
	const char *heft = veneer_get_str(w, PROP_HEFT, NULL);
	if (!heft) return;
	double scale = 1.0;
	if (strcmp(heft, "small") == 0) scale = 0.8;
	else if (strcmp(heft, "large") == 0) scale = 1.2;
	if (scale == 1.0) return;
	PangoAttrList *attrs = label_attrs_own(GTK_LABEL(gtk));
	PangoAttribute *a = pango_attr_scale_new(scale);
	a->start_index = 0; a->end_index = G_MAXUINT;
	pango_attr_list_insert(attrs, a);
	gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
	pango_attr_list_unref(attrs);
}

static void ph_underline(VeneerWidget *w, GtkWidget *gtk) {
	if (!GTK_IS_LABEL(gtk) || !veneer_get_bool(w, PROP_UNDERLINE, 0)) return;
	PangoAttrList *attrs = label_attrs_own(GTK_LABEL(gtk));
	pango_attr_list_insert(attrs, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
	gtk_label_set_attributes(GTK_LABEL(gtk), attrs);
	pango_attr_list_unref(attrs);
}

static void ph_highlight(VeneerWidget *w, GtkWidget *gtk) {
	if (!veneer_get_bool(w, PROP_HIGHLIGHT, 0)) return;
	GtkCssProvider *provider = gtk_css_provider_new();
	gtk_css_provider_load_from_data(provider, "* { background-image: -gtk-gradientlinear(vertical, from(alpha(@theme_fg_color,0.1)), to(alpha(@theme_fg_color,0.05))); }", -1, NULL);
	GtkStyleContext *ctx = gtk_widget_get_style_context(gtk);
	gtk_style_context_add_provider(ctx, GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(provider);
}

static void ph_tooltip(VeneerWidget *w, GtkWidget *gtk) {
	const char *tooltip = veneer_get_str(w, PROP_TOOLTIP, NULL);
	if (tooltip) gtk_widget_set_tooltip_text(gtk, tooltip);
}

static void ph_width(VeneerWidget *w, GtkWidget *gtk) {
	int64_t width = veneer_get_int(w, PROP_WIDTH, 0);
	int64_t height = veneer_get_int(w, PROP_HEIGHT, 0);
	if (width > 0 || height > 0)
		gtk_widget_set_size_request(gtk, (int)width, (int)height);
}

static void ph_align(VeneerWidget *w, GtkWidget *gtk) {
	const char *align = veneer_get_str(w, PROP_ALIGN, NULL);
	if (!align) return;
	if (strcmp(align, "center") == 0 || strcmp(align, "centre") == 0) {
		gtk_widget_set_halign(gtk, GTK_ALIGN_CENTER);
		gtk_widget_set_valign(gtk, GTK_ALIGN_CENTER);
	} else if (strcmp(align, "left") == 0) {
		gtk_widget_set_halign(gtk, GTK_ALIGN_START);
	} else if (strcmp(align, "right") == 0) {
		gtk_widget_set_halign(gtk, GTK_ALIGN_END);
	} else if (strcmp(align, "top") == 0) {
		gtk_widget_set_valign(gtk, GTK_ALIGN_START);
	} else if (strcmp(align, "bottom") == 0) {
		gtk_widget_set_valign(gtk, GTK_ALIGN_END);
	}
}

static void ph_margin(VeneerWidget *w, GtkWidget *gtk) {
	int64_t margin = veneer_get_int(w, PROP_MARGIN, 0);
	if (margin > 0) {
		gtk_widget_set_margin_start(gtk, (int)margin);
		gtk_widget_set_margin_end(gtk, (int)margin);
		gtk_widget_set_margin_top(gtk, (int)margin);
		gtk_widget_set_margin_bottom(gtk, (int)margin);
	}
}

/* Jump table indexed by property opcode. NULL = no handler. */
#define PROP_TABLE_SIZE 128
static PropHandler prop_handlers[PROP_TABLE_SIZE] = {
	[PROP_TOOLTIP]      = ph_tooltip,
	[PROP_WIDTH]        = ph_width,
	[PROP_ALIGN]        = ph_align,
	[PROP_MARGIN]       = ph_margin,
	[PROP_BOLD]         = ph_bold,
	[PROP_ITALIC]       = ph_italic,
	[PROP_STRIKETHROUGH]= ph_strikethrough,
	[PROP_UNDERLINE]    = ph_underline,
	[PROP_MUTED]        = ph_muted,
	[PROP_HIGHLIGHT]    = ph_highlight,
	[PROP_HEFT]         = ph_heft,
};

static void apply_properties(VeneerWidget *w, GtkWidget *gtk) {
	for (int i = 0; i < w->prop_count; i++) {
		int32_t key = w->props[i].key;
		if (key >= 0 && key < PROP_TABLE_SIZE && prop_handlers[key])
			prop_handlers[key](w, gtk);
	}
}

/* Live muted (Var push). Bold/italic/heft share one PangoAttrList with
 * muted and their handlers only ever insert, so a mute→unmute cycle would
 * stack grey on grey — and a naive clear would wipe the other styles.
 * Tricky: drop the list, then replay every attr handler from current
 * props. Keep this list in step with the attr handlers above. */
void widget_apply_muted(VeneerWidget *w, GtkWidget *gtk) {
	if (GTK_IS_LABEL(gtk)) {
		gtk_label_set_attributes(GTK_LABEL(gtk), NULL);
		ph_bold(w, gtk);
		ph_italic(w, gtk);
		ph_strikethrough(w, gtk);
		ph_underline(w, gtk);
		ph_heft(w, gtk);
	}
	ph_muted(w, gtk);
}

static GtkWidget *w_app(VeneerWidget *w, VeneerCtx *ctx) {
	(void)w; (void)ctx;
	return NULL;
}

/* Ctrl+wheel zoom — window-local, surface is user_data (dandy pattern). */
static gboolean on_window_scroll(GtkWidget *gw, GdkEventScroll *e, gpointer ud) {
	VeneerSurface *surf = ud;
	(void)gw;
	log_info("veneer: scroll-event state=0x%x dir=%d ctrl=%d surf=%p",
	         (unsigned)e->state, (int)e->direction,
	         (e->state & GDK_CONTROL_MASK) ? 1 : 0, (void *)surf);
	if (!surf || !(e->state & GDK_CONTROL_MASK)) return FALSE;
	int dir = 0;
	if (e->direction == GDK_SCROLL_UP) dir = 1;
	else if (e->direction == GDK_SCROLL_DOWN) dir = -1;
	else if (e->direction == GDK_SCROLL_SMOOTH)
		dir = (e->delta_y < 0) ? 1 : (e->delta_y > 0) ? -1 : 0;
	if (dir == 0) return FALSE;
	log_info("veneer: window scroll ctrl dir=%d -> zoom %.2f", dir, surf->zoom);
	veneer_zoom_step(surf, dir);
	return TRUE; /* consume — no scroll */
}

/* Some X paths deliver the wheel as buttons 4/5, never GDK_SCROLL. */
static gboolean on_window_button(GtkWidget *gw, GdkEventButton *e, gpointer ud) {
	VeneerSurface *surf = ud;
	(void)gw;
	if (!surf || e->type != GDK_BUTTON_PRESS) return FALSE;
	if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
	int dir = 0;
	if (e->button == 4) dir = 1;
	else if (e->button == 5) dir = -1;
	if (dir == 0) return FALSE;
	log_info("veneer: window button4/5 ctrl dir=%d -> zoom", dir);
	veneer_zoom_step(surf, dir);
	return TRUE;
}

static GtkWidget *w_window(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	const char *title = veneer_get_str(w, PROP_TITLE, "veneer");
	int64_t width = veneer_get_int(w, PROP_WIDTH, 400);
	int64_t height = veneer_get_int(w, PROP_HEIGHT, 300);

	gtk_window_set_title(GTK_WINDOW(win), title);
	gtk_window_set_default_size(GTK_WINDOW(win), (int)width, (int)height);

	/* REPLACE rebuild: put the window back where the user left it.
	 * gtk_window_new otherwise recenters (language flip, SET_I18N). */
	if (ctx->surface && ctx->surface->geom_valid) {
		gtk_window_set_default_size(GTK_WINDOW(win),
		                            ctx->surface->geom_w,
		                            ctx->surface->geom_h);
		gtk_window_move(GTK_WINDOW(win),
		                ctx->surface->geom_x, ctx->surface->geom_y);
	}

	if (!veneer_get_bool(w, PROP_RESIZABLE, 1))
		gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

	/* Ctrl+wheel zoom finds the surface via this tag. */
	g_object_set_data(G_OBJECT(win), "veneer-surface", ctx->surface);
	/* Wheel is X buttons 4/5. Without these masks GTK may never
	 * synthesise GDK_SCROLL, so zoom goes deaf (the regression). */
	gtk_widget_add_events(win, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK |
	                         GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
	g_signal_connect(win, "scroll-event", G_CALLBACK(on_window_scroll), ctx->surface);
	g_signal_connect(win, "button-press-event", G_CALLBACK(on_window_button), ctx->surface);

	build_children(w, win, ctx);
	apply_properties(w, win);
	return win;
}

static GtkWidget *w_box(VeneerWidget *w, VeneerCtx *ctx) {
	const char *orient = veneer_get_str(w, PROP_ORIENTATION, NULL);
	GtkOrientation dir = (orient && strcmp(orient, "horizontal") == 0)
		? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL;
	GtkWidget *box = gtk_box_new(dir, 8);
	build_children(w, box, ctx);
	apply_properties(w, box);
	wire_signal(w, box, ctx, "onchange");
	return box;
}

static GtkWidget *w_label(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	GtkWidget *label = gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
	/* wrap(true): word-boundary breaks. GTK only wraps when the label
	 * is given a width — max_width_chars bounds it inside a Box. */
	if (veneer_get_bool(w, PROP_WRAP, 0)) {
		gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
		gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
		gtk_label_set_max_width_chars(GTK_LABEL(label), 64);
	}
	apply_properties(w, label);
	return label;
}

static GtkWidget *w_scrolled(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);

	int32_t hscroll = (int)veneer_get_int(w, PROP_H_SCROLL, -1);
	int32_t vscroll = (int)veneer_get_int(w, PROP_V_SCROLL, -1);
	if (hscroll >= 0)
		gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),
		                               (GtkPolicyType)hscroll, GTK_POLICY_AUTOMATIC);
	if (vscroll >= 0)
		gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),
		                               GTK_POLICY_AUTOMATIC, (GtkPolicyType)vscroll);

	build_children(w, sw, ctx);
	apply_properties(w, sw);
	return sw;
}

static GtkWidget *w_notebook(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *nb = gtk_notebook_new();
	build_children(w, nb, ctx);

	int32_t tab_pos = (int)veneer_get_int(w, PROP_TAB_POSITION, -1);
	if (tab_pos >= 0)
		gtk_notebook_set_tab_pos(GTK_NOTEBOOK(nb), (GtkPositionType)tab_pos);

	apply_properties(w, nb);
	return nb;
}

static GtkWidget *w_hspacer(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	int64_t width = veneer_get_int(w, PROP_WIDTH, 20);
	gtk_widget_set_size_request(spacer, (int)width, 1);
	apply_properties(w, spacer);
	return spacer;
}

static GtkWidget *w_vspacer(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	int64_t height = veneer_get_int(w, PROP_HEIGHT, 20);
	gtk_widget_set_size_request(spacer, 1, (int)height);
	apply_properties(w, spacer);
	return spacer;
}

static GtkWidget *w_image(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *uri = veneer_get_str(w, PROP_URI, NULL);
	GtkWidget *img;
	if (uri)
		img = gtk_image_new_from_file(uri);
	else
		img = gtk_image_new_from_icon_name("image-x-generic", GTK_ICON_SIZE_DIALOG);
	apply_properties(w, img);
	return img;
}

static GtkWidget *w_separator(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *orient = veneer_get_str(w, PROP_ORIENTATION, NULL);
	GtkOrientation dir = (orient && strcmp(orient, "vertical") == 0)
		? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL;
	GtkWidget *sep = gtk_separator_new(dir);
	apply_properties(w, sep);
	return sep;
}

static GtkWidget *w_link(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *uri = veneer_get_str(w, PROP_TARGET_URL, NULL);
	const char *text = veneer_get_str(w, PROP_TEXT, "link");
	GtkWidget *btn = gtk_link_button_new_with_label(uri ? uri : "", text);
	apply_properties(w, btn);
	return btn;
}

static GtkWidget *w_entry(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *entry = gtk_entry_new();
	const char *text = veneer_get_str(w, PROP_TEXT, NULL);
	const char *placeholder = veneer_get_str(w, PROP_PLACEHOLDER, NULL);
	const char *send_mode = veneer_get_str(w, PROP_SEND_MODE, NULL);

	if (text) gtk_entry_set_text(GTK_ENTRY(entry), text);
	if (placeholder) gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder);
	if (veneer_get_bool(w, PROP_PASSWORD, 0))
		gtk_entry_set_visibility(GTK_ENTRY(entry), FALSE);
	if (veneer_get_bool(w, PROP_NUMERIC, 0))
		gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_NUMBER);

	apply_properties(w, entry);

	const char *sig = veneer_get_str(w, PROP_ONCHANGE, NULL);
	if (sig) {
		char *key = g_strdup_printf("veneer-%s", "onchange");
		g_object_set_data_full(G_OBJECT(entry), key, g_strdup(sig), g_free);
		g_free(key);

		if (send_mode && strcmp(send_mode, "enter") == 0) {
			g_signal_connect(entry, "activate", G_CALLBACK(on_entry_activate), ctx);
		} else if (send_mode && strcmp(send_mode, "submit") == 0) {
			g_signal_connect(entry, "activate", G_CALLBACK(on_entry_activate), ctx);
			g_signal_connect(entry, "focus-out-event", G_CALLBACK(on_entry_focus_out), ctx);
		} else {
			g_signal_connect(entry, "changed", G_CALLBACK(on_entry_changed), ctx);
		}
	}
	return entry;
}

static GtkWidget *w_textarea(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *tv = gtk_text_view_new();
	const char *text = veneer_get_str(w, PROP_TEXT, NULL);
	const char *wrap = veneer_get_str(w, PROP_WRAP, NULL);
	const char *hint = veneer_get_str(w, PROP_HINT, NULL);
	GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));

	if (text) {
		gtk_text_buffer_set_text(buf, text, -1);
	}

	/* Spec: wrap default true (word-boundary). Accept bool-ish too. */
	if (!wrap || strcmp(wrap, "word") == 0 || strcmp(wrap, "true") == 0)
		gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD_CHAR);
	else if (strcmp(wrap, "char") == 0)
		gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_CHAR);
	else
		gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_NONE);

	/* hint("readonly") — display-only chat / log pane. */
	if (hint && strstr(hint, "readonly")) {
		gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
		gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(tv), FALSE);
	}

	gtk_text_view_set_left_margin(GTK_TEXT_VIEW(tv), 4);
	gtk_text_view_set_top_margin(GTK_TEXT_VIEW(tv), 4);
	/* Give the scroller a chat-sized box so it doesn't collapse to 0. */
	gtk_widget_set_size_request(sw, -1, 120);
	gtk_container_add(GTK_CONTAINER(sw), tv);

	/* Connect after set_text so birth does not emit onchange. */
	const char *sig = veneer_get_str(w, PROP_ONCHANGE, NULL);
	if (sig && !(hint && strstr(hint, "readonly"))) {
		g_object_set_data_full(G_OBJECT(buf), "veneer-onchange",
		                       g_strdup(sig), g_free);
		/* Heap-copy ctx: rebuild_tree's stack ctx dies with the idle. */
		VeneerCtx *ctx_copy = g_new(VeneerCtx, 1);
		*ctx_copy = *ctx;
		g_object_set_data_full(G_OBJECT(buf), "veneer-ctx", ctx_copy, g_free);
		g_signal_connect(buf, "changed", G_CALLBACK(on_textarea_changed),
		                 ctx_copy);
	}

	apply_properties(w, sw);
	return sw;
}

static GtkWidget *w_stepper(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *spin = gtk_spin_button_new_with_range(0, 100, 1);
	double min = (double)veneer_get_int(w, PROP_MIN, 0);
	double max = (double)veneer_get_int(w, PROP_MAX, 100);
	double step = (double)veneer_get_int(w, PROP_STEP, 1);
	double val = (double)veneer_get_int(w, PROP_VALUE, 0);

	gtk_spin_button_set_range(GTK_SPIN_BUTTON(spin), min, max);
	gtk_spin_button_set_increments(GTK_SPIN_BUTTON(spin), step, step * 10);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), val);

	apply_properties(w, spin);
	wire_signal(w, spin, ctx, "onchange");
	return spin;
}

static GtkWidget *w_slider(VeneerWidget *w, VeneerCtx *ctx) {
	const char *orient = veneer_get_str(w, PROP_ORIENTATION, NULL);
	GtkOrientation dir = (orient && strcmp(orient, "vertical") == 0)
		? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL;
	GtkWidget *scale = gtk_scale_new_with_range(dir, 0, 100, 1);
	double min = (double)veneer_get_int(w, PROP_MIN, 0);
	double max = (double)veneer_get_int(w, PROP_MAX, 100);
	double val = (double)veneer_get_int(w, PROP_VALUE, 0);

	gtk_range_set_range(GTK_RANGE(scale), min, max);
	gtk_range_set_value(GTK_RANGE(scale), val);
	gtk_scale_set_draw_value(GTK_SCALE(scale), TRUE);
	if (dir == GTK_ORIENTATION_VERTICAL) {
		/* Vertical scale is a track (scrollbar-like): fill the parent
		 * column so the thumb range matches the pane it scrolls. */
		gtk_widget_set_vexpand(scale, TRUE);
		gtk_widget_set_valign(scale, GTK_ALIGN_FILL);
	}
	const char *hint = veneer_get_str(w, PROP_HINT, NULL);
	if (hint && strstr(hint, "discrete")) {
		gtk_scale_set_digits(GTK_SCALE(scale), 0);
		gtk_range_set_increments(GTK_RANGE(scale), 1, 1);
	}

	apply_properties(w, scale);

	/* Always wire value-changed — the spec has no onchange on Slider, so
	 * the var write-back in on_scale_changed is the only way a drag
	 * reaches Logic. Store the onchange name too in case a future spec
	 * adds it; one handler serves both. */
	const char *sig = veneer_get_str(w, PROP_ONCHANGE, NULL);
	if (sig)
		g_object_set_data_full(G_OBJECT(scale), "veneer-onchange",
		                       g_strdup(sig), g_free);
	g_object_set_data(G_OBJECT(scale), "veneer-node-id", GUINT_TO_POINTER(w->id));
	VeneerCtx *ctx_copy = g_new(VeneerCtx, 1);
	*ctx_copy = *ctx;
	g_object_set_data_full(G_OBJECT(scale), "veneer-ctx", ctx_copy, g_free);
	g_signal_connect(scale, "value-changed", G_CALLBACK(on_scale_changed), ctx_copy);
	return scale;
}

static GtkWidget *w_button(VeneerWidget *w, VeneerCtx *ctx) {
	const char *text = veneer_get_str(w, PROP_TEXT, "Button");
	GtkWidget *btn = gtk_button_new_with_label(text);
	apply_properties(w, btn);
	wire_signal(w, btn, ctx, "onclick");
	return btn;
}

static GtkWidget *w_checkbox(VeneerWidget *w, VeneerCtx *ctx) {
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	GtkWidget *cb = gtk_check_button_new_with_label(text);
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(cb),
	                             veneer_get_bool(w, PROP_CHECKED, 0));
	apply_properties(w, cb);
	wire_signal(w, cb, ctx, "onchange");
	return cb;
}

static GtkWidget *w_radio(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	GtkWidget *rb = gtk_radio_button_new_with_label(NULL, text);
	apply_properties(w, rb);
	return rb;
}

static GtkWidget *w_combobox(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *combo = gtk_combo_box_text_new();
	const char *options = veneer_get_str(w, PROP_OPTIONS, NULL);
	if (options) {
		char *buf = g_strdup(options);
		char *tok = strtok(buf, ",");
		while (tok) {
			while (*tok == ' ') tok++;
			gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo), tok);
			tok = strtok(NULL, ",");
		}
		g_free(buf);
	}

	int32_t sel = (int)veneer_get_int(w, PROP_SELECTED, -1);
	if (sel >= 0) gtk_combo_box_set_active(GTK_COMBO_BOX(combo), sel);

	apply_properties(w, combo);
	wire_signal(w, combo, ctx, "onchange");
	return combo;
}

static GtkWidget *w_progressbar(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	GtkWidget *pb = gtk_progress_bar_new();
	double val = (double)veneer_get_int(w, PROP_VALUE, 0);
	double max = (double)veneer_get_int(w, PROP_MAX, 100);
	if (max > 0)
		gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(pb), val / max);
	apply_properties(w, pb);
	return pb;
}

static GtkWidget *w_menubar(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *mb = gtk_menu_bar_new();
	build_children(w, mb, ctx);
	apply_properties(w, mb);
	return mb;
}

static GtkWidget *w_menu(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *menu = gtk_menu_new();
	build_children(w, menu, ctx);
	apply_properties(w, menu);
	return menu;
}

static void on_menuitem_activate(GtkMenuItem *item, gpointer data) {
	VeneerCtx *ctx = data;
	const char *sig = g_object_get_data(G_OBJECT(item), "veneer-onclick");
	if (!sig || !ctx || !ctx->face || !ctx->surface_id) return;
	const char *text = gtk_menu_item_get_label(item);
	log_info("veneer: menu activate signal='%s' text='%s'",
	         sig, text ? text : "");
	facade_face_send_signal_string(ctx->face, ctx->session_id,
	                               ctx->surface_id, sig, text);
}

static GtkWidget *w_menuitem(VeneerWidget *w, VeneerCtx *ctx) {
	/* hint("separator") draws a divider row, not an action. */
	const char *hint = veneer_get_str(w, PROP_HINT, NULL);
	if (hint && strcmp(hint, "separator") == 0)
		return gtk_separator_menu_item_new();

	const char *text = veneer_get_str(w, PROP_TEXT, "item");
	GtkWidget *item = gtk_menu_item_new_with_label(text);

	build_children(w, item, ctx);

	/* If children include a GtkMenu, attach as submenu */
	GList *children = gtk_container_get_children(GTK_CONTAINER(item));
	for (GList *l = children; l; l = l->next) {
		if (GTK_IS_MENU(l->data)) {
			gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), GTK_WIDGET(l->data));
			break;
		}
	}
	g_list_free(children);

	apply_properties(w, item);

	/* signal(...) is the MenuItem event slot (spec); onclick() works too. */
	const char *sig = veneer_get_str(w, PROP_SIGNAL, NULL);
	if (!sig) sig = veneer_get_str(w, PROP_ONCLICK, NULL);
	if (sig) {
		VeneerCtx *ctx_copy = g_new(VeneerCtx, 1);
		*ctx_copy = *ctx;
		g_object_set_data_full(G_OBJECT(item), "veneer-ctx", ctx_copy, g_free);
		g_object_set_data_full(G_OBJECT(item), "veneer-onclick",
		                       g_strdup(sig), g_free);
		g_signal_connect(item, "activate", G_CALLBACK(on_menuitem_activate),
		                 ctx_copy);
	}
	return item;
}

static GtkWidget *w_toolbar(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *tb = gtk_toolbar_new();
	gtk_toolbar_set_style(GTK_TOOLBAR(tb), GTK_TOOLBAR_BOTH);
	build_children(w, tb, ctx);
	apply_properties(w, tb);
	return tb;
}

static GtkWidget *w_toolitem(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	const char *icon = veneer_get_str(w, PROP_ICON, NULL);
	GtkToolItem *item = gtk_tool_button_new(
		icon ? gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_SMALL_TOOLBAR) : NULL,
		text);
	apply_properties(w, GTK_WIDGET(item));
	return GTK_WIDGET(item);
}

static GtkWidget *w_statusbar(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	GtkWidget *sb = gtk_statusbar_new();
	const char *text = veneer_get_str(w, PROP_TEXT, NULL);
	if (text) {
		guint ctx_id = gtk_statusbar_get_context_id(GTK_STATUSBAR(sb), "default");
		gtk_statusbar_push(GTK_STATUSBAR(sb), ctx_id, text);
	}
	apply_properties(w, sb);
	return sb;
}

static GtkWidget *w_grid(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *grid = gtk_grid_new();
	int64_t row_spacing = veneer_get_int(w, PROP_ROW_SPACING, 4);
	int64_t col_spacing = veneer_get_int(w, PROP_COL_SPACING, 4);
	gtk_grid_set_row_spacing(GTK_GRID(grid), (guint)row_spacing);
	gtk_grid_set_column_spacing(GTK_GRID(grid), (guint)col_spacing);
	build_children(w, grid, ctx);
	apply_properties(w, grid);
	return grid;
}

/* --- Dialog --- */

static GtkWidget *w_dialog(VeneerWidget *w, VeneerCtx *ctx) {
	GtkWidget *dialog = gtk_dialog_new();
	const char *title = veneer_get_str(w, PROP_TITLE, "Dialog");
	gtk_window_set_title(GTK_WINDOW(dialog), title);

	int64_t width = veneer_get_int(w, PROP_WIDTH, 400);
	int64_t height = veneer_get_int(w, PROP_HEIGHT, 300);
	gtk_window_set_default_size(GTK_WINDOW(dialog), (int)width, (int)height);

	/* Build children into the dialog's content area */
	GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	for (int i = 0; i < w->child_count; i++) {
		VeneerWidget *child = veneer_find(&ctx->surface->tree, w->children[i]);
		if (!child) continue;
		GtkWidget *gtk = widget_build(child, ctx);
		if (!gtk) continue;
		child->gtk = gtk;
		gtk_box_pack_start(GTK_BOX(content), gtk, TRUE, TRUE, 0);
	}

	apply_properties(w, dialog);
	gtk_widget_show_all(dialog);
	return dialog;
}

/* --- FilePicker --- */

static GtkWidget *w_filepicker(VeneerWidget *w, VeneerCtx *ctx) {
	/* FilePicker renders as a button that opens a file chooser dialog */
	const char *label = veneer_get_str(w, PROP_TEXT, "Browse...");
	const char *filter = veneer_get_str(w, PROP_FILTER, NULL);
	int64_t mode = veneer_get_int(w, PROP_MODE, 0);

	GtkWidget *button = gtk_button_new_with_label(label);
	gtk_widget_set_halign(button, GTK_ALIGN_START);

	/* Store filter and mode in widget data for the click handler */
	g_object_set_data_full(G_OBJECT(button), "fp-filter",
	                       filter ? g_strdup(filter) : NULL, g_free);
	g_object_set_data(G_OBJECT(button), "fp-mode", GINT_TO_POINTER((int)mode));
	g_object_set_data(G_OBJECT(button), "fp-ctx", ctx);
	g_object_set_data(G_OBJECT(button), "fp-nid", GINT_TO_POINTER((int)w->id));

	const char *onchange = veneer_get_str(w, PROP_ONCHANGE, NULL);
	if (onchange) {
		g_signal_connect(button, "clicked", G_CALLBACK(on_filepicker_clicked), NULL);
	}

	apply_properties(w, button);
	return button;
}

static void on_filepicker_clicked(GtkButton *button, gpointer user_data) {
	(void)user_data;
	VeneerCtx *ctx = g_object_get_data(G_OBJECT(button), "fp-ctx");
	const char *filter = g_object_get_data(G_OBJECT(button), "fp-filter");
	int mode = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "fp-mode"));
	uint32_t nid = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "fp-nid"));

	GtkFileChooserAction action = GTK_FILE_CHOOSER_ACTION_OPEN;
	const char *title = "Open File";
	if (mode == 1) { action = GTK_FILE_CHOOSER_ACTION_SAVE; title = "Save File"; }
	else if (mode == 2) { action = GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER; title = "Select Folder"; }

	GtkWidget *dialog = gtk_file_chooser_dialog_new(title, NULL, action,
		"_Cancel", GTK_RESPONSE_CANCEL,
		"_Open", GTK_RESPONSE_ACCEPT, NULL);

	/* Start in the process cwd (apps chdir to their content root).
	 * Without this GTK opens on "Recent". */
	{
		char *cwd = g_get_current_dir();
		if (cwd) {
			gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), cwd);
			g_free(cwd);
		}
	}

	if (filter && *filter) {
		GtkFileFilter *ff = gtk_file_filter_new();
		gtk_file_filter_set_name(ff, filter);
		char pattern[256];
		snprintf(pattern, sizeof(pattern), "*%s", filter);
		gtk_file_filter_add_pattern(ff, pattern);
		gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), ff);
	}

	int resp = gtk_dialog_run(GTK_DIALOG(dialog));
	if (resp == GTK_RESPONSE_ACCEPT) {
		char *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
		if (path && ctx && ctx->face) {
			const char *onchange = veneer_get_str(
				veneer_find(&ctx->surface->tree, nid), PROP_ONCHANGE, NULL);
			if (onchange)
				facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, onchange, path);
		}
		g_free(path);
	}
	gtk_widget_destroy(dialog);
}

/* --- Emoji --- */

static GtkWidget *w_emoji(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *emoji = veneer_get_str(w, PROP_CHAR, "");
	int64_t size = veneer_get_int(w, PROP_SIZE, 24);

	GtkWidget *label = gtk_label_new(emoji);
	PangoAttrList *attrs = pango_attr_list_new();
	pango_attr_list_insert(attrs, pango_attr_size_new((int)size * PANGO_SCALE));
	gtk_label_set_attributes(GTK_LABEL(label), attrs);
	pango_attr_list_unref(attrs);

	const char *colour = veneer_get_str(w, PROP_COLOUR, NULL);
	if (colour) {
		GdkRGBA rgba;
		if (gdk_rgba_parse(&rgba, colour)) {
			char css[256];
			snprintf(css, sizeof(css), "* { color: %s; }", colour);
			GtkCssProvider *provider = gtk_css_provider_new();
			gtk_css_provider_load_from_data(provider, css, -1, NULL);
			gtk_style_context_add_provider(gtk_widget_get_style_context(label),
				GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
			g_object_unref(provider);
		}
	}

	const char *tooltip = veneer_get_str(w, PROP_TOOLTIP, NULL);
	if (tooltip) gtk_widget_set_tooltip_text(label, tooltip);

	/* If clickable, wrap in event box */
	const char *onclick = veneer_get_str(w, PROP_ONCLICK, NULL);
	if (onclick) {
		GtkWidget *event_box = gtk_event_box_new();
		gtk_container_add(GTK_CONTAINER(event_box), label);
		VeneerCtx *ctx_copy = g_new(VeneerCtx, 1);
		*ctx_copy = *ctx;
		g_object_set_data_full(G_OBJECT(event_box), "veneer-ctx", ctx_copy, g_free);
		g_object_set_data_full(G_OBJECT(event_box), "veneer-onclick", g_strdup(onclick), g_free);
		g_signal_connect(event_box, "button-press-event",
			G_CALLBACK(on_button_clicked), ctx_copy);
		return event_box;
	}

	return label;
}

/* --- Title --- */

static GtkWidget *w_title(VeneerWidget *w, VeneerCtx *ctx) {
	(void)ctx;
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	int64_t size = veneer_get_int(w, PROP_SIZE, 14);

	GtkWidget *label = gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(label), 0.0f);

	/* Font type mapping */
	const char *font = veneer_get_str(w, PROP_FONT, "system");
	const char *family = "Sans";
	if (strcmp(font, "led") == 0 || strcmp(font, "pixel") == 0)
		family = "Monospace";
	else if (strcmp(font, "mono") == 0)
		family = "Monospace";
	else if (strcmp(font, "sans") == 0)
		family = "Sans";
	else if (strcmp(font, "serif") == 0)
		family = "Serif";
	else if (strcmp(font, "display") == 0)
		family = "Sans";

	PangoFontDescription *desc = pango_font_description_new();
	pango_font_description_set_family(desc, family);
	pango_font_description_set_size(desc, (int)size * PANGO_SCALE);

	const char *style = veneer_get_str(w, PROP_STYLE, NULL);
	if (style) {
		if (strcmp(style, "bold") == 0)
			pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
		else if (strcmp(style, "italic") == 0)
			pango_font_description_set_style(desc, PANGO_STYLE_ITALIC);
		else if (strcmp(style, "bold-italic") == 0) {
			pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
			pango_font_description_set_style(desc, PANGO_STYLE_ITALIC);
		}
	}

	gtk_widget_override_font(label, desc);
	pango_font_description_free(desc);

	/* Colours */
	const char *colour = veneer_get_str(w, PROP_COLOUR, NULL);
	if (colour) {
		GdkRGBA rgba;
		if (gdk_rgba_parse(&rgba, colour)) {
			char css[256];
			snprintf(css, sizeof(css), "* { color: %s; }", colour);
			GtkCssProvider *provider = gtk_css_provider_new();
			gtk_css_provider_load_from_data(provider, css, -1, NULL);
			gtk_style_context_add_provider(gtk_widget_get_style_context(label),
				GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
			g_object_unref(provider);
		}
	}

	const char *bg = veneer_get_str(w, PROP_BG_COLOUR, NULL);
	if (bg) {
		char css[256];
		snprintf(css, sizeof(css), "* { background-color: %s; }", bg);
		GtkCssProvider *provider = gtk_css_provider_new();
		gtk_css_provider_load_from_data(provider, css, -1, NULL);
		gtk_style_context_add_provider(gtk_widget_get_style_context(label),
			GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		g_object_unref(provider);
	}

	/* Alignment */
	const char *align = veneer_get_str(w, PROP_ALIGN, NULL);
	if (align) {
		if (strcmp(align, "center") == 0)
			gtk_widget_set_halign(label, GTK_ALIGN_CENTER);
		else if (strcmp(align, "right") == 0)
			gtk_widget_set_halign(label, GTK_ALIGN_END);
	}

	return label;
}

/* --- Expander --- */

static void on_expander_notify(GObject *gobject, GParamSpec *pspec, gpointer data) {
	(void)pspec;
	VeneerCtx *ctx = data;
	const char *onclick = g_object_get_data(gobject, "veneer-onclick");
	if (onclick && ctx && ctx->face) {
		gboolean expanded;
		g_object_get(gobject, "expanded", &expanded, NULL);
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, onclick,
			expanded ? "true" : "false");
	}
}

static GtkWidget *w_expander(VeneerWidget *w, VeneerCtx *ctx) {
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	GtkWidget *exp = gtk_expander_new(text);

	if (veneer_get_bool(w, PROP_EXPANDED, 0))
		gtk_expander_set_expanded(GTK_EXPANDER(exp), TRUE);

	build_children(w, exp, ctx);
	apply_properties(w, exp);

	const char *onchange = veneer_get_str(w, PROP_ONCHANGE, NULL);
	if (onchange) {
		VeneerCtx *ctx_copy = g_new(VeneerCtx, 1);
		*ctx_copy = *ctx;
		g_object_set_data_full(G_OBJECT(exp), "veneer-ctx", ctx_copy, g_free);
		g_object_set_data_full(G_OBJECT(exp), "veneer-onclick", g_strdup(onchange), g_free);
		g_signal_connect(exp, "notify::expanded", G_CALLBACK(on_expander_notify), ctx_copy);
	}

	return exp;
}

/* --- Markdown --- */

static void md_ensure_tags(GtkTextView *tv) {
	GtkTextBuffer *buf = gtk_text_view_get_buffer(tv);
	if (g_object_get_data(G_OBJECT(buf), "md-tags")) return;
	g_object_set_data(G_OBJECT(buf), "md-tags", GINT_TO_POINTER(1));

	GdkColor code_bg = { 0, 0xf0f0, 0xf0f0, 0xf0f0 };
	gtk_text_buffer_create_tag(buf, "bold", "weight", PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "italic", "style", PANGO_STYLE_ITALIC, NULL);
	gtk_text_buffer_create_tag(buf, "strikethrough", "strikethrough", TRUE, NULL);
	/* background, not foreground: light-gray text on white was invisible.
	 * A gray plate reads as "code" on light themes and still contrasts
	 * on dark ones (GTK blends the GdkColor). */
	gtk_text_buffer_create_tag(buf, "code", "family", "Monospace",
		"background-gdk", &code_bg, NULL);
	gtk_text_buffer_create_tag(buf, "codeblock", "family", "Monospace",
		"background-gdk", &code_bg, "left-margin", 24, NULL);
	/* Tables draw their own box — monospace so the ─ rules line up. */
	gtk_text_buffer_create_tag(buf, "monospace", "family", "Monospace", NULL);
	gtk_text_buffer_create_tag(buf, "link", "underline", PANGO_UNDERLINE_SINGLE,
		"foreground", "#0066cc", NULL);
	gtk_text_buffer_create_tag(buf, "heading1", "scale", 1.6, "weight",
		PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "heading2", "scale", 1.3, "weight",
		PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "heading3", "scale", 1.1, "weight",
		PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "heading4", "scale", 1.0, "weight",
		PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "heading5", "scale", 0.9, "weight",
		PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "heading6", "scale", 0.8, "weight",
		PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buf, "blockquote", "left-margin", 24,
		"style", PANGO_STYLE_ITALIC, NULL);
}

/* Headings need air above them: ensure a blank line before the heading
 * text. After a block that already left \n\n this is a no-op. */
static void md_blank_line_above(GtkTextBuffer *buf) {
	if (gtk_text_buffer_get_char_count(buf) == 0) return;
	GtkTextIter end, p;
	gtk_text_buffer_get_end_iter(buf, &end);
	p = end;
	if (!gtk_text_iter_backward_char(&p)) {
		gtk_text_buffer_insert(buf, &end, "\n\n", 2);
		return;
	}
	if (gtk_text_iter_get_char(&p) != '\n') {
		gtk_text_buffer_insert(buf, &end, "\n\n", 2);
		return;
	}
	GtkTextIter p2 = p;
	if (gtk_text_iter_backward_char(&p2) && gtk_text_iter_get_char(&p2) == '\n')
		return; /* already blank */
	gtk_text_buffer_insert(buf, &end, "\n", 1);
}

/* --- GFM tables ---
 * Rendered as a monospace box in one shot at TABLE ENTER; the main walk
 * then skips the subtree (skip in md_render). Two passes: plain cell text
 * sets column widths, then rows are box-drawn with inline tags intact. */

/* Alignment bits from cmark-gfm's table.c — not named in the public headers. */
#define MD_TABLE_ALIGN_LEFT   1
#define MD_TABLE_ALIGN_RIGHT  2
#define MD_TABLE_ALIGN_CENTER 4

/* Extension nodes (table/strikenrough/…) have dynamic type ids; the type
 * string is the stable public name. Core nodes return NULL here. */
static int md_node_is(cmark_node *n, const char *name) {
	const char *ts = cmark_node_get_type_string(n);
	return ts && strcmp(ts, name) == 0;
}

/* Plain text of a subtree — width measurement only. Mirrors what
 * md_insert_inlines will actually emit (no HTML_INLINE, no image src). */
static void md_plain_into(GString *out, cmark_node *n) {
	for (; n; n = cmark_node_next(n)) {
		cmark_node_type t = cmark_node_get_type(n);
		if (t == CMARK_NODE_TEXT || t == CMARK_NODE_CODE) {
			const char *lit = cmark_node_get_literal(n);
			if (lit) g_string_append(out, lit);
		} else if (t == CMARK_NODE_SOFTBREAK || t == CMARK_NODE_LINEBREAK) {
			g_string_append_c(out, ' ');
		}
		md_plain_into(out, cmark_node_first_child(n));
	}
}

/* Insert one cell's inlines with light tags. Same left-gravity mark
 * lesson as md_render: tag range is mark→end after the literal. */
static void md_insert_inlines(GtkTextBuffer *buf, cmark_node *first) {
	if (!first) return;
	enum { MD_CELL_MARKS = 32 };
	GtkTextMark *marks[MD_CELL_MARKS];
	const char *tags[MD_CELL_MARKS];
	int sp = 0;

	cmark_iter *it = cmark_iter_new(first);
	cmark_event_type ev;
	cmark_node *n;
	while ((ev = cmark_iter_next(it)) != CMARK_EVENT_DONE) {
		n = cmark_iter_get_node(it);
		cmark_node_type t = cmark_node_get_type(n);

		if (ev == CMARK_EVENT_ENTER) {
			const char *tag = NULL;
			switch (t) {
			case CMARK_NODE_TEXT: {
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				const char *lit = cmark_node_get_literal(n);
				if (lit) gtk_text_buffer_insert(buf, &end, lit, -1);
				break;
			}
			case CMARK_NODE_SOFTBREAK:
			case CMARK_NODE_LINEBREAK: {
				/* one physical line per table row */
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				gtk_text_buffer_insert(buf, &end, " ", 1);
				break;
			}
			case CMARK_NODE_CODE: {
				/* literal lives on the node — mark, then insert */
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				if (sp < MD_CELL_MARKS) {
					marks[sp] = gtk_text_buffer_create_mark(buf, NULL, &end, TRUE);
					tags[sp] = "code";
					sp++;
				}
				const char *lit = cmark_node_get_literal(n);
				if (lit) gtk_text_buffer_insert(buf, &end, lit, -1);
				break;
			}
			case CMARK_NODE_STRONG: tag = "bold"; break;
			case CMARK_NODE_EMPH: tag = "italic"; break;
			case CMARK_NODE_LINK: tag = "link"; break;
			default:
				if (cmark_node_get_syntax_extension(n) && md_node_is(n, "strikethrough"))
					tag = "strikethrough";
				break;
			}
			if (tag && sp < MD_CELL_MARKS) {
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				marks[sp] = gtk_text_buffer_create_mark(buf, NULL, &end, TRUE);
				tags[sp] = tag;
				sp++;
			}
			continue;
		}

		int is_tagged = 0;
		switch (t) {
		case CMARK_NODE_CODE:
		case CMARK_NODE_STRONG:
		case CMARK_NODE_EMPH:
		case CMARK_NODE_LINK:
			is_tagged = 1;
			break;
		default:
			if (cmark_node_get_syntax_extension(n) && md_node_is(n, "strikethrough"))
				is_tagged = 1;
			break;
		}
		if (is_tagged && sp > 0) {
			sp--;
			GtkTextIter start, end;
			gtk_text_buffer_get_iter_at_mark(buf, &start, marks[sp]);
			gtk_text_buffer_get_end_iter(buf, &end);
			if (tags[sp] && gtk_text_iter_compare(&start, &end) < 0)
				gtk_text_buffer_apply_tag_by_name(buf, tags[sp], &start, &end);
			gtk_text_buffer_delete_mark(buf, marks[sp]);
		}
	}
	cmark_iter_free(it);
}

/* Horizontal rule of the box: widths + 2 for the cell padding spaces. */
static void md_table_border(GtkTextBuffer *buf, const int *w, int ncols,
                           const char *left, const char *mid, const char *right) {
	GString *b = g_string_new(left);
	for (int i = 0; i < ncols; i++) {
		if (i) g_string_append(b, mid);
		for (int j = 0; j < w[i] + 2; j++) g_string_append(b, "─");
	}
	g_string_append(b, right);
	g_string_append_c(b, '\n');
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(buf, &end);
	gtk_text_buffer_insert(buf, &end, b->str, -1);
	g_string_free(b, TRUE);
}

/* Next table_cell sibling, skipping any non-cell noise. */
static cmark_node *md_next_cell(cmark_node *cell) {
	cell = cell ? cmark_node_next(cell) : NULL;
	while (cell && !md_node_is(cell, "table_cell"))
		cell = cmark_node_next(cell);
	return cell;
}

static void md_render_table(GtkTextBuffer *buf, cmark_node *table) {
	uint16_t ncols = cmark_gfm_extensions_get_table_columns(table);
	if (!ncols) return;
	uint8_t *aligns = cmark_gfm_extensions_get_table_alignments(table);

	/* Pass 1 — column widths. */
	int *w = g_new0(int, ncols);
	int nrows = 0;
	for (cmark_node *row = cmark_node_first_child(table); row;
	     row = cmark_node_next(row)) {
		if (!md_node_is(row, "table_row") && !md_node_is(row, "table_header"))
			continue;
		cmark_node *cell = cmark_node_first_child(row);
		while (cell && !md_node_is(cell, "table_cell"))
			cell = cmark_node_next(cell);
		for (int col = 0; col < (int)ncols && cell; col++, cell = md_next_cell(cell)) {
			GString *s = g_string_new(NULL);
			md_plain_into(s, cmark_node_first_child(cell));
			int len = (int)g_utf8_strlen(s->str, -1);
			if (len > w[col]) w[col] = len;
			g_string_free(s, TRUE);
		}
		nrows++;
	}
	if (nrows == 0) {
		g_free(w);
		return;
	}

	md_blank_line_above(buf);
	GtkTextIter tstart;
	gtk_text_buffer_get_end_iter(buf, &tstart);
	GtkTextMark *tmark = gtk_text_buffer_create_mark(buf, NULL, &tstart, TRUE);

	/* Pass 2 — box-draw. */
	md_table_border(buf, w, ncols, "┌", "┬", "┐");
	for (cmark_node *row = cmark_node_first_child(table); row;
	     row = cmark_node_next(row)) {
		if (!md_node_is(row, "table_row") && !md_node_is(row, "table_header"))
			continue;
		int is_hdr = cmark_gfm_extensions_get_table_row_is_header(row) != 0;

		GtkTextIter rstart;
		gtk_text_buffer_get_end_iter(buf, &rstart);
		GtkTextMark *rmark = gtk_text_buffer_create_mark(buf, NULL, &rstart, TRUE);

		cmark_node *cell = cmark_node_first_child(row);
		while (cell && !md_node_is(cell, "table_cell"))
			cell = cmark_node_next(cell);
		for (int col = 0; col < (int)ncols; col++, cell = md_next_cell(cell)) {
			GtkTextIter end;
			gtk_text_buffer_get_end_iter(buf, &end);
			/* "│ a │ b │" — space lives after each bar except we open
			 * the row with bar+space and close with space+bar. */
			gtk_text_buffer_insert(buf, &end, col == 0 ? "│ " : " │ ", -1);

			int len = 0;
			if (cell) {
				GString *s = g_string_new(NULL);
				md_plain_into(s, cmark_node_first_child(cell));
				len = (int)g_utf8_strlen(s->str, -1);
				g_string_free(s, TRUE);
			}
			int room = w[col] - len;
			if (room < 0) room = 0;
			uint8_t al = aligns ? aligns[col] : MD_TABLE_ALIGN_LEFT;
			int lpad = 0;
			if (al & MD_TABLE_ALIGN_RIGHT) lpad = room;
			else if (al & MD_TABLE_ALIGN_CENTER) lpad = room / 2;
			int rpad = room - lpad;

			if (lpad > 0) {
				GString *pad = g_string_new(NULL);
				for (int i = 0; i < lpad; i++) g_string_append_c(pad, ' ');
				gtk_text_buffer_get_end_iter(buf, &end);
				gtk_text_buffer_insert(buf, &end, pad->str, -1);
				g_string_free(pad, TRUE);
			}
			if (cell) md_insert_inlines(buf, cmark_node_first_child(cell));
			if (rpad > 0) {
				GString *pad = g_string_new(NULL);
				for (int i = 0; i < rpad; i++) g_string_append_c(pad, ' ');
				gtk_text_buffer_get_end_iter(buf, &end);
				gtk_text_buffer_insert(buf, &end, pad->str, -1);
				g_string_free(pad, TRUE);
			}
		}
		{
			GtkTextIter end;
			gtk_text_buffer_get_end_iter(buf, &end);
			gtk_text_buffer_insert(buf, &end, " │\n", -1);
		}

		if (is_hdr) {
			GtkTextIter start, end;
			gtk_text_buffer_get_iter_at_mark(buf, &start, rmark);
			gtk_text_buffer_get_end_iter(buf, &end);
			gtk_text_buffer_apply_tag_by_name(buf, "bold", &start, &end);
		}
		gtk_text_buffer_delete_mark(buf, rmark);
	}
	md_table_border(buf, w, ncols, "└", "┴", "┘");
	md_blank_line_above(buf); /* air below the table */

	GtkTextIter tend;
	gtk_text_buffer_get_iter_at_mark(buf, &tstart, tmark);
	gtk_text_buffer_get_end_iter(buf, &tend);
	if (gtk_text_iter_compare(&tstart, &tend) < 0)
		gtk_text_buffer_apply_tag_by_name(buf, "monospace", &tstart, &tend);
	gtk_text_buffer_delete_mark(buf, tmark);
	g_free(w);
}

void md_render(GtkTextBuffer *buf, const char *source) {
	gtk_text_buffer_set_text(buf, "", 0);
	if (!source || !*source) return;

	int opts = CMARK_OPT_DEFAULT | CMARK_OPT_UNSAFE;
	cmark_gfm_core_extensions_ensure_registered();
	cmark_parser *parser = cmark_parser_new(opts);
	/* table + strikethrough only — the rest of GFM (autolink, tagfilter)
	 * changes plain-prose rendering and is not wanted here. */
	cmark_syntax_extension *table_ext = cmark_find_syntax_extension("table");
	if (table_ext) cmark_parser_attach_syntax_extension(parser, table_ext);
	cmark_syntax_extension *strike_ext = cmark_find_syntax_extension("strikethrough");
	if (strike_ext) cmark_parser_attach_syntax_extension(parser, strike_ext);
	cmark_parser_feed(parser, source, strlen(source));
	cmark_node *doc = cmark_parser_finish(parser);
	cmark_parser_free(parser);
	if (!doc) return;

	/* cmark nodes are NOT GObjects — do not g_object_set_data on them.
	 * (That was the flood of G_IS_OBJECT criticals and the reason tags
	 * never stuck.) Nesting is well-named; keep a stack of marks. */
	enum { MD_MAX_MARKS = 64 };
	GtkTextMark *marks[MD_MAX_MARKS];
	const char *tags[MD_MAX_MARKS];
	int sp = 0;
	cmark_node *skip = NULL; /* table subtree: rendered whole, then skipped */

	cmark_iter *iter = cmark_iter_new(doc);
	cmark_event_type ev;
	cmark_node *node;

	while ((ev = cmark_iter_next(iter)) != CMARK_EVENT_DONE) {
		node = cmark_iter_get_node(iter);
		cmark_node_type ntype = cmark_node_get_type(node);

		if (skip) {
			if (ev == CMARK_EVENT_EXIT && node == skip) skip = NULL;
			continue;
		}

		if (ev == CMARK_EVENT_ENTER) {
			const char *tag = NULL;
			switch (ntype) {
			case CMARK_NODE_TEXT: {
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				const char *lit = cmark_node_get_literal(node);
				if (lit) gtk_text_buffer_insert(buf, &end, lit, -1);
				break;
			}
			case CMARK_NODE_SOFTBREAK: {
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				gtk_text_buffer_insert(buf, &end, " ", 1);
				break;
			}
			case CMARK_NODE_LINEBREAK: {
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				gtk_text_buffer_insert(buf, &end, "\n", 1);
				break;
			}
			case CMARK_NODE_CODE: {
				/* Inline code carries its text as a literal (no text
				 * child) — mark first, then insert, or the tag range
				 * is empty and the code text never appears. */
				tag = "code";
				if (tag && sp < MD_MAX_MARKS) {
					GtkTextIter end;
					gtk_text_buffer_get_end_iter(buf, &end);
					marks[sp] = gtk_text_buffer_create_mark(buf, NULL, &end, TRUE);
					tags[sp] = tag;
					sp++;
					tag = NULL;
				}
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				const char *lit = cmark_node_get_literal(node);
				if (lit) gtk_text_buffer_insert(buf, &end, lit, -1);
				break;
			}
			case CMARK_NODE_STRONG:
				tag = "bold";
				break;
			case CMARK_NODE_EMPH:
				tag = "italic";
				break;
			case CMARK_NODE_LINK:
			case CMARK_NODE_IMAGE:
				tag = "link";
				break;
			case CMARK_NODE_HEADING: {
				md_blank_line_above(buf);
				int level = cmark_node_get_heading_level(node);
				static const char *htags[7] = {
					NULL, "heading1", "heading2", "heading3",
					"heading4", "heading5", "heading6"
				};
				tag = (level >= 1 && level <= 6) ? htags[level] : NULL;
				break;
			}
			case CMARK_NODE_CODE_BLOCK: {
				/* Mark first — tag range is mark→end after the literal. */
				tag = "codeblock";
				if (tag && sp < MD_MAX_MARKS) {
					GtkTextIter end;
					gtk_text_buffer_get_end_iter(buf, &end);
					/* left_gravity: mark stays at the START as text is
					 * inserted after it (right gravity slid to the end →
					 * empty tag range → headings looked like body). */
					marks[sp] = gtk_text_buffer_create_mark(buf, NULL, &end, TRUE);
					tags[sp] = tag;
					sp++;
					tag = NULL;
				}
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				const char *lit = cmark_node_get_literal(node);
				if (lit) gtk_text_buffer_insert(buf, &end, lit, -1);
				break;
			}
			case CMARK_NODE_BLOCK_QUOTE:
				tag = "blockquote";
				break;
			case CMARK_NODE_ITEM: {
				/* Bullet/number here; the item's paragraph EXIT
				 * supplies the newline (ITEM no longer does —
				 * that double-spaced every list). */
				cmark_node *list = cmark_node_parent(node);
				int depth = 0;
				for (cmark_node *a = list; a; a = cmark_node_parent(a))
					if (cmark_node_get_type(a) == CMARK_NODE_LIST) depth++;
				int indent = depth > 0 ? (depth - 1) * 2 : 0;
				char prefix[48];
				if (list && cmark_node_get_list_type(list) == CMARK_ORDERED_LIST) {
					int n = cmark_node_get_list_start(list);
					for (cmark_node *s = cmark_node_previous(node); s;
					     s = cmark_node_previous(s))
						if (cmark_node_get_type(s) == CMARK_NODE_ITEM) n++;
					g_snprintf(prefix, sizeof prefix, "%*s%d. ", indent, "", n);
				} else {
					g_snprintf(prefix, sizeof prefix, "%*s• ", indent, "");
				}
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				gtk_text_buffer_insert(buf, &end, prefix, -1);
				break;
			}
			case CMARK_NODE_THEMATIC_BREAK:
				/* A visible rule; EXIT adds the blank line below. */
				md_blank_line_above(buf);
				{
					GtkTextIter end;
					gtk_text_buffer_get_end_iter(buf, &end);
					gtk_text_buffer_insert(buf, &end,
						"────────────────────────────────", -1);
				}
				break;
			default: {
				/* GFM extension nodes: table (render whole + skip)
				 * and strikethrough (a normal inline tag). */
				if (!cmark_node_get_syntax_extension(node)) break;
				if (md_node_is(node, "table")) {
					md_render_table(buf, node);
					skip = node;
				} else if (md_node_is(node, "strikethrough")) {
					tag = "strikethrough";
				}
				break;
			}
			}
			if (tag && sp < MD_MAX_MARKS) {
				GtkTextIter end;
				gtk_text_buffer_get_end_iter(buf, &end);
				/* left_gravity — see CODE_BLOCK case. */
				marks[sp] = gtk_text_buffer_create_mark(buf, NULL, &end, TRUE);
				tags[sp] = tag;
				sp++;
			}
			continue;
		}

		/* Pop and apply BEFORE block newlines so trailing \n are not bold. */
		if (sp > 0) {
			int is_tagged = 0;
			switch (ntype) {
			case CMARK_NODE_CODE:
			case CMARK_NODE_STRONG:
			case CMARK_NODE_EMPH:
			case CMARK_NODE_LINK:
			case CMARK_NODE_IMAGE:
			case CMARK_NODE_HEADING:
			case CMARK_NODE_CODE_BLOCK:
			case CMARK_NODE_BLOCK_QUOTE:
				is_tagged = 1;
				break;
			default:
				/* strikethrough is an extension node — no enum case */
				if (cmark_node_get_syntax_extension(node) &&
				    md_node_is(node, "strikethrough"))
					is_tagged = 1;
				break;
			}
			if (is_tagged) {
				sp--;
				GtkTextIter start, end;
				gtk_text_buffer_get_iter_at_mark(buf, &start, marks[sp]);
				gtk_text_buffer_get_end_iter(buf, &end);
				if (tags[sp] && gtk_text_iter_compare(&start, &end) < 0)
					gtk_text_buffer_apply_tag_by_name(buf, tags[sp], &start, &end);
				gtk_text_buffer_delete_mark(buf, marks[sp]);
			}
		}

		/* EXIT block spacing */
		switch (ntype) {
		case CMARK_NODE_HEADING: {
			GtkTextIter end;
			gtk_text_buffer_get_end_iter(buf, &end);
			gtk_text_buffer_insert(buf, &end, "\n\n", 2);
			break;
		}
		case CMARK_NODE_PARAGRAPH:
		case CMARK_NODE_CODE_BLOCK: {
			GtkTextIter end;
			gtk_text_buffer_get_end_iter(buf, &end);
			gtk_text_buffer_insert(buf, &end, "\n", 1);
			break;
		}
		case CMARK_NODE_LIST:
			/* air after the list (no-op if already blank) */
			md_blank_line_above(buf);
			break;
		case CMARK_NODE_THEMATIC_BREAK:
			/* ENTER drew the rule without a trailing newline */
			md_blank_line_above(buf);
			break;
		default:
			break;
		}
	}

	cmark_iter_free(iter);
	cmark_node_free(doc);
}

static void md_toggle_edit(GtkButton *btn, gpointer data) {
	MdWidgetData *md = data;
	GtkWidget *overlay = GTK_WIDGET(btn);
	GtkStack *stack = g_object_get_data(G_OBJECT(overlay), "md-stack");
	GtkWidget *editor_sw = g_object_get_data(G_OBJECT(overlay), "md-editor");
	GtkWidget *rendered_sw = g_object_get_data(G_OBJECT(overlay), "md-rendered");

	if (md->editing) {
		GtkTextView *editor = GTK_TEXT_VIEW(gtk_bin_get_child(GTK_BIN(editor_sw)));
		GtkTextBuffer *ebuf = gtk_text_view_get_buffer(editor);
		GtkTextIter start, end;
		gtk_text_buffer_get_bounds(ebuf, &start, &end);
		char *src = gtk_text_buffer_get_text(ebuf, &start, &end, FALSE);

		g_free(md->source_text);
		md->source_text = src;

		if (md->face && md->surface_id) {
			VeneerWidget *w = veneer_find(md->tree, md->widget_id);
			if (w) {
				const char *sig = veneer_get_str(w, PROP_ONCHANGE, NULL);
				if (sig) facade_face_send_signal_string(md->face, md->session_id, md->surface_id, sig, src);
			}
		}

		GtkTextView *rendered = GTK_TEXT_VIEW(gtk_bin_get_child(GTK_BIN(rendered_sw)));
		md_render(gtk_text_view_get_buffer(rendered), md->source_text);
		gtk_stack_set_visible_child(stack, rendered_sw);
		gtk_button_set_label(btn, "✎");
		md->editing = 0;
	} else {
		GtkTextView *editor = GTK_TEXT_VIEW(gtk_bin_get_child(GTK_BIN(editor_sw)));
		GtkTextBuffer *ebuf = gtk_text_view_get_buffer(editor);
		gtk_text_buffer_set_text(ebuf, md->source_text ? md->source_text : "", -1);
		gtk_stack_set_visible_child(stack, editor_sw);
		gtk_button_set_label(btn, "✓");
		md->editing = 1;
	}
}

static void on_md_editor_changed(GtkTextBuffer *buf, gpointer data) {
	MdWidgetData *md = data;
	GtkTextIter start, end;
	gtk_text_buffer_get_bounds(buf, &start, &end);
	char *text = gtk_text_buffer_get_text(buf, &start, &end, FALSE);
	g_free(md->source_text);
	md->source_text = text;
	if (md->face && md->surface_id) {
		VeneerWidget *w = veneer_find(md->tree, md->widget_id);
		if (w) {
			const char *sig = veneer_get_str(w, PROP_ONCHANGE, NULL);
			if (sig) facade_face_send_signal_string(md->face, md->session_id, md->surface_id, sig, text);
		}
	}
}

static gboolean on_md_double_click(GtkWidget *widget, GdkEventButton *event, gpointer data) {
	if (event->type == GDK_2BUTTON_PRESS && event->button == 1) {
		MdWidgetData *md = data;
		if (md->editing) return FALSE;
		GtkWidget *overlay = g_object_get_data(G_OBJECT(widget), "md-overlay");
		GtkButton *btn = g_object_get_data(G_OBJECT(overlay), "md-btn");
		if (btn) md_toggle_edit(btn, md);
		return TRUE;
	}
	return FALSE;
}

static GtkWidget *w_markdown(VeneerWidget *w, VeneerCtx *ctx) {
	const char *text = veneer_get_str(w, PROP_TEXT, "");
	int32_t is_editable = veneer_get_bool(w, PROP_EDITABLE, 0);

	MdWidgetData *md = g_new0(MdWidgetData, 1);
	md->source_text = g_strdup(text ? text : "");
	md->editing = 0;
	md->tree = &ctx->surface->tree;
	md->face = ctx->face;
	md->surface_id = ctx->surface_id;
	md->widget_id = w->id;

	GtkWidget *r_sw = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *r_tv = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(r_tv), FALSE);
	gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(r_tv), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(r_tv), GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_left_margin(GTK_TEXT_VIEW(r_tv), 4);
	gtk_text_view_set_top_margin(GTK_TEXT_VIEW(r_tv), 4);
	md_ensure_tags(GTK_TEXT_VIEW(r_tv));
	md_render(gtk_text_view_get_buffer(GTK_TEXT_VIEW(r_tv)), text);
	gtk_container_add(GTK_CONTAINER(r_sw), r_tv);

	GtkWidget *e_sw = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *e_tv = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(e_tv), TRUE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(e_tv), GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_left_margin(GTK_TEXT_VIEW(e_tv), 4);
	gtk_text_view_set_top_margin(GTK_TEXT_VIEW(e_tv), 4);
	PangoFontDescription *mono = pango_font_description_from_string("Monospace 10");
	gtk_widget_override_font(e_tv, mono);
	pango_font_description_free(mono);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(e_tv)),
	                        text ? text : "", -1);
	g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(e_tv)), "changed",
	                 G_CALLBACK(on_md_editor_changed), md);
	gtk_container_add(GTK_CONTAINER(e_sw), e_tv);

	GtkWidget *stack = gtk_stack_new();
	gtk_stack_add_named(GTK_STACK(stack), r_sw, "rendered");
	gtk_stack_add_named(GTK_STACK(stack), e_sw, "editor");
	gtk_stack_set_visible_child_name(GTK_STACK(stack), "rendered");

	GtkWidget *overlay = gtk_overlay_new();
	gtk_container_add(GTK_CONTAINER(overlay), stack);

	g_object_set_data(G_OBJECT(overlay), "md-stack", stack);
	g_object_set_data(G_OBJECT(overlay), "md-rendered", r_sw);
	g_object_set_data(G_OBJECT(overlay), "md-editor", e_sw);

	if (is_editable) {
		GtkWidget *btn = gtk_button_new_with_label("✎");
		gtk_widget_set_size_request(btn, 28, 28);
		gtk_widget_set_halign(btn, GTK_ALIGN_END);
		gtk_widget_set_valign(btn, GTK_ALIGN_START);
		gtk_widget_set_margin_top(btn, 4);
		gtk_widget_set_margin_end(btn, 4);
		g_object_set_data(G_OBJECT(overlay), "md-btn", btn);
		g_signal_connect(btn, "clicked", G_CALLBACK(md_toggle_edit), md);
		gtk_overlay_add_overlay(GTK_OVERLAY(overlay), btn);
	}

	g_object_set_data(G_OBJECT(r_tv), "md-overlay", overlay);
	g_signal_connect(r_tv, "button-press-event",
	                 G_CALLBACK(on_md_double_click), md);

	g_object_set_data_full(G_OBJECT(overlay), "md-data", md, g_free);
	apply_properties(w, overlay);
	return overlay;
}

static WidgetFn dispatch[WIDGET_MARKDOWN + 1] = {
	[WIDGET_APP]              = w_app,
	[WIDGET_WINDOW]           = w_window,
	[WIDGET_BOX]              = w_box,
	[WIDGET_LABEL]            = w_label,
	[WIDGET_SCROLLEDVIEWPORT] = w_scrolled,
	[WIDGET_NOTEBOOK]         = w_notebook,
	[WIDGET_HSPACER]          = w_hspacer,
	[WIDGET_VSPACER]          = w_vspacer,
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
	[WIDGET_DIALOG]           = w_dialog,
	[WIDGET_EMOJI]            = w_emoji,
	[WIDGET_TITLE]            = w_title,
	[WIDGET_EXPANDER]         = w_expander,
	[WIDGET_MARKDOWN]         = w_markdown,
};

static GtkWidget *widget_build(VeneerWidget *w, VeneerCtx *ctx) {
	if (w->type < 0 || w->type > WIDGET_MARKDOWN || !dispatch[w->type])
		return NULL;
	return dispatch[w->type](w, ctx);
}

void widget_build_tree(VeneerCtx *ctx) {
	VeneerTree *tree = &ctx->surface->tree;
	VeneerWidget *root = veneer_find(tree, tree->root_id);
	if (!root) {
		log_error("veneer: root widget %u not found", tree->root_id);
		return;
	}

	/* If root is App (passthrough), iterate children to build windows */
	if (root->type == WIDGET_APP) {
		for (int i = 0; i < root->child_count && ctx->surface->window_count < VENEER_MAX_WINDOWS; i++) {
			VeneerWidget *child = veneer_find(tree, root->children[i]);
			if (!child) continue;

			/* Window and Dialog become top-level windows */
			if (child->type == WIDGET_WINDOW || child->type == WIDGET_DIALOG) {
				GtkWidget *gtk = widget_build(child, ctx);
				if (gtk) {
					child->gtk = gtk;
					ctx->surface->windows[ctx->surface->window_count++] = gtk;
					if (!ctx->surface->active_window)
						ctx->surface->active_window = gtk;
				}
			} else {
				/* Non-window child: build and treat as single window */
				GtkWidget *gtk = widget_build(child, ctx);
				if (gtk) {
					child->gtk = gtk;
					ctx->surface->windows[ctx->surface->window_count++] = gtk;
					if (!ctx->surface->active_window)
						ctx->surface->active_window = gtk;
				}
			}
		}
		if (ctx->surface->window_count > 0) {
			log_info("veneer: built %d windows", ctx->surface->window_count);
		}
		return;
	}

	/* Single root widget (not App) — build as one window */
	GtkWidget *gtk = widget_build(root, ctx);
	if (!gtk) {
		log_error("veneer: failed to build root widget type=%d", root->type);
		return;
	}
	root->gtk = gtk;
	ctx->surface->windows[0] = gtk;
	ctx->surface->window_count = 1;
	ctx->surface->active_window = gtk;
}
