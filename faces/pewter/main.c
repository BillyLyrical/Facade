/* main.c — pewter: entry, face callbacks, newt form loop, tab strip
 *
 * Extra surfaces are tabs (not windows). newtFormRun is the only loop;
 * facade IPC arrives via newtFormWatchFd. Rebuilds run between form
 * runs (trinket's idle rule, without GLib).
 *
 * Security: never spawn a terminal. No TTY on stdin → refuse to start.
 */

#define _DEFAULT_SOURCE
#define FACADE_LOG_FILE
#include "pewter.h"
#include "widget.h"
#include "style.h"
#include "capture.h"
#include <facade/log.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <termios.h>
#include <sys/ioctl.h>

/* ── surfaces + tabs ── */

static PewSurface g_surfaces[PEW_MAX_SURFACES];
static int g_surface_count;
static int g_active; /* index into g_surfaces — the visible tab */
static int g_running = 1;
static int g_need_form_rebuild;
static int g_rebuild_pending;

static void request_form_rebuild(void)
{
	g_need_form_rebuild = 1;
}

static void add_hotkeys(newtComponent form);

#define PEW_ACTIVE (&g_surfaces[g_active])

facade_face_conn_t *g_face;
uint32_t g_session_id;
int g_suppress_sig;

static PewSurface *find_surface(uint16_t session_id, uint16_t sid)
{
	for (int i = 0; i < g_surface_count; i++)
		if (g_surfaces[i].session_id == session_id && g_surfaces[i].id == sid)
			return &g_surfaces[i];
	return NULL;
}

static PewSurface *create_surface(uint16_t session_id, uint16_t sid)
{
	if (g_surface_count >= PEW_MAX_SURFACES)
		return NULL;
	PewSurface *s = &g_surfaces[g_surface_count++];
	memset(s, 0, sizeof *s);
	pew_tree_init(&s->tree);
	s->session_id = session_id;
	s->id = sid;
	s->face = g_face;
	snprintf(s->title, sizeof s->title, "surface %u", sid);
	/* First surface is the default tab; extras become additional tabs. */
	return s;
}

static int surface_index(PewSurface *s)
{
	if (!s) return -1;
	for (int i = 0; i < g_surface_count; i++)
		if (&g_surfaces[i] == s)
			return i;
	return -1;
}

/* ── tab strip + help line ── */

static void draw_chrome(void)
{
	int cols = 80, rows = 24;
	struct winsize ws;
	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col) {
		cols = ws.ws_col;
		rows = ws.ws_row;
	}

	/* Clear tab row. */
	char blank[256];
	int n = cols < (int)sizeof blank - 1 ? cols : (int)sizeof blank - 1;
	memset(blank, ' ', n);
	blank[n] = '\0';
	newtDrawRootText(0, 0, blank);

	if (g_surface_count > 1) {
		char tabs[256];
		size_t pos = 0;
		for (int i = 0; i < g_surface_count && pos + 32 < sizeof tabs; i++) {
			pos += (size_t)snprintf(tabs + pos, sizeof tabs - pos, "%s%d:%s ",
			                        i == g_active ? ">" : " ",
			                        i + 1,
			                        g_surfaces[i].title[0] ? g_surfaces[i].title
			                                             : "?");
		}
		newtDrawRootText(0, 0, tabs);
	}

	newtDrawRootText(0, rows - 1,
	                 " Enter/Space=activate · [ ] tab · F1-F8 · ^Q quit ");
	newtRefresh();
}

/* ── rebuild / draw ── */

static void do_rebuild(PewSurface *surf)
{
	if (!surf->tree_ready || !surf->rebuilding)
		return;
	log_info("pewter: rebuild surface %u", surf->id);
	widget_teardown(surf);
	surf->rebuilding = 0;
	g_need_form_rebuild = 1;
	/* FACE_READY after the form is rebuilt — see run_form. */
}

static newtComponent make_form_for_active(void)
{
	newtComponent form = newtForm(NULL, NULL, 0);
	add_hotkeys(form);
	PewSurface *surf = g_surface_count ? PEW_ACTIVE : NULL;
	if (!surf || !surf->tree_ready)
		return form;

	PewCtx ctx = {
		.face = g_face,
		.session_id = surf->session_id,
		.surface_id = surf->id,
		.surface = surf,
	};
	widget_teardown(surf);
	widget_build_tree(&ctx, form);
	return form;
}

/* ── face callbacks ── */

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype,
                      uint32_t nid, uint8_t child_count,
                      const uint32_t *child_ids, void *ud)
{
	(void)ud;
	PewSurface *surf = find_surface(session_id, sid);
	if (!surf) surf = create_surface(session_id, sid);
	if (!surf) return;
	PewWidget *w = pew_add(&surf->tree, nid, wtype);
	if (surf->tree.count == 1)
		surf->tree.root_id = nid;
	if (w && child_ids && child_count > 0) {
		int n = child_count < PEW_MAX_CHILDREN ? child_count
		                                       : PEW_MAX_CHILDREN;
		memcpy(w->children, child_ids, n * sizeof(uint32_t));
		w->child_count = n;
	}
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t type, const void *val,
                    uint16_t len, void *ud)
{
	(void)len; (void)ud;
	PewSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	PewWidget *w = pew_find(&surf->tree, nid);
	if (!w) return;
	switch (type) {
	case TAG_STRING:
		pew_set_str_n(w, pkey, val, len);
		break;
	case TAG_INT:
		if (val && len >= 8) pew_set_int(w, pkey, *(const int64_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= 8)
			pew_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val) pew_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	}
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t btype, const char *var, void *ud)
{
	(void)ud;
	PewSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	PewWidget *w = pew_find(&surf->tree, nid);
	if (!w) return;
	pew_add_bind(w, pkey, btype, var ? var : "");
	log_info("pewter: bind s%u/%u node=%u pkey=%d var='%s'",
	         session_id, sid, nid, pkey, var ? var : "");
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	PewSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	surf->tree_ready = 1;
	log_info("pewter: surface %u tree done (%d widgets)", sid, surf->tree.count);

	/* First tree and rebuilds both need a form pass to place widgets. */
	g_need_form_rebuild = 1;
	surf->need_ready = 1;

	/* H1: only in-flight rebuilds stash vars (trinket lesson). */
	if (surf->rebuilding)
		facade_face_surface_mark_unbuilt(g_face, session_id, sid);
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	PewSurface *surf = find_surface(session_id, sid);
	log_info("pewter: on_close s%u/%u", session_id, sid);
	if (!surf) return;
	widget_teardown(surf);
	pew_tree_init(&surf->tree);
	surf->tree_ready = 0;
	surf->rebuilding = 1;
	surf->title[0] = '\0';
	g_need_form_rebuild = 1;
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid,
                   int32_t pkey, uint8_t type, const void *val,
                   uint16_t len, void *ud)
{
	(void)nid; (void)pkey; (void)ud;
	PewSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	/* Face lib maps (node,prop) bind; we key by var name from on_bind.
	 * The wire's on_var carries the bound prop — find via node. */
	PewWidget *w = pew_find(&surf->tree, nid);
	if (!w) {
		log_info("pewter: on_var missing node %u", nid);
		return;
	}
	{
		/* val may not be NUL-terminated (wire strings). Store full
		 * payload; log only a prefix so a 3KB body cannot overflow. */
		char peek[64];
		const char *sval = "";
		if (val && (type == TAG_STRING || type == 1)) {
			int n = len < (int)sizeof(peek) - 1 ? (int)len : (int)sizeof(peek) - 1;
			memcpy(peek, val, n);
			peek[n] = '\0';
			sval = peek;
		}
		log_info("pewter: on_var s%u/%u node=%u pkey=%d type=%u len=%u val='%s%s'",
		         session_id, sid, nid, pkey, type, len, sval,
		         len >= sizeof(peek) ? "…" : "");
		switch (type) {
		case TAG_STRING:
			pew_set_str_n(w, pkey, val, len);
			break;
		case TAG_INT:
			/* Defaults pass int32_t with len=8 (face_apply_initial_values). */
			if (val && len >= 4) pew_set_int(w, pkey, *(const int32_t *)val);
			break;
		case TAG_BOOL:
			if (val) pew_set_bool(w, pkey, *(const uint8_t *)val);
			break;
		case TAG_FLOAT:
			if (val && len >= 8)
				pew_set_int(w, pkey, (int64_t)*(const double *)val);
			break;
		default:
			if (val && len > 0)
				pew_set_str_n(w, pkey, val, len);
			break;
		}
		if (surface_index(surf) == g_active)
			widget_refresh(w);
	}
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name,
                      uint8_t type, const void *val, uint16_t len, void *ud)
{
	(void)session_id; (void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("pewter: signal '%s'", name ? name : "");
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	log_info("pewter: close_ack s%u/%u", session_id, sid);
	PewSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	surf->tree_ready = 0;
	surf->rebuilding = 1;
	g_need_form_rebuild = 1;
}

static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud)
{
	(void)session_id; (void)sid; (void)reason; (void)ud;
	log_info("pewter: hide s%u/%u reason=%u", session_id, sid, reason);
}

/* Stylesheet arrives via on_config. pewter's dialect is CSS-like colour
 * rules (style.c); FACADE_KV is root colours only. Re-apply on hot reload. */
static PewStyle g_style;
static int g_style_ready;

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect,
                      const char *content, uint32_t len, void *ud)
{
	(void)session_id; (void)sid; (void)ud;
	log_info("pewter: style dialect=%u len=%u", dialect, len);
	if (dialect == STYLE_DIALECT_CSS) {
		pew_style_parse(&g_style, content, len);
		pew_style_apply(&g_style);
		g_style_ready = 1;
	} else if (dialect == STYLE_DIALECT_FACADE_KV) {
		pew_style_apply_kv(content, len);
		g_style_ready = 1;
	} else {
		log_info("pewter: ignoring style dialect %u", dialect);
	}
	/* Coloursets are process-wide; next form draw picks them up. */
	g_need_form_rebuild = 1;
}

/* ── keys ── */

static void switch_tab(int idx)
{
	if (g_surface_count == 0) return;
	if (idx < 0) idx = 0;
	if (idx >= g_surface_count) idx = g_surface_count - 1;
	if (idx == g_active) return;
	g_active = idx;
	g_need_form_rebuild = 1;
	log_info("pewter: tab → %d (%s)", idx + 1, g_surfaces[idx].title);
}

static void request_exit(void)
{
	log_info("pewter: exit requested");
	if (g_surface_count > 0)
		pew_signal_str(PEW_ACTIVE, "exit", NULL);
	g_running = 0;
}

static void sighandler(int sig)
{
	(void)sig;
	g_running = 0;
}

static void handle_hotkey(int key)
{
	log_info("pewter: hotkey 0x%x", key);
	if (key == 17 /* ^Q */ || key == NEWT_KEY_ESCAPE ||
	    key == 'q' || key == 'Q') {
		request_exit();
		return;
	}
	if (key == '[' ) {
		switch_tab(g_active - 1);
		return;
	}
	if (key == ']' ) {
		switch_tab(g_active + 1);
		return;
	}
	if (key >= NEWT_KEY_F1 && key <= NEWT_KEY_F8) {
		switch_tab(key - NEWT_KEY_F1);
		return;
	}
}

/* newt swallows keys inside formRun — register exits as hotkeys. */
static void add_hotkeys(newtComponent form)
{
	newtFormAddHotKey(form, 17);            /* ^Q */
	newtFormAddHotKey(form, NEWT_KEY_ESCAPE);
	newtFormAddHotKey(form, 'q');
	newtFormAddHotKey(form, 'Q');
	newtFormAddHotKey(form, '[');
	newtFormAddHotKey(form, ']');
	for (int i = 0; i < 8; i++)
		newtFormAddHotKey(form, NEWT_KEY_F1 + i);
}

/* ── main ── */

int main(int argc, char **argv)
{
	const char *uri = NULL;
	uint32_t session_id = 0;

	/* Broker/squiz spawn: --facaded-socket <uri> --session-id <id>.
	 * Also accept positionals (uri sid) for hand runs. */
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)strtoul(argv[++i], NULL, 10);
		else if (!uri)
			uri = argv[i];
		else if (!session_id)
			session_id = (uint32_t)strtoul(argv[i], NULL, 10);
	}
	if (!uri || !session_id) {
		fprintf(stderr,
		        "usage: pewter --facaded-socket <uri> --session-id <id>\n");
		return 2;
	}

	/* Refuse to invent a terminal. Broker-spawned faces often have no
	 * TTY; opening one here would be a security hole (surprise window,
	 * shell surface). Terminal-only — see faces/pewter/plan.md. */
	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		fprintf(stderr,
		        "pewter: need an attached TTY on stdin/stdout\n"
		        "pewter: refusing to spawn a terminal (security)\n");
		return 1;
	}

	g_session_id = session_id;

	const char *home = getenv("HOME");
	char logpath[256];
	snprintf(logpath, sizeof logpath, "%s/dev/tmp/pewter-%u.log",
	         home ? home : "/tmp", (unsigned)g_session_id);
	log_init(logpath);
	log_set_session(g_session_id);
	log_info("pewter starting: uri=%s session=%u", uri, (unsigned)g_session_id);

	signal(SIGPIPE, SIG_IGN);
	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	/* ^Q is XON on many ttys — the driver eats it before newt sees it.
	 * Drop software flow control so ^Q reaches the hotkey. */
	{
		struct termios t;
		if (tcgetattr(STDIN_FILENO, &t) == 0) {
			t.c_iflag &= ~(IXON | IXOFF);
			tcsetattr(STDIN_FILENO, TCSANOW, &t);
		}
	}

	newtInit();
	newtCls();

	g_face = facade_face_connect(uri, g_session_id);
	if (!g_face) {
		log_error("pewter: connect failed");
		newtFinished();
		return 1;
	}
	facade_face_on_widget(g_face, on_widget, NULL);
	facade_face_on_prop(g_face, on_prop, NULL);
	facade_face_on_bind(g_face, on_bind, NULL);
	facade_face_on_done(g_face, on_done, NULL);
	facade_face_on_close(g_face, on_close, NULL);
	facade_face_on_var(g_face, on_var, NULL);
	facade_face_on_signal(g_face, on_signal, NULL);
	facade_face_on_close_ack(g_face, on_close_ack, NULL);
	facade_face_on_hide(g_face, on_hide, NULL);
	facade_face_on_config(g_face, on_config, NULL);
	pew_capture_register(g_face);
	{
		uint8_t dialects[] = { STYLE_DIALECT_CSS, STYLE_DIALECT_FACADE_KV };
		facade_face_set_style_dialects(g_face, dialects, 2);
	}

	char listen[128];
	snprintf(listen, sizeof listen, "unix:///tmp/pewter-%u.sock",
	         (unsigned)g_session_id);
	if (facade_face_hello(g_face, listen) != 0) {
		log_error("pewter: hello failed");
		facade_face_disconnect(g_face);
		newtFinished();
		return 1;
	}

	log_info("pewter: up session=%u uri=%s", (unsigned)g_session_id, uri);

	pew_on_redraw(request_form_rebuild);

	newtComponent form = make_form_for_active();
	/* AI trap: facade_face_fd is the BROKER socket only. App vars land on
	 * app_fd (the face listen socket). newtFormWatchFd takes one fd; if
	 * that is face_fd, live on_var never wakes the loop and the screen
	 * stays on defaults. Watch app_fd; the 20ms timer covers the broker.
	 * Drain on EVERY wake (timer, fd, input) so neither path starves. */
	int face_fd = facade_face_fd(g_face);
	int app_fd = facade_face_app_fd(g_face);
	int watch_fd = (app_fd >= 0) ? app_fd : face_fd;

	struct newtExitStruct es;
	while (g_running) {
		if (g_rebuild_pending) {
			g_rebuild_pending = 0;
			for (int i = 0; i < g_surface_count; i++)
				do_rebuild(&g_surfaces[i]);
		}

		if (g_need_form_rebuild) {
			g_need_form_rebuild = 0;
			/* Flush defaults/live into the model BEFORE creating newt
			 * widgets — mark_built fires face_apply_initial_values →
			 * on_var. Building first leaves labels empty and refresh
			 * after the fact is easy to miss on a drawn form. */
			for (int i = 0; i < g_surface_count; i++) {
				PewSurface *s = &g_surfaces[i];
				if (s->need_ready && s->tree_ready) {
					s->need_ready = 0;
					facade_face_surface_mark_built(g_face, s->session_id,
					                               s->id);
					log_info("pewter: FACE_READY s%u/%u",
					         s->session_id, s->id);
					facade_face_ready(g_face, s->session_id, s->id);
				}
			}
			newtFormDestroy(form);
			form = make_form_for_active();
		}

		draw_chrome();
		newtDrawForm(form);
		newtFormSetTimer(form, 20);
		newtFormWatchFd(form, watch_fd, NEWT_FD_READ);
		newtFormRun(form, &es);

		if (!g_running)
			break;

		facade_face_drain(g_face);

		switch (es.reason) {
		case NEWT_EXIT_FDREADY:
			break;
		case NEWT_EXIT_TIMER:
			break;
		case NEWT_EXIT_COMPONENT:
			widget_set_active_surface(g_surface_count ? PEW_ACTIVE : NULL);
			widget_activate(es.u.co);
			break;
		case NEWT_EXIT_HOTKEY:
			handle_hotkey(es.u.key);
			break;
		case NEWT_EXIT_ERROR:
			log_error("pewter: newt error");
			g_running = 0;
			break;
		}
	}

	pew_signal_str(g_surface_count ? PEW_ACTIVE : NULL, "exit", NULL);
	newtFormDestroy(form);
	newtFinished();
	facade_face_disconnect(g_face);
	log_info("pewter: exit");
	return 0;
}
