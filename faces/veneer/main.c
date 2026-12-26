/* main.c */
/* veneer — GTK3 face for Facade */

#define _DEFAULT_SOURCE
#include "veneer.h"
#include "widget.h"
#include <facade/log.h>

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

/* --- Veneer state machine --- */
typedef enum {
	VENEER_NORMAL,      /* window alive, processing events */
	VENEER_CLOSING,     /* sent CMD_CLOSE, waiting for CLOSE_ACK */
	VENEER_DEAD         /* received CLOSE_ACK, ready to exit */
} veneer_state_t;

static facade_face_conn_t *face = NULL;
static VeneerSurface surfaces[VENEER_MAX_SURFACES];
static int surface_count = 0;
static veneer_state_t veneer_state = VENEER_NORMAL;
static int gtk_running = 0;

/* Topology A: key windows by (session_id, surface_id) — never surface alone. */
static VeneerSurface *find_surface(uint16_t session_id, uint16_t sid) {
	for (int i = 0; i < surface_count; i++) {
		if (surfaces[i].session_id == session_id && surfaces[i].id == sid)
			return &surfaces[i];
	}
	return NULL;
}

static VeneerSurface *create_surface(uint16_t session_id, uint16_t sid) {
	if (surface_count >= VENEER_MAX_SURFACES) return NULL;
	VeneerSurface *s = &surfaces[surface_count++];
	memset(s, 0, sizeof(*s));
	veneer_tree_init(&s->tree);
	s->session_id = session_id;
	s->id = sid;
	s->zoom = 1.0f;
	s->base_font_size = 14;
	return s;
}

static gboolean rebuild_tree(gpointer data);

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	if (!surf) surf = create_surface(session_id, sid);
	if (!surf) return;
	VeneerTree *tree = &surf->tree;
	VeneerWidget *w = veneer_add(tree, nid, wtype);
	if (tree->count == 1) tree->root_id = nid;
	if (w && child_ids && child_count > 0) {
		int n = child_count < VENEER_MAX_CHILDREN ? child_count : VENEER_MAX_CHILDREN;
		memcpy(w->children, child_ids, n * sizeof(uint32_t));
		w->child_count = n;
	}
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)len; (void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	VeneerWidget *w = veneer_find(&surf->tree, nid);
	if (!w) return;
	switch (type) {
	case TAG_STRING:
		veneer_set_str(w, pkey, val ? (const char *)val : "");
		break;
	case TAG_INT:
		if (val && len >= 8) veneer_set_int(w, pkey, *(const int64_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= 8) veneer_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val) veneer_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	}
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t btype, const char *var, void *ud) {
	(void)sid; (void)nid; (void)pkey; (void)btype; (void)var; (void)ud;
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	surf->tree_ready = 1;
	log_info("veneer: surface %u tree done", sid);

	if (surf->rebuilding || (gtk_running && !surf->windows[0])) {
		surf->rebuilding = 1;
		/* H1: vars that land before widget_build are stashed and flushed
		 * at mark_built — attach-live REPLACE fakes FACE_READY first. */
		facade_face_surface_mark_unbuilt(face, session_id, sid);
		g_idle_add(rebuild_tree, surf);
	}
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	log_info("veneer: on_close sid=%u surf=%p state=%d windows=%d",
	         sid, (void*)surf, veneer_state, surf ? surf->window_count : -1);
	if (!surf) return;
	/* Broker-initiated drop (forced teardown). User X hides first and
	 * only destroys on CLOSE_ACK / Force Close — see on_delete_event. */
	log_info("veneer: surface %u close received, destroying windows", sid);

	if (surf->windows[0]) {
		gtk_window_get_position(GTK_WINDOW(surf->windows[0]),
		                        &surf->geom_x, &surf->geom_y);
		gtk_window_get_size(GTK_WINDOW(surf->windows[0]),
		                    &surf->geom_w, &surf->geom_h);
		surf->geom_valid = 1;
	}

	for (int i = 0; i < surf->window_count; i++) {
		if (surf->windows[i]) {
			g_signal_handlers_disconnect_by_data(surf->windows[i], surf);
			gtk_widget_destroy(surf->windows[i]);
			surf->windows[i] = NULL;
		}
	}
	surf->window_count = 0;
	surf->active_window = NULL;

	veneer_tree_init(&surf->tree);
	surf->tree_ready = 0;
	surf->rebuilding = 1;

	log_info("veneer: surface %u ready for new tree", sid);
}

/* Hide-first (V4 lifecycle): user X hides the window immediately and sends
 * CMD_CLOSE. Destroy waits for CLOSE_ACK or Force Close. */
static gboolean on_delete_event(GtkWidget *w, GdkEvent *e, gpointer user_data) {
	(void)e;
	VeneerSurface *surf = user_data;
	if (!surf || !face) return FALSE;

	log_info("veneer: delete-event sid=%u — hide-first, CMD_CLOSE", surf->id);
	gtk_widget_hide(w);

	if (veneer_state == VENEER_NORMAL && surf->id) {
		facade_face_close(face, surf->session_id, surf->id);
		veneer_state = VENEER_CLOSING;
	}
	return TRUE; /* do not destroy */
}

static void on_prompt_reopen(uint16_t session_id, uint16_t sid, uint8_t reason, uint32_t remaining,
                             const char *text, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	log_info("veneer: PROMPT_REOPEN sid=%u reason=%u remaining=%u text='%s'",
	         sid, reason, remaining, text ? text : "");

	GtkWidget *dlg = gtk_message_dialog_new(
	    surf && surf->active_window ? GTK_WINDOW(surf->active_window) : NULL,
	    GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
	    "%s",
	    (text && text[0]) ? text : "Keep this window open?");
	gtk_message_dialog_format_secondary_text(
	    GTK_MESSAGE_DIALOG(dlg),
	    remaining == 0 ? "This is the last window."
	                   : "%u other window(s) remain.", remaining);
	gtk_dialog_add_button(GTK_DIALOG(dlg), "OK", GTK_RESPONSE_OK);
	gtk_dialog_add_button(GTK_DIALOG(dlg), "Force Close", GTK_RESPONSE_REJECT);

	gint resp = gtk_dialog_run(GTK_DIALOG(dlg));
	gtk_widget_destroy(dlg);

	if (resp == GTK_RESPONSE_OK) {
		log_info("veneer: reopen OK sid=%u — unhide", sid);
		if (surf) {
			for (int i = 0; i < surf->window_count; i++)
				if (surf->windows[i])
					gtk_widget_show_all(surf->windows[i]);
		}
		facade_face_reopen_ok(face, session_id, sid);
		veneer_state = VENEER_NORMAL;
	} else {
		log_info("veneer: force close sid=%u", sid);
		if (surf) {
			for (int i = 0; i < surf->window_count; i++) {
				if (surf->windows[i]) {
					g_signal_handlers_disconnect_by_data(surf->windows[i], surf);
					gtk_widget_destroy(surf->windows[i]);
					surf->windows[i] = NULL;
				}
			}
			surf->window_count = 0;
			surf->active_window = NULL;
		}
		facade_face_force_close(face, session_id, sid);
		veneer_state = VENEER_DEAD;
	}
}

/* Phase 5: hide for reload/swap — keep the slot, do not send CMD_CLOSE.
 * Save geometry here; on_close (SURFACE_GONE) tears the widgets down.
 * w_window restores the saved rect so REPLACE does not recenter. */
static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	log_info("veneer: HIDE_SURFACE sid=%u reason=%u", sid, reason);
	if (!surf) return;
	if (surf->windows[0]) {
		gtk_window_get_position(GTK_WINDOW(surf->windows[0]),
		                        &surf->geom_x, &surf->geom_y);
		gtk_window_get_size(GTK_WINDOW(surf->windows[0]),
		                    &surf->geom_w, &surf->geom_h);
		surf->geom_valid = 1;
	}
	for (int i = 0; i < surf->window_count; i++)
		if (surf->windows[i])
			gtk_widget_hide(surf->windows[i]);
}

static void on_capture(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	if (!surf || !surf->windows[0]) {
		log_warn("on_capture: surface %u not ready", sid);
		facade_face_send_capture_image(face, session_id, sid, NULL, 0);
		return;
	}

	GdkWindow *gdk_win = gtk_widget_get_window(surf->windows[0]);
	if (!gdk_win) {
		log_warn("on_capture: no GdkWindow for surface %u", sid);
		facade_face_send_capture_image(face, session_id, sid, NULL, 0);
		return;
	}

	/* GTK 3.24.49: -1 (full window) falls into gdk_pixbuf_get_from_surface's
	 * width/height assertion — resolve the size explicitly. */
	int gw = gdk_window_get_width(gdk_win);
	int gh = gdk_window_get_height(gdk_win);
	if (gw <= 0 || gh <= 0) {
		log_warn("on_capture: surface %u has no drawable area (%dx%d)", sid, gw, gh);
		facade_face_send_capture_image(face, session_id, sid, NULL, 0);
		return;
	}

	GdkPixbuf *pix = gdk_pixbuf_get_from_window(gdk_win, 0, 0, gw, gh);
	if (!pix) {
		log_warn("on_capture: gdk_pixbuf_get_from_window failed for surface %u", sid);
		facade_face_send_capture_image(face, session_id, sid, NULL, 0);
		return;
	}

	gchar *buf = NULL;
	gsize len = 0;
	GError *err = NULL;
	gdk_pixbuf_save_to_buffer(pix, &buf, &len, "png", &err, NULL);
	g_object_unref(pix);

	if (err) {
		log_warn("on_capture: PNG encode failed: %s", err->message);
		g_error_free(err);
		facade_face_send_capture_image(face, session_id, sid, NULL, 0);
		return;
	}

	log_info("on_capture: surface %u captured %zu bytes PNG", sid, len);
	facade_face_send_capture_image(face, session_id, sid, (const uint8_t *)buf, (uint32_t)len);
	g_free(buf);
}

/* Numeric read for range widgets. Faces push ints/floats/strings alike —
 * groucho's sheet vars are strings to match every other sheet column — so
 * accept all four tags rather than dropping the typed ones. */
static int val_as_double(uint8_t type, const void *val, double *out) {
	if (!val) return 0;
	switch (type) {
	case TAG_STRING: {
		const char *s = (const char *)val;
		if (!s[0]) return 0;
		*out = atof(s);
		return 1;
	}
	case TAG_BOOL:
		*out = *(const uint8_t *)val ? 1.0 : 0.0;
		return 1;
	case TAG_INT: {
		/* Wire int is int32 (facade_face_send_var_int / pack_value). */
		int32_t i32;
		memcpy(&i32, val, sizeof i32);
		*out = (double)i32;
		return 1;
	}
	case TAG_FLOAT: {
		double d;
		memcpy(&d, val, sizeof d);
		*out = d;
		return 1;
	}
	default:
		return 0;
	}
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                   uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)len; (void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	if (!surf) { log_warn("on_var: no surface %u", sid); return; }
	VeneerWidget *w = veneer_find(&surf->tree, nid);
	if (!w || !w->gtk) {
		/* Early-tree var before widgets exist — expected, not a fault. */
		log_debug("on_var: no widget for node %u (gtk=%p)", nid, w ? (void*)w->gtk : NULL);
		return;
	}

	/* Bool bindings arrive as TAG_BOOL (default(false) / send_var_bool)
	 * and as TAG_STRING ("true"/"false") from string pushes — normalize
	 * so one handler serves both, instead of dropping the bools. */
	char nbuf[16];
	const char *str = NULL;
	if (type == TAG_STRING && val) str = (const char *)val;
	else if (type == TAG_BOOL && val) {
		snprintf(nbuf, sizeof(nbuf), "%s",
		         (*(const uint8_t *)val) ? "true" : "false");
		str = nbuf;
	}

	/* Range widgets take the numeric reading — value/min/max may arrive
	 * typed (int/float) or as a string (groucho sheet vars). */
	if (GTK_IS_RANGE(w->gtk) &&
	    (pkey == PROP_VALUE || pkey == PROP_MIN || pkey == PROP_MAX)) {
		double d;
		if (!val_as_double(type, val, &d)) return;
		GtkRange *range = GTK_RANGE(w->gtk);
		if (pkey == PROP_VALUE) {
			/* App-driven position: suppress the write-back echo. */
			g_object_set_data(G_OBJECT(w->gtk), "veneer-suppress-onchange",
			                  GINT_TO_POINTER(1));
			gtk_range_set_value(range, d);
			g_object_set_data(G_OBJECT(w->gtk), "veneer-suppress-onchange",
			                  NULL);
		} else if (pkey == PROP_MAX) {
			/* Keep the lower bound; only the track end moves. */
			GtkAdjustment *adj = gtk_range_get_adjustment(range);
			gtk_adjustment_set_upper(adj, d);
			/* A shorter list can leave the value past the new max. */
			if (gtk_range_get_value(range) > d) {
				g_object_set_data(G_OBJECT(w->gtk), "veneer-suppress-onchange",
				                  GINT_TO_POINTER(1));
				gtk_range_set_value(range, d);
				g_object_set_data(G_OBJECT(w->gtk), "veneer-suppress-onchange",
				                  NULL);
			}
		} else {
			GtkAdjustment *adj = gtk_range_get_adjustment(range);
			gtk_adjustment_set_lower(adj, d);
		}
		log_debug("on_var: surface=%u node=%u range pkey=%d -> %g",
		          sid, nid, pkey, d);
		return;
	}

	if (!str) return;

	if (pkey == PROP_TEXT) {
		if (w->type == WIDGET_MARKDOWN) {
		 GtkWidget *stack = g_object_get_data(G_OBJECT(w->gtk), "md-stack");
			if (stack) {
				GtkWidget *rendered_sw = g_object_get_data(G_OBJECT(w->gtk), "md-rendered");
				GtkTextView *tv = GTK_TEXT_VIEW(gtk_bin_get_child(GTK_BIN(rendered_sw)));
				md_render(gtk_text_view_get_buffer(tv), str);
				MdWidgetData *md = g_object_get_data(G_OBJECT(w->gtk), "md-data");
				if (md) {
					g_free(md->source_text);
					md->source_text = g_strdup(str);
				}
			}
		} else if (GTK_IS_LABEL(w->gtk)) {
			log_debug("on_var: surface=%u node=%u label text='%s'", sid, nid, str);
			gtk_label_set_text(GTK_LABEL(w->gtk), str);
		} else if (GTK_IS_BUTTON(w->gtk))
			gtk_button_set_label(GTK_BUTTON(w->gtk), str);
		else if (GTK_IS_WINDOW(w->gtk))
			gtk_window_set_title(GTK_WINDOW(w->gtk), str);
		else if (GTK_IS_ENTRY(w->gtk))
			gtk_entry_set_text(GTK_ENTRY(w->gtk), str);
		else if (GTK_IS_SCROLLED_WINDOW(w->gtk)) {
			/* TextArea: w->gtk is the scroller; text lives in the child. */
			GtkWidget *child = gtk_bin_get_child(GTK_BIN(w->gtk));
			if (child && GTK_IS_TEXT_VIEW(child)) {
				GtkTextBuffer *buf =
					gtk_text_view_get_buffer(GTK_TEXT_VIEW(child));
				gtk_text_buffer_set_text(buf, str, -1);
				log_debug("on_var: surface=%u node=%u textarea text='%s'",
				          sid, nid, str);
			}
		}
		else if (GTK_IS_STATUSBAR(w->gtk)) {
			gtk_statusbar_pop(GTK_STATUSBAR(w->gtk),
			                  gtk_statusbar_get_context_id(GTK_STATUSBAR(w->gtk), "default"));
			gtk_statusbar_push(GTK_STATUSBAR(w->gtk),
			                   gtk_statusbar_get_context_id(GTK_STATUSBAR(w->gtk), "default"),
			                   str);
		}
	} else if (pkey == PROP_VALUE && GTK_IS_PROGRESS_BAR(w->gtk)) {
		double v = atof(str);
		gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(w->gtk), v / 100.0);
	} else if (pkey == PROP_CHECKED && GTK_IS_TOGGLE_BUTTON(w->gtk)) {
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->gtk),
		                             strcmp(str, "true") == 0);
	} else if (pkey == PROP_MUTED) {
		/* Style, not content — store it so the rebuild sees it, then
		 * re-render (muted shares the label attr list with bold/heft). */
		int muted = strcmp(str, "true") == 0;
		veneer_set_bool(w, PROP_MUTED, muted);
		widget_apply_muted(w, w->gtk);
		log_debug("on_var: surface=%u node=%u muted=%d", sid, nid, muted);
	} else if (pkey == PROP_URI && GTK_IS_IMAGE(w->gtk)) {
		if (str && str[0]) {
			struct stat st;
			if (stat(str, &st) == 0 && st.st_size > 0)
				gtk_image_set_from_file(GTK_IMAGE(w->gtk), str);
		}
	} else if (pkey == PROP_TITLE && GTK_IS_WINDOW(w->gtk)) {
		gtk_window_set_title(GTK_WINDOW(w->gtk), str);
	} else if (pkey == PROP_OPTIONS && GTK_IS_COMBO_BOX(w->gtk)) {
		GtkComboBoxText *combo = GTK_COMBO_BOX_TEXT(w->gtk);
		GtkWidget *toplevel = gtk_widget_get_toplevel(w->gtk);
		/* Poll-driven set_var(face_options) rebuilds the list every few
		 * seconds. set_active() emits "changed" → onchange → app resets
		 * selection to index 0. Suppress only when restoring a prior
		 * index; first populate (prev < 0) must fire so the app learns
		 * the initial selection. */
		int prev = gtk_combo_box_get_active(GTK_COMBO_BOX(combo));
		int restoring = (prev >= 0);
		if (restoring)
			g_object_set_data(G_OBJECT(combo), "veneer-suppress-onchange",
			                  GINT_TO_POINTER(1));
		if (toplevel) gdk_window_freeze_updates(gtk_widget_get_window(toplevel));
		gtk_combo_box_text_remove_all(combo);
		char *buf = g_strdup(str);
		char *tok = strtok(buf, ",");
		int n_items = 0;
		while (tok) {
			while (*tok == ' ') tok++;
			gtk_combo_box_text_append_text(combo, tok);
			n_items++;
			tok = strtok(NULL, ",");
		}
		g_free(buf);
		int sel = (prev >= 0 && prev < n_items) ? prev : 0;
		if (n_items > 0)
			gtk_combo_box_set_active(GTK_COMBO_BOX(combo), sel);
		if (toplevel) gdk_window_thaw_updates(gtk_widget_get_window(toplevel));
		if (restoring)
			g_object_set_data(G_OBJECT(combo), "veneer-suppress-onchange", NULL);
	} else if (pkey == PROP_SELECTED && GTK_IS_COMBO_BOX(w->gtk)) {
		int idx = atoi(str);
		GtkTreeModel *model = gtk_combo_box_get_model(GTK_COMBO_BOX(w->gtk));
		int n_items = model ? (int)gtk_tree_model_iter_n_children(model, NULL) : 0;
		if (idx >= 0 && idx < n_items) {
			g_object_set_data(G_OBJECT(w->gtk), "veneer-suppress-onchange",
			                  GINT_TO_POINTER(1));
			gtk_combo_box_set_active(GTK_COMBO_BOX(w->gtk), idx);
			g_object_set_data(G_OBJECT(w->gtk), "veneer-suppress-onchange", NULL);
		}
	} else if (pkey == PROP_SELECTED && GTK_IS_NOTEBOOK(w->gtk)) {
		int page = atoi(str);
		int n_pages = gtk_notebook_get_n_pages(GTK_NOTEBOOK(w->gtk));
		if (page >= 0 && page < n_pages)
			gtk_notebook_set_current_page(GTK_NOTEBOOK(w->gtk), page);
	}
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name, uint8_t type,
                       const void *val, uint16_t len, void *ud) {
	(void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("veneer: signal '%s'", name);
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect, const char *content,
                       uint32_t len, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	if (surf->window_count > 0) {
		veneer_stylesheet_apply(surf, dialect, content, len);
	} else {
		surf->pending_dialect = dialect;
		free(surf->pending_style);
		surf->pending_style = malloc(len);
		if (surf->pending_style) {
			memcpy(surf->pending_style, content, len);
			surf->pending_style_len = len;
		}
	}
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	if (level >= 0 && level <= 3)
		fprintf(stderr, "[veneer %s] %s\n", lvl[level], msg);
}

static void on_window_destroy(GtkWidget *window, gpointer user_data) {
	VeneerSurface *surf = user_data;
	(void)window;
	if (!surf) return;
	surf->window_count--;
	log_info("veneer: on_window_destroy sid=%u state=%d remaining_windows=%d gtk_running=%d",
	         surf->id, veneer_state, surf->window_count, gtk_running);

	if (!gtk_running) return;

	if (face && surf->id && veneer_state == VENEER_NORMAL) {
		/* Only send CMD_CLOSE if broker didn't already initiate close.
		 * If on_close already fired (broker sent CMD_CLOSE), the face
		 * library handles the protocol — don't send a duplicate. */
		log_info("veneer: window destroyed, sending CLOSE for surface %u", surf->id);
		facade_face_close(face, surf->session_id, surf->id);
		veneer_state = VENEER_CLOSING;
	} else if (veneer_state == VENEER_CLOSING) {
		log_debug("veneer: window destroyed, close already pending for surface %u", surf->id);
	}
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	VeneerSurface *surf = find_surface(session_id, sid);
	log_info("veneer: on_close_ack sid=%u state=%d", sid, veneer_state);

	/* Clean up surface */
	if (surf) {
		for (int i = 0; i < surf->window_count; i++) {
			if (surf->windows[i]) {
				g_signal_handlers_disconnect_by_data(surf->windows[i], surf);
				surf->windows[i] = NULL;
			}
		}
		surf->window_count = 0;
		surf->active_window = NULL;
	}

	veneer_state = VENEER_DEAD;
	gtk_main_quit();
}

static int last_activity = 0;
static volatile int g_running = 1;

static gboolean ipc_poll(gpointer data) {
	(void)data;
	if (!g_running) {
		log_info("veneer: received signal, exiting");
		gtk_main_quit();
		return FALSE;
	}
	if (veneer_state == VENEER_CLOSING) {
		/* ACK timeout fallback — exit after 5s even without ACK */
		static int wait_count = 0;
		if (++wait_count > 500) {
			log_warn("veneer: close ACK timeout, forcing exit (wait=%d)", wait_count);
			veneer_state = VENEER_DEAD;
			gtk_main_quit();
		}
	}

	int rc = facade_face_drain(face);

	if (rc < 0) {
		log_warn("veneer: face drain error %d, exiting", rc);
		gtk_main_quit();
		return TRUE;
	}

	if (rc > 0)
		last_activity = 0;
	else
		last_activity++;

	/* No IPC activity for 60s with no visible windows = orphaned, exit */
	if (last_activity > 6000) {
		int total_windows = 0;
		for (int i = 0; i < surface_count; i++)
			total_windows += surfaces[i].window_count;
		if (total_windows == 0) {
			log_warn("veneer: no activity (idle=%d) and no windows for 60s, exiting", last_activity);
			gtk_main_quit();
		}
	}

	return TRUE;
}

static gboolean rebuild_tree(gpointer data) {
	VeneerSurface *surf = data;
	if (!surf->tree_ready || !surf->rebuilding) return FALSE;

	log_info("veneer: rebuilding tree for surface %u", surf->id);

	VeneerCtx ctx = { .face = face, .session_id = surf->session_id, .surface_id = surf->id,
	                  .surface = surf };
	widget_build_tree(&ctx);

	if (surf->pending_style && surf->pending_style_len > 0) {
		if (surf->windows[0]) {
			veneer_stylesheet_apply(surf, surf->pending_dialect,
			                        surf->pending_style, surf->pending_style_len);
		}
		free(surf->pending_style);
		surf->pending_style = NULL;
		surf->pending_style_len = 0;
	}

	for (int i = 0; i < surf->window_count; i++) {
		if (surf->windows[i]) {
			g_signal_connect(surf->windows[i], "delete-event",
			                 G_CALLBACK(on_delete_event), surf);
			g_signal_connect(surf->windows[i], "destroy",
			                 G_CALLBACK(on_window_destroy), surf);
			gtk_widget_show_all(surf->windows[i]);
		}
	}

	surf->rebuilding = 0;
	facade_face_surface_mark_built(face, surf->session_id, surf->id);
	/* Hot reload: broker/squiz waits for FACE_READY after re-NEW_SURFACE. */
	log_info("sending FACE_READY for s%u/%u (rebuild)", surf->session_id, surf->id);
	facade_face_ready(face, surf->session_id, surf->id);
	return FALSE;
}

static void sighandler(int sig) { (void)sig; g_running = 0; }

/* Ctrl+wheel zoom: intercept at GDK so GtkScrolledWindow does not
 * swallow the gesture. Lookup must be generous: gtk_get_event_widget
 * can return a stray node whose parent chain never hits the tagged
 * Window (the 6e33979 "fix" that silently missed zoom). Try both
 * walks, then match the event's toplevel GdkWindow against ours,
 * then fall back to a lone surface. */
static VeneerSurface *surface_from_widget(GtkWidget *widget) {
	while (widget) {
		VeneerSurface *surf = g_object_get_data(G_OBJECT(widget), "veneer-surface");
		if (surf) return surf;
		widget = gtk_widget_get_parent(widget);
	}
	return NULL;
}

static VeneerSurface *surface_for_event(GdkEvent *event) {
	VeneerSurface *surf = surface_from_widget(gtk_get_event_widget(event));
	if (surf) return surf;

	GdkWindow *gw = gdk_event_get_window(event);
	if (gw) {
		gpointer user_data = NULL;
		gdk_window_get_user_data(gw, &user_data);
		surf = surface_from_widget(GTK_WIDGET(user_data));
		if (surf) return surf;

		/* Event windows often have NULL user_data. Match toplevel. */
		GdkWindow *top = gw;
		while (gdk_window_get_parent(top))
			top = gdk_window_get_parent(top);
		for (int i = 0; i < surface_count; i++) {
			for (int w = 0; w < surfaces[i].window_count; w++) {
				GtkWidget *win = surfaces[i].windows[w];
				if (win && gtk_widget_get_window(win) == top)
					return &surfaces[i];
			}
		}
	}
	/* One surface on screen: no ambiguity. */
	if (surface_count == 1 && surfaces[0].window_count > 0)
		return &surfaces[0];
	return NULL;
}

static void zoom_event_handler(GdkEvent *event, gpointer data) {
	(void)data;
	int dir = 0;
	unsigned state = 0;
	int ctrl = 0;
	if (event->type == GDK_SCROLL) {
		GdkEventScroll *s = (GdkEventScroll *)event;
		state = (unsigned)s->state;
		ctrl = (s->state & GDK_CONTROL_MASK) ? 1 : 0;
		if (s->direction == GDK_SCROLL_UP) dir = 1;
		else if (s->direction == GDK_SCROLL_DOWN) dir = -1;
		else if (s->direction == GDK_SCROLL_SMOOTH)
			dir = (s->delta_y < 0) ? 1 : (s->delta_y > 0) ? -1 : 0;
	} else if (event->type == GDK_BUTTON_PRESS) {
		GdkEventButton *b = (GdkEventButton *)event;
		state = (unsigned)b->state;
		ctrl = (b->state & GDK_CONTROL_MASK) ? 1 : 0;
		if (b->button == 4) dir = 1;
		else if (b->button == 5) dir = -1;
	}
	if (dir != 0) {
		VeneerSurface *surf = surface_for_event(event);
		log_info("scroll: type=%d state=0x%x dir=%d ctrl=%d surf=%p",
		         (int)event->type, state, dir, ctrl, (void *)surf);
		if (ctrl && surf) {
			veneer_zoom_step(surf, dir);
			return;
		}
	} else if (event->type == GDK_SCROLL || event->type == GDK_BUTTON_PRESS) {
		log_info("scroll: type=%d state=0x%x dir=0 (ignored)",
		         (int)event->type, state);
	}
	gtk_main_do_event(event);
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (!uri)
			uri = argv[i];
		else if (!session_id)
			session_id = (uint32_t)atoi(argv[i]);
	}

	if (!uri || !session_id) {
		fprintf(stderr, "usage: veneer --facaded-socket <uri> --session-id <id>\n");
		return 1;
	}

	log_init(NULL);
	log_set_session(session_id);
	log_info("veneer starting: uri=%s session=%u", uri, session_id);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	surface_count = 0;

	gtk_init(&argc, &argv);
	gdk_event_handler_set(zoom_event_handler, NULL, NULL);

	log_info("connecting to facaded...");
	face = facade_face_connect(uri, session_id);
	if (!face) {
		log_error("failed to connect to %s", uri);
		return 1;
	}
	log_info("connected to facaded");

	/* Pass NULL as ud — callbacks find surfaces by sid */
	facade_face_on_widget(face, on_widget, NULL);
	facade_face_on_prop(face, on_prop, NULL);
	facade_face_on_bind(face, on_bind, NULL);
	facade_face_on_done(face, on_done, NULL);
	facade_face_on_var(face, on_var, NULL);
	facade_face_on_signal(face, on_signal, NULL);
	facade_face_on_config(face, on_config, NULL);
	facade_face_on_close(face, on_close, NULL);
	facade_face_on_close_ack(face, on_close_ack, NULL);
	facade_face_on_prompt_reopen(face, on_prompt_reopen, NULL);
	facade_face_on_hide(face, on_hide, NULL);
	facade_face_on_capture(face, on_capture, NULL);
	facade_face_set_log(face, on_log, NULL);

	/* App-channel URI composed by the face lib under $FACADE_HOME/sock/ */
	log_info("sending FACE_HELLO stem=veneer session=%u", session_id);
	facade_face_hello(face, "veneer");

	/* Wait for first surface tree */
	log_info("waiting for tree...");
	int got_tree = facade_face_wait_for_tree(face, 2000);
	if (got_tree <= 0) {
		log_error("no tree received");
		facade_face_disconnect(face);
		return 1;
	}

	/* Build all surfaces that have trees ready */
	for (int i = 0; i < surface_count; i++) {
		VeneerSurface *surf = &surfaces[i];
		if (!surf->tree_ready) continue;

		VeneerCtx ctx = { .face = face, .session_id = surf->session_id, .surface_id = surf->id,
		                  .surface = surf };
		log_info("building surface %u...", surf->id);
		widget_build_tree(&ctx);

		if (!surf->windows[0]) {
			log_error("surface %u: failed to build GTK window", surf->id);
			continue;
		}

		if (surf->pending_style && surf->pending_style_len > 0) {
			log_info("applying stylesheet for surface %u", surf->id);
			veneer_stylesheet_apply(surf, surf->pending_dialect,
			                        surf->pending_style, surf->pending_style_len);
			free(surf->pending_style);
			surf->pending_style = NULL;
			surf->pending_style_len = 0;
		}

		log_info("sending FACE_READY for s%u/%u", surf->session_id, surf->id);
		facade_face_ready(face, surf->session_id, surf->id);

		for (int j = 0; j < surf->window_count; j++) {
			if (surf->windows[j]) {
				g_signal_connect(surf->windows[j], "delete-event",
				                 G_CALLBACK(on_delete_event), surf);
				g_signal_connect(surf->windows[j], "destroy",
				                 G_CALLBACK(on_window_destroy), surf);
				gtk_widget_show_all(surf->windows[j]);
			}
		}
	}

	g_timeout_add(10, ipc_poll, face);

	gtk_running = 1;
	gtk_main();

	facade_face_disconnect(face);
	log_info("veneer exiting");
	log_close();
	return 0;
}
