/* main.c — trinket: entry, face callbacks, Tcl/Tk event loop, lifecycle
 *
 * The face owns the loop so IPC and Tk events interleave:
 *   poll(≤10ms) → drain → Tcl_DoOneEvent until empty
 * Rebuilds are flagged during drain and run between drain and the event
 * pump (veneer's g_idle_add re-entrancy rule, without GLib).
 */

#define _DEFAULT_SOURCE
#include "trinket.h"
#include "widget.h"
#include "capture.h"
#include "style.h"
#include <facade/log.h>

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ── surfaces ── */

static TrinkSurface surfaces[TRINKET_MAX_SURFACES];
static int surface_count = 0;
static int g_running = 1;
static int last_activity = 0;

/* Topology A: key windows by (session_id, surface_id) — never surface alone. */
static TrinkSurface *find_surface(uint16_t session_id, uint16_t sid) {
	for (int i = 0; i < surface_count; i++)
		if (surfaces[i].session_id == session_id && surfaces[i].id == sid)
			return &surfaces[i];
	return NULL;
}

static TrinkSurface *create_surface(uint16_t session_id, uint16_t sid) {
	if (surface_count >= TRINKET_MAX_SURFACES) return NULL;
	TrinkSurface *s = &surfaces[surface_count++];
	memset(s, 0, sizeof *s);
	trinket_tree_init(&s->tree);
	s->session_id = session_id;
	s->id = sid;
	s->zoom = 1.0f;
	s->base_font_size = 14;
	return s;
}

static void save_geometry(TrinkSurface *surf) {
	if (!surf->windows[0][0]) return;
	if (trinket_evalf("list [winfo rootx %s] [winfo rooty %s] "
	                  "[winfo width %s] [winfo height %s]",
	                  surf->windows[0], surf->windows[0],
	                  surf->windows[0], surf->windows[0]) != 0)
		return;
	const char *r = Tcl_GetStringResult(g_interp);
	int x = 0, y = 0, w = 0, h = 0;
	if (sscanf(r, "%d %d %d %d", &x, &y, &w, &h) == 4 && w > 0 && h > 0) {
		surf->geom_x = x; surf->geom_y = y;
		surf->geom_w = w; surf->geom_h = h;
		surf->geom_valid = 1;
	}
}

static void destroy_windows(TrinkSurface *surf) {
	for (int i = 0; i < surf->window_count; i++) {
		if (surf->windows[i][0]) {
			trinket_evalf("destroy %s", surf->windows[i]);
			surf->windows[i][0] = '\0';
		}
	}
	surf->window_count = 0;
	surf->active_window[0] = '\0';
}

static void do_rebuild(TrinkSurface *surf) {
	if (!surf->tree_ready || !surf->rebuilding) return;
	log_info("trinket: rebuilding tree for surface %u", surf->id);

	destroy_windows(surf);
	TrinkCtx ctx = {
		.face = g_face, .session_id = surf->session_id,
		.surface_id = surf->id, .surface = surf
	};
	widget_build_tree(&ctx);

	if (surf->pending_style && surf->pending_style_len > 0) {
		trinket_stylesheet_apply(surf, surf->pending_dialect,
		                        surf->pending_style, surf->pending_style_len);
		free(surf->pending_style);
		surf->pending_style = NULL;
		surf->pending_style_len = 0;
	}

	surf->rebuilding = 0;
	facade_face_surface_mark_built(g_face, surf->session_id, surf->id);
	log_info("trinket: sending FACE_READY for s%u/%u (rebuild)",
	         surf->session_id, surf->id);
	facade_face_ready(g_face, surf->session_id, surf->id);
}

/* ── face callbacks ── */

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype,
                      uint32_t nid, uint8_t child_count,
                      const uint32_t *child_ids, void *ud) {
	(void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	if (!surf) surf = create_surface(session_id, sid);
	if (!surf) return;
	TrinkTree *tree = &surf->tree;
	TrinkWidget *w = trinket_add(tree, nid, wtype);
	if (tree->count == 1) tree->root_id = nid;
	if (w && child_ids && child_count > 0) {
		int n = child_count < TRINKET_MAX_CHILDREN ? child_count
		                                           : TRINKET_MAX_CHILDREN;
		memcpy(w->children, child_ids, n * sizeof(uint32_t));
		w->child_count = n;
	}
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t type, const void *val,
                    uint16_t len, void *ud) {
	(void)len; (void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	TrinkWidget *w = trinket_find(&surf->tree, nid);
	if (!w) return;
	switch (type) {
	case TAG_STRING:
		trinket_set_str(w, pkey, val ? (const char *)val : "");
		break;
	case TAG_INT:
		if (val && len >= 8) trinket_set_int(w, pkey, *(const int64_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= 8) trinket_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val) trinket_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	}
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t btype, const char *var, void *ud) {
	(void)session_id; (void)sid; (void)btype; (void)ud;
	/* Bindings register in the face lib. The default() value is on the
	 * wire but dropped by face_tree's parse — see facade/doc/var.md. */
	log_info("trinket: on_bind node=%u pkey=%d var='%s'", nid, pkey, var ? var : "");
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	surf->tree_ready = 1;
	log_info("trinket: surface %u tree done", sid);

	/* Only an in-flight rebuild needs the var stash (H1). The first tree
	 * must NOT mark_unbuilt: built=1 by default, and the initial build
	 * path never runs do_rebuild's mark_built — stash would never flush
	 * and every on_var would vanish. */
	if (surf->rebuilding) {
		facade_face_surface_mark_unbuilt(g_face, session_id, sid);
	}
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	log_info("trinket: on_close sid=%u surf=%p windows=%d",
	         sid, (void *)surf, surf ? surf->window_count : -1);
	if (!surf) return;
	/* Broker-initiated drop. User X hides first and only destroys on
	 * CLOSE_ACK / Force Close — see trinket_user_close. */
	save_geometry(surf);
	destroy_windows(surf);
	trinket_tree_init(&surf->tree);
	surf->tree_ready = 0;
	surf->rebuilding = 1;
	log_info("trinket: surface %u ready for new tree", sid);
}

/* Hide-first (V4): user X hides the window immediately and sends CMD_CLOSE.
 * Destroy waits for CLOSE_ACK or Force Close. */
void trinket_user_close(uint16_t sid) {
	TrinkSurface *surf = find_surface((uint16_t)g_session_id, sid);
	if (!surf) return;
	log_info("trinket: user close sid=%u — hide-first, CMD_CLOSE", sid);
	save_geometry(surf);
	for (int i = 0; i < surf->window_count; i++)
		if (surf->windows[i][0])
			trinket_evalf("wm withdraw %s", surf->windows[i]);
	if (g_face)
		facade_face_close(g_face, surf->session_id, sid);
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	log_info("trinket: on_close_ack sid=%u", sid);
	if (surf) destroy_windows(surf);
	g_running = 0;
}

static void on_prompt_reopen(uint16_t session_id, uint16_t sid, uint8_t reason,
                             uint32_t remaining, const char *text, void *ud) {
	(void)reason; (void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	log_info("trinket: PROMPT_REOPEN sid=%u remaining=%u text='%s'",
	         sid, remaining, text ? text : "");

	const char *text0 = text && text[0] ? text : "Keep this window open?";
	TrinkSb sb;
	trinket_sb_init(&sb);
	trinket_sb_append(&sb, "trinket_prompt_reopen ");
	trinket_sb_append_quoted(&sb, text0);
	trinket_sb_appendf(&sb, " %u", remaining);

	const char *r = "force";
	if (trinket_eval(sb.buf) == 0)
		r = Tcl_GetStringResult(g_interp);
	trinket_sb_free(&sb);

	if (strcmp(r, "ok") == 0) {
		log_info("trinket: reopen OK sid=%u — unhide", sid);
		if (surf)
			for (int i = 0; i < surf->window_count; i++)
				if (surf->windows[i][0])
					trinket_evalf("wm deiconify %s", surf->windows[i]);
		facade_face_reopen_ok(g_face, session_id, sid);
	} else {
		log_info("trinket: force close sid=%u", sid);
		if (surf) destroy_windows(surf);
		facade_face_force_close(g_face, session_id, sid);
		g_running = 0;
	}
}

/* Phase 5: hide for reload/swap — keep the slot, do not send CMD_CLOSE. */
static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud) {
	(void)reason; (void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	log_info("trinket: HIDE_SURFACE sid=%u", sid);
	if (!surf) return;
	save_geometry(surf);
	for (int i = 0; i < surf->window_count; i++)
		if (surf->windows[i][0])
			trinket_evalf("wm withdraw %s", surf->windows[i]);
}

static void on_capture(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	uint32_t len = 0;
	uint8_t *png = surf ? trinket_capture_png(surf, &len) : NULL;
	if (!png) {
		log_warn("trinket: on_capture sid=%u failed", sid);
		facade_face_send_capture_image(g_face, session_id, sid, NULL, 0);
		return;
	}
	log_info("trinket: on_capture sid=%u %u bytes PNG", sid, len);
	facade_face_send_capture_image(g_face, session_id, sid, png, len);
	free(png);
}

/* ── on_var: live property updates ── */

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid,
                   int32_t pkey, uint8_t type, const void *val,
                   uint16_t len, void *ud) {
	(void)len; (void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	TrinkWidget *w = trinket_find(&surf->tree, nid);
	if (!w || !w->tk[0]) {
		log_warn("trinket: on_var: no widget for node %u", nid);
		return;
	}
	const char *path = w->tk;
	/* Bool bindings arrive as TAG_BOOL (default(false) / send_var_bool)
	 * as well as TAG_STRING ("true"/"false") — normalize so one handler
	 * serves both instead of dropping the bools. */
	char nbuf[16];
	const char *str = NULL;
	if (type == TAG_STRING && val) str = (const char *)val;
	else if (type == TAG_BOOL && val) {
		snprintf(nbuf, sizeof(nbuf), "%s",
		         (*(const uint8_t *)val) ? "true" : "false");
		str = nbuf;
	}
	log_info("trinket: on_var node=%u pkey=%d type=%u path='%s' val='%s'",
	         nid, pkey, type, path, str ? str : "(null)");
	if (!str) return;

	g_suppress_sig = 1;

	if (pkey == PROP_TEXT) {
		if (w->type == WIDGET_MARKDOWN) {
			TrinkSb sb;
			trinket_sb_init(&sb);
			trinket_sb_appendf(&sb, "set ::trinket_md_src(%s) ", path);
			trinket_sb_append_quoted(&sb, str);
			trinket_sb_appendf(&sb, "\ntrinket_md_render %s.rnd $::trinket_md_src(%s)",
			                   path, path);
			trinket_eval(sb.buf);
			trinket_sb_free(&sb);
		} else {
			TrinkSb sb;
			trinket_sb_init(&sb);
			switch (w->type) {
			case WIDGET_WINDOW:
			case WIDGET_DIALOG:
				trinket_sb_appendf(&sb, "wm title %s ", path);
				break;
			case WIDGET_TEXTAREA:
				trinket_sb_appendf(&sb, "%s delete 1.0 end\n%s insert 1.0 ",
				                   path, path);
				break;
			case WIDGET_STATUSBAR:
				trinket_sb_appendf(&sb, "%s configure -text ", path);
				break;
			default:
				trinket_sb_appendf(&sb, "%s configure -text ", path);
				break;
			}
			trinket_sb_append_quoted(&sb, str);
			trinket_sb_append(&sb, "\n");
			trinket_eval(sb.buf);
			trinket_sb_free(&sb);
		}
	} else if (pkey == PROP_TITLE &&
	           (w->type == WIDGET_WINDOW || w->type == WIDGET_DIALOG)) {
		TrinkSb sb;
		trinket_sb_init(&sb);
		trinket_sb_appendf(&sb, "wm title %s ", path);
		trinket_sb_append_quoted(&sb, str);
		trinket_sb_append(&sb, "\n");
		trinket_eval(sb.buf);
		trinket_sb_free(&sb);
	} else if (pkey == PROP_VALUE) {
		double v = atof(str);
		if (w->type == WIDGET_SLIDER) {
			/* Value lives on the inner scale; the label follows it. */
			trinket_evalf("%s.s set %g", path, v);
			trinket_evalf("%s.v configure -text [format %%g %g]", path, v);
		} else if (w->type == WIDGET_STEPPER) {
			trinket_evalf("%s set %g", path, v);
		} else {
			trinket_evalf("%s configure -value %g", path, v);
		}
	} else if (pkey == PROP_CHECKED) {
		/* Variable name must match w_checkbox: surface id + node id. */
		char var[TRINKET_MAX_PATH];
		snprintf(var, sizeof var, "trinket_ck_%u_%u",
		         (unsigned)sid, (unsigned)nid);
		trinket_evalf("set %s %d", var, strcmp(str, "true") == 0 ? 1 : 0);
	} else if (pkey == PROP_MUTED) {
		/* Style, not content — store it so a rebuild keeps the dim. */
		int muted = strcmp(str, "true") == 0;
		trinket_set_bool(w, PROP_MUTED, muted);
		TrinkSb sb;
		trinket_sb_init(&sb);
		trinket_emit_muted(w, path, muted, &sb);
		trinket_eval(sb.buf);
		trinket_sb_free(&sb);
	} else if (pkey == PROP_URI && w->type == WIDGET_IMAGE) {
		char photo[64];
		snprintf(photo, sizeof photo, "ip%u_%u", (unsigned)sid, (unsigned)nid);
		TrinkSb sb;
		trinket_sb_init(&sb);
		trinket_sb_appendf(&sb, "catch {image delete %s}\n", photo);
		if (str[0]) {
			trinket_sb_appendf(&sb, "image create photo %s -file ", photo);
			trinket_sb_append_quoted(&sb, str);
			trinket_sb_appendf(&sb, "\n%s configure -image %s", path, photo);
		} else {
			trinket_sb_appendf(&sb, "%s configure -image {}", path);
		}
		trinket_sb_append(&sb, "\n");
		trinket_eval(sb.buf);
		trinket_sb_free(&sb);
	} else if (pkey == PROP_OPTIONS && w->type == WIDGET_COMBOBOX) {
		/* ttk fires <<ComboboxSelected>> only on user picks — no echo. */
		TrinkSb sb;
		trinket_sb_init(&sb);
		trinket_sb_appendf(&sb, "%s configure -values [list", path);
		const char *p = str;
		while (*p) {
			const char *comma = strchr(p, ',');
			size_t n = comma ? (size_t)(comma - p) : strlen(p);
			char item[TRINKET_MAX_STR];
			if (n >= sizeof item) n = sizeof item - 1;
			memcpy(item, p, n);
			item[n] = '\0';
			char *t = item;
			while (*t == ' ') t++;
			trinket_sb_append(&sb, " ");
			trinket_sb_append_quoted(&sb, t);
			if (!comma) break;
			p = comma + 1;
		}
		trinket_sb_append(&sb, "]\n");
		trinket_eval(sb.buf);
		trinket_sb_free(&sb);
	} else if (pkey == PROP_SELECTED) {
		int idx = atoi(str);
		if (w->type == WIDGET_COMBOBOX) {
			trinket_evalf("%s current %d", path, idx);
		} else if (w->type == WIDGET_NOTEBOOK) {
			trinket_evalf("catch {%s select [lindex [%s tabs] %d]}", path, path, idx);
		}
	}

	g_suppress_sig = 0;
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name,
                      uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)session_id; (void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("trinket: app signal '%s'", name);
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect,
                      const char *content, uint32_t len, void *ud) {
	(void)ud;
	TrinkSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	if (surf->window_count > 0) {
		trinket_stylesheet_apply(surf, dialect, content, len);
	} else {
		surf->pending_dialect = dialect;
		free(surf->pending_style);
		surf->pending_style = malloc(len + 1);
		if (surf->pending_style) {
			memcpy(surf->pending_style, content, len);
			surf->pending_style[len] = '\0';
			surf->pending_style_len = len;
		}
	}
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	if (level >= 0 && level <= 3)
		fprintf(stderr, "[trinket %s] %s\n", lvl[level], msg);
}

/* ── zoom (styles live in style.c) ── */

void trinket_zoom_apply(void) {
	/* Tk option DB is global — zoom is process-wide. Documented limit. */
}

void trinket_zoom_step(TrinkSurface *surf, int dir) {
	if (!surf) return;
	surf->zoom += dir * 0.1f;
	if (surf->zoom < 0.5f) surf->zoom = 0.5f;
	if (surf->zoom > 3.0f) surf->zoom = 3.0f;
	log_info("trinket: zoom surface %u -> %.2f", surf->id, surf->zoom);
	trinket_zoom_apply();
}

/* ── entry ── */

static void sighandler(int sig) { (void)sig; g_running = 0; }

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--facaded-socket") && i + 1 < argc)
			uri = argv[++i];
		else if (!strcmp(argv[i], "--session-id") && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (!uri)
			uri = argv[i];
		else if (!session_id)
			session_id = (uint32_t)atoi(argv[i]);
	}

	if (!uri || !session_id) {
		fprintf(stderr, "usage: trinket --facaded-socket <uri> --session-id <id>\n");
		return 1;
	}

	log_init(NULL);
	log_set_session(session_id);
	log_info("trinket starting: uri=%s session=%u", uri, session_id);
	trinket_style_init(argv[0]);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);
	signal(SIGPIPE, SIG_IGN);

	g_session_id = session_id;

	/* Tcl/Tk boot. Tcl_FindExecutable must precede interp creation.
	 * Tcl_Init loads init.tcl, which defines tcl_findLibrary — Tk_Init's
	 * tk.tcl calls it, so Tcl_Init must run first (classic embed trap). */
	Tcl_FindExecutable(argv[0]);
	g_interp = Tcl_CreateInterp();
	if (!g_interp) {
		log_error("trinket: Tcl_CreateInterp failed");
		return 1;
	}
	if (Tcl_Init(g_interp) != TCL_OK) {
		log_error("trinket: Tcl_Init failed: %s", Tcl_GetStringResult(g_interp));
		return 1;
	}
	if (Tk_Init(g_interp) != TCL_OK) {
		log_error("trinket: Tk_Init failed: %s", Tcl_GetStringResult(g_interp));
		return 1;
	}
	/* Tk_Init maps a default `.` toplevel — that shows up as a second,
	 * empty window. Withdraw it; all real UI lives under our own toplevels
	 * (.tw... / .td...). */
	if (trinket_eval("wm withdraw .") != 0) {
		log_error("trinket: cannot withdraw Tk root: %s",
		          Tcl_GetStringResult(g_interp));
		return 1;
	}
	trinket_script_init();
	log_info("trinket: Tcl/Tk ready");

	g_face = facade_face_connect(uri, session_id);
	if (!g_face) {
		log_error("trinket: failed to connect to %s", uri);
		return 1;
	}
	log_info("trinket: connected to facaded");

	facade_face_on_widget(g_face, on_widget, NULL);
	facade_face_on_prop(g_face, on_prop, NULL);
	facade_face_on_bind(g_face, on_bind, NULL);
	facade_face_on_done(g_face, on_done, NULL);
	facade_face_on_var(g_face, on_var, NULL);
	facade_face_on_signal(g_face, on_signal, NULL);
	facade_face_on_config(g_face, on_config, NULL);
	facade_face_on_close(g_face, on_close, NULL);
	facade_face_on_close_ack(g_face, on_close_ack, NULL);
	facade_face_on_prompt_reopen(g_face, on_prompt_reopen, NULL);
	facade_face_on_hide(g_face, on_hide, NULL);
	facade_face_on_capture(g_face, on_capture, NULL);
	facade_face_set_log(g_face, on_log, NULL);
	/* FACADE_KV first — that is the dialect style.c paints from.
	 * CSS is accepted-but-ignored so the broker does not fall back
	 * to a surprise kv dump behind our back. */
	{
		uint8_t dialects[] = { STYLE_DIALECT_FACADE_KV, STYLE_DIALECT_CSS };
		facade_face_set_style_dialects(g_face, dialects, 2);
	}

	/* App-channel URI composed by the face lib under $FACADE_HOME/sock/ */
	log_info("trinket: sending FACE_HELLO stem=trinket session=%u", session_id);
	facade_face_hello(g_face, "trinket");

	log_info("trinket: waiting for tree...");
	int got_tree = facade_face_wait_for_tree(g_face, 2000);
	if (got_tree <= 0) {
		log_error("trinket: no tree received");
		facade_face_disconnect(g_face);
		return 1;
	}

	/* Initial build of every surface whose tree is ready. */
	for (int i = 0; i < surface_count; i++) {
		TrinkSurface *surf = &surfaces[i];
		if (!surf->tree_ready) continue;
		log_info("trinket: building surface %u...", surf->id);
		TrinkCtx ctx = {
			.face = g_face, .session_id = surf->session_id,
			.surface_id = surf->id, .surface = surf
		};
		widget_build_tree(&ctx);
		if (!surf->windows[0][0]) {
			log_error("trinket: surface %u: failed to build window", surf->id);
			continue;
		}
		if (surf->pending_style && surf->pending_style_len > 0) {
			trinket_stylesheet_apply(surf, surf->pending_dialect,
			                        surf->pending_style,
			                        surf->pending_style_len);
			free(surf->pending_style);
			surf->pending_style = NULL;
			surf->pending_style_len = 0;
		}
		log_info("trinket: sending FACE_READY for s%u/%u",
		         surf->session_id, surf->id);
		facade_face_surface_mark_built(g_face, surf->session_id, surf->id);
		facade_face_ready(g_face, surf->session_id, surf->id);
		surf->rebuilding = 0;
	}

	while (g_running) {
		/* Rebuilds are queued by on_done and run here — never inside a
		 * drain callback (C2 re-entrancy rule). */
		for (int i = 0; i < surface_count; i++)
			if (surfaces[i].rebuilding && surfaces[i].tree_ready)
				do_rebuild(&surfaces[i]);

		facade_face_poll(g_face, 10);
		int rc = facade_face_drain(g_face);
		if (rc < 0) {
			log_warn("trinket: face drain error %d, exiting", rc);
			break;
		}
		last_activity = (rc > 0) ? 0 : last_activity + 1;

		while (Tcl_DoOneEvent(TCL_ALL_EVENTS | TCL_DONT_WAIT)) {}

		/* Orphan guard: no IPC and no windows for 60s → exit. */
		if (last_activity > 6000) {
			int total = 0;
			for (int i = 0; i < surface_count; i++)
				total += surfaces[i].window_count;
			if (total == 0) {
				log_warn("trinket: orphaned (idle=%d), exiting", last_activity);
				break;
			}
		}
	}

	facade_face_disconnect(g_face);
	log_info("trinket: exiting");
	log_close();
	return 0;
}
