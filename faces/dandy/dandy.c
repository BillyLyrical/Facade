/* dandy.c — HTML face for Facade, in-process via WebKitGTK.
 *
 * One GtkWindow + WebKitWebView per facade Window. Each WebView is its
 * own JS context — vars/signals in one window never touch another.
 * Widget trees from the broker are pushed into each page as JSON with
 * that window's node as root; user events come back as script messages.
 * There is no HTTP server and no WebSocket — the old port + xdg-open model
 * is gone. The page is served from a custom dandy:// scheme over the
 * binary's own docroot (index.html, style.css, client.js, styles/ CSS).
 *
 * JSON protocol shapes are unchanged from the WS client:
 *   C→JS  {"type":"tree","widgets":[...],"root":id}
 *         {"type":"var","id":N,"key":"text","value":"..."}
 *         {"type":"css","value":"..."}
 *         {"type":"hide"}
 *   JS→C  {"type":"signal","name":"on_click","value":"..."}
 *         {"type":"var","key":"name","value":...}
 *
 * Close lifecycle follows the veneer/flintlock table:
 *   user close request → hide window first, then CMD_CLOSE
 *   on_close           → tear the surface widgets down
 *   on_close_ack       → stop
 *   on_hide            → hide only (reload/swap)
 */
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <glib-object.h>
#include <facade/face.h>
#include <facade/log.h>
#include <facade/opcodes.h>
#include <facade/wire.h>
#include <sys/stat.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ────────────────────────────────────────────────────────────────────
 *  JSON building — values out, no hidden mutation.
 * ──────────────────────────────────────────────────────────────────── */

typedef struct {
	char   *buf;
	size_t  len;
	size_t  cap;
} json_buf_t;

static void jb_put(json_buf_t *jb, const char *s)
{
	if (!s) return;
	size_t n = strlen(s);
	if (jb->len + n + 1 > jb->cap) {
		size_t cap = jb->cap ? jb->cap * 2 : 256;
		while (cap < jb->len + n + 1) cap *= 2;
		char *nb = realloc(jb->buf, cap);
		if (!nb) return;
		jb->buf = nb;
		jb->cap = cap;
	}
	memcpy(jb->buf + jb->len, s, n + 1);
	jb->len += n;
}

static void jb_printf(json_buf_t *jb, const char *fmt, ...)
{
	char tmp[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(tmp, sizeof(tmp), fmt, ap);
	va_end(ap);
	jb_put(jb, tmp);
}

static char *json_string(const char *s)
{
	if (!s) s = "";
	size_t need = strlen(s) * 6 + 3;
	char *out = malloc(need);
	if (!out) return NULL;
	char *p = out;
	*p++ = '"';
	for (const unsigned char *u = (const unsigned char *)s; *u; u++) {
		switch (*u) {
		case '"':  *p++ = '\\'; *p++ = '"';  break;
		case '\\': *p++ = '\\'; *p++ = '\\'; break;
		case '\n': *p++ = '\\'; *p++ = 'n';  break;
		case '\r': *p++ = '\\'; *p++ = 'r';  break;
		case '\t': *p++ = '\\'; *p++ = 't';  break;
		default:
			if (*u < 0x20) p += sprintf(p, "\\u%04x", *u);
			else           *p++ = (char)*u;
		}
	}
	*p++ = '"';
	*p = 0;
	return out;
}

/* ────────────────────────────────────────────────────────────────────
 *  Opcode → protocol name
 * ──────────────────────────────────────────────────────────────────── */

static const char *widget_name(int32_t type)
{
	switch (type) {
	case WIDGET_APP:              return "App";
	case WIDGET_WINDOW:           return "Window";
	case WIDGET_VAR:              return "Var";
	case WIDGET_BOX:              return "Box";
	case WIDGET_LABEL:            return "Label";
	case WIDGET_SCROLLEDVIEWPORT: return "ScrolledViewport";
	case WIDGET_NOTEBOOK:         return "Notebook";
	case WIDGET_HSPACER:          return "HSpacer";
	case WIDGET_VSPACER:          return "VSpacer";
	case WIDGET_IMAGE:            return "Image";
	case WIDGET_SEPARATOR:        return "Separator";
	case WIDGET_LINK:             return "Link";
	case WIDGET_ENTRY:            return "Entry";
	case WIDGET_TEXTAREA:         return "TextArea";
	case WIDGET_STEPPER:          return "Stepper";
	case WIDGET_SLIDER:           return "Slider";
	case WIDGET_BUTTON:           return "Button";
	case WIDGET_CHECKBOX:         return "Checkbox";
	case WIDGET_RADIO:            return "Radio";
	case WIDGET_COMBOBOX:         return "ComboBox";
	case WIDGET_PROGRESSBAR:      return "ProgressBar";
	case WIDGET_MENUBAR:          return "MenuBar";
	case WIDGET_MENU:             return "Menu";
	case WIDGET_MENUITEM:         return "MenuItem";
	case WIDGET_TOOLBAR:          return "Toolbar";
	case WIDGET_TOOLITEM:         return "ToolItem";
	case WIDGET_STATUSBAR:        return "StatusBar";
	case WIDGET_GRID:             return "Grid";
	case WIDGET_FILEPICKER:       return "FilePicker";
	case WIDGET_DIALOG:           return "Dialog";
	case WIDGET_EMOJI:            return "Emoji";
	case WIDGET_TITLE:            return "Title";
	case WIDGET_EXPANDER:         return "Expander";
	case WIDGET_MARKDOWN:         return "Markdown";
	default:                      return "Label";
	}
}

static const char *prop_name(int32_t key)
{
	switch (key) {
	case PROP_NAME:           return "name";
	case PROP_TEXT:           return "text";
	case PROP_ALT_TEXT:       return "alt_text";
	case PROP_TITLE:          return "title";
	case PROP_TYPE:           return "type";
	case PROP_WIDTH:          return "width";
	case PROP_HEIGHT:         return "height";
	case PROP_RESIZABLE:      return "resizable";
	case PROP_BIND:           return "bind";
	case PROP_DEFAULT:        return "default";
	case PROP_ORIENTATION:    return "orientation";
	case PROP_ALIGN:          return "align";
	case PROP_HINT:           return "hint";
	case PROP_WRAP:           return "wrap";
	case PROP_TOOLTIP:        return "tooltip";
	case PROP_ONCLICK:        return "onclick";
	case PROP_PLACEHOLDER:    return "placeholder";
	case PROP_PASSWORD:       return "password";
	case PROP_NUMERIC:        return "numeric";
	case PROP_ONCHANGE:       return "onchange";
	case PROP_TARGET_URL:     return "target_url";
	case PROP_CHECKED:        return "checked";
	case PROP_MIN:            return "min";
	case PROP_VALUE:          return "value";
	case PROP_MAX:            return "max";
	case PROP_OPTIONS:        return "options";
	case PROP_ROW_SPACING:    return "row_spacing";
	case PROP_COL_SPACING:    return "col_spacing";
	case PROP_STEP:           return "step";
	case PROP_ICON:           return "icon";
	case PROP_DATASOURCE:     return "datasource";
	case PROP_ROW:            return "row";
	case PROP_COL:            return "col";
	case PROP_ROWSPAN:        return "rowspan";
	case PROP_COLSPAN:        return "colspan";
	case PROP_SIGNAL:         return "signal";
	case PROP_URI:            return "uri";
	case PROP_SCALING:        return "scaling";
	case PROP_MODE:           return "mode";
	case PROP_H_SCROLL:       return "h_scroll";
	case PROP_FILTER:         return "filter";
	case PROP_SEND_MODE:      return "send_mode";
	case PROP_BOLD:           return "bold";
	case PROP_ITALIC:         return "italic";
	case PROP_STRIKETHROUGH:  return "strikethrough";
	case PROP_MUTED:          return "muted";
	case PROP_HEFT:           return "heft";
	case PROP_ROWS:           return "rows";
	case PROP_EDITABLE:       return "editable";
	case PROP_CHAR:           return "char";
	case PROP_SIZE:           return "size";
	case PROP_COLOUR:         return "colour";
	case PROP_UNDERLINE:      return "underline";
	case PROP_HIGHLIGHT:      return "highlight";
	case PROP_FONT:           return "font";
	case PROP_STYLE:          return "style";
	case PROP_BG_COLOUR:      return "bg_colour";
	case PROP_EFFECT:         return "effect";
	case PROP_SPEED:          return "speed";
	case PROP_EXPANDED:       return "expanded";
	default:                  return NULL;
	}
}

/* ────────────────────────────────────────────────────────────────────
 *  Tree staging — nodes collected in face-callback order (pre-order).
 * ──────────────────────────────────────────────────────────────────── */

#define MAX_NODES    512
#define MAX_CHILDREN 64
#define MAX_SURFACES 8

typedef struct {
	int32_t     type;
	uint32_t    id;
	uint32_t    children[MAX_CHILDREN];
	uint8_t     child_count;
	json_buf_t  props;
	int         has_props;
} wnode_t;

/* Topology A: one surface per facade Window. Each surface owns its own
 * GtkWindow + WebView + JS context — vars in one never touch another. */
typedef struct {
	uint16_t       session_id;
	uint16_t       surface_id;
	int            in_use;
	wnode_t        nodes[MAX_NODES];
	uint32_t       node_count;
	uint32_t       root_id;
	GtkWidget     *win;
	WebKitWebView *webview;
	char          *win_title;
	int            win_width, win_height;
	double         zoom;
	int            page_ready;
	int            ready_sent;
	int            closing;
	int            close_ticks;
	struct { uint32_t nid; char key[32]; char *json; } vars[64];
	int            var_count;
	int            tree_done;
	char          *last_tree; /* replay after page load */
} DandySurface;

static DandySurface g_surfaces[MAX_SURFACES];

static void cancel_scheduled_quit(void);

static DandySurface *find_surface(uint16_t session_id, uint16_t sid)
{
	for (int i = 0; i < MAX_SURFACES; i++)
		if (g_surfaces[i].in_use &&
		    g_surfaces[i].session_id == session_id &&
		    g_surfaces[i].surface_id == sid)
			return &g_surfaces[i];
	return NULL;
}

static DandySurface *create_surface(uint16_t session_id, uint16_t sid)
{
	DandySurface *s = find_surface(session_id, sid);
	if (s) return s;
	cancel_scheduled_quit();
	for (int i = 0; i < MAX_SURFACES; i++) {
		if (g_surfaces[i].in_use) continue;
		s = &g_surfaces[i];
		memset(s, 0, sizeof(*s));
		s->in_use = 1;
		s->session_id = session_id;
		s->surface_id = sid;
		s->zoom = 1.0;
		log_info("dandy: create surface s%u/%u", session_id, sid);
		return s;
	}
	log_error("dandy: surface table full (s%u/%u)", session_id, sid);
	return NULL;
}

static void surface_destroy(DandySurface *s)
{
	if (!s || !s->in_use) return;
	log_info("dandy: destroy surface s%u/%u", s->session_id, s->surface_id);
	if (s->win) gtk_widget_destroy(s->win);
	s->win = NULL;
	s->webview = NULL;
	for (uint32_t i = 0; i < s->node_count; i++)
		free(s->nodes[i].props.buf);
	s->node_count = 0;
	for (int i = 0; i < s->var_count; i++)
		free(s->vars[i].json);
	s->var_count = 0;
	free(s->win_title);
	s->win_title = NULL;
	free(s->last_tree);
	s->last_tree = NULL;
	s->in_use = 0;
}

static int surface_count(void)
{
	int n = 0;
	for (int i = 0; i < MAX_SURFACES; i++)
		if (g_surfaces[i].in_use) n++;
	return n;
}

/* Exit when idle. Deferred because face reload (e.g. countdown view toggle)
 * closes the old surface before the new surfaces arrive — quitting instantly
 * kills dandy mid-handover and squiz restarts it. */
static guint g_quit_timer = 0;

static gboolean quit_if_idle(gpointer ud)
{
	(void)ud;
	g_quit_timer = 0;
	if (surface_count() == 0) {
		log_info("dandy: no surfaces left, exiting");
		gtk_main_quit();
	}
	return G_SOURCE_REMOVE;
}

static void schedule_quit_if_idle(void)
{
	if (surface_count() > 0 || g_quit_timer) return;
	log_info("dandy: no surfaces left, exiting soon unless new surfaces arrive");
	g_quit_timer = g_timeout_add(1000, quit_if_idle, NULL);
}

static void cancel_scheduled_quit(void)
{
	if (g_quit_timer) {
		g_source_remove(g_quit_timer);
		g_quit_timer = 0;
	}
}

static void tree_reset(DandySurface *s)
{
	for (uint32_t i = 0; i < s->node_count; i++) {
		free(s->nodes[i].props.buf);
		memset(&s->nodes[i], 0, sizeof(s->nodes[i]));
	}
	s->node_count = 0;
	s->root_id = 0;
}

static wnode_t *tree_find(DandySurface *s, uint32_t id)
{
	for (uint32_t i = 0; i < s->node_count; i++)
		if (s->nodes[i].id == id) return &s->nodes[i];
	return NULL;
}

/* Pull "key":"value" out of a staged props JSON object. */
static char *props_get_string(const char *json, const char *key)
{
	if (!json || !key) return NULL;
	char pat[80];
	snprintf(pat, sizeof(pat), "\"%s\":\"", key);
	const char *p = strstr(json, pat);
	if (!p) return NULL;
	p += strlen(pat);
	const char *e = p;
	while (*e && *e != '"') {
		if (*e == '\\' && e[1]) e += 2;
		else e++;
	}
	return strndup(p, (size_t)(e - p));
}

/* onchange slot of the first FilePicker in the tree (wire signal name). */
static const char *filepicker_onchange(DandySurface *s)
{
	static char sig[64];
	if (sig[0]) return sig;
	for (uint32_t i = 0; i < s->node_count; i++) {
		if (s->nodes[i].type != WIDGET_FILEPICKER) continue;
		if (!s->nodes[i].props.buf) continue;
		char *v = props_get_string(s->nodes[i].props.buf, "onchange");
		if (!v) v = props_get_string(s->nodes[i].props.buf, "signal");
		if (v) {
			snprintf(sig, sizeof(sig), "%s", v);
			free(v);
			return sig;
		}
	}
	snprintf(sig, sizeof(sig), "onchange");
	return sig;
}

/* Serialize a surface tree. Each page mounts root_id (the App node). */
static char *tree_to_json(DandySurface *s)
{
	json_buf_t out = {0};
	jb_put(&out, "{\"type\":\"tree\",\"widgets\":[");
	for (uint32_t i = 0; i < s->node_count; i++) {
		wnode_t *n = &s->nodes[i];
		if (i) jb_put(&out, ",");
		char *tn = json_string(widget_name(n->type));
		jb_printf(&out, "{\"id\":%u,\"type\":%s", n->id, tn);
		free(tn);
		if (n->has_props) {
			jb_put(&out, ",\"props\":{");
			jb_put(&out, n->props.buf ? n->props.buf : "");
			jb_put(&out, "}");
		}
		jb_put(&out, ",\"children\":[");
		for (uint8_t c = 0; c < n->child_count; c++) {
			if (c) jb_put(&out, ",");
			jb_printf(&out, "%u", n->children[c]);
		}
		jb_put(&out, "]}");
	}
	jb_printf(&out, "],\"root\":%u}", s->root_id);
	return out.buf ? out.buf : strdup("{\"type\":\"tree\",\"widgets\":[],\"root\":0}");
}

/* Append one prop as "key":value (caller supplies the comma). */
static void props_put(wnode_t *n, int32_t key, uint8_t type,
                      const void *val, uint16_t val_len)
{
	const char *kn = prop_name(key);
	if (!kn) return;

	if (n->has_props) jb_put(&n->props, ",");
	n->has_props = 1;

	char *k = json_string(kn);
	jb_printf(&n->props, "%s:", k);
	free(k);

	switch (type) {
	case TAG_BOOL:
		jb_put(&n->props, (val && *(const uint8_t *)val) ? "true" : "false");
		break;
	case TAG_INT:
		jb_printf(&n->props, "%lld",
		          (long long)(val ? *(const int64_t *)val : 0));
		break;
	case TAG_FLOAT:
		jb_printf(&n->props, "%g",
		          val ? *(const double *)val : 0.0);
		break;
	case TAG_STRING:
	default: {
		char *v = json_string(val ? (const char *)val : "");
		jb_put(&n->props, v ? v : "\"\"");
		free(v);
		break;
	}
	}
	(void)val_len;
}

/* ────────────────────────────────────────────────────────────────────
 *  App → page
 * ──────────────────────────────────────────────────────────────────── */

static facade_face_conn_t *g_face;
static WebKitWebContext  *g_ctx;
static char              *g_last_css; /* session-level, like veneer's screen CSS */
static char              *g_theme_name;
static char              *g_docroot;

/* Wired by create_surface_window, defined later. */
static gboolean on_delete(GtkWidget *w, GdkEvent *e, gpointer ud);
static gboolean on_decide_policy(WebKitWebView *v, WebKitPolicyDecision *d,
                                 WebKitPolicyDecisionType t, gpointer ud);
static gboolean on_permission(WebKitWebView *v, WebKitPermissionRequest *r,
                              gpointer ud);
static GtkWidget *on_create(WebKitWebView *v, WebKitNavigationAction *a,
                            gpointer ud);
static gboolean on_run_file_chooser(WebKitWebView *v,
                                    WebKitFileChooserRequest *r, gpointer ud);
static gboolean on_load_failed(WebKitWebView *v, WebKitLoadEvent e,
                               gchar *u, GError *err, gpointer ud);
static void on_doc_title(WebKitWebView *v, GParamSpec *ps, gpointer ud);
static void on_load_changed(WebKitWebView *v, WebKitLoadEvent e, gpointer ud);
static void on_script_message(WebKitUserContentManager *m,
                              WebKitJavascriptResult *r, gpointer ud);
static void create_surface_window(DandySurface *s);

/* User zoom (Ctrl+wheel): WebKit zoom level per surface, in-process only. */
static double zoom_step(double z, int dir)
{
	z *= (dir > 0) ? 1.1 : 1.0 / 1.1;
	if (z < 0.5) z = 0.5;
	if (z > 3.0) z = 3.0;
	return z;
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *e, gpointer ud)
{
	DandySurface *s = ud;
	(void)w;
	if (!s || !(e->state & GDK_CONTROL_MASK)) return FALSE;
	int dir = 0;
	if (e->direction == GDK_SCROLL_UP) dir = 1;
	else if (e->direction == GDK_SCROLL_DOWN) dir = -1;
	else if (e->direction == GDK_SCROLL_SMOOTH)
		dir = (e->delta_y < 0) ? 1 : (e->delta_y > 0) ? -1 : 0;
	if (dir == 0) return FALSE;
	s->zoom = zoom_step(s->zoom, dir);
	if (s->webview) webkit_web_view_set_zoom_level(s->webview, s->zoom);
	log_info("dandy: zoom %.2f s%u/%u", s->zoom, s->session_id, s->surface_id);
	return TRUE; /* consume — no page scroll */
}

static char *read_file(const char *path, size_t *out_len)
{
	int fd = open(path, O_RDONLY);
	if (fd < 0) return NULL;
	struct stat st;
	if (fstat(fd, &st) < 0) { close(fd); return NULL; }
	char *buf = malloc((size_t)st.st_size + 1);
	if (!buf) { close(fd); return NULL; }
	ssize_t n = read(fd, buf, (size_t)st.st_size);
	close(fd);
	if (n < 0) { free(buf); return NULL; }
	buf[n] = 0;
	if (out_len) *out_len = (size_t)n;
	return buf;
}

/* JSON is a valid JS expression — push it as window.__dandy_recv(...). */
static void page_push(DandySurface *s, const char *json)
{
	if (!s || !s->webview || !json) return;
	char *script = g_strdup_printf("window.__dandy_recv(%s);", json);
	webkit_web_view_evaluate_javascript(s->webview, script, -1, NULL, NULL,
	                                    NULL, NULL, NULL);
	g_free(script);
}

/* Vars that arrived before the page defined __dandy_recv would vanish.
 * Keep last-value-per-(id,key) and replay after load. */
/* Per-surface var cache — node ids restart each tree and can collide
 * across surfaces, so (nid,key) is only unique within one surface. */
#define DANDY_VAR_CACHE 64

static void vars_clear(DandySurface *s)
{
	for (int i = 0; i < s->var_count; i++)
		free(s->vars[i].json);
	s->var_count = 0;
}

static void vars_store(DandySurface *s, uint32_t nid, const char *key,
                       const char *json)
{
	for (int i = 0; i < s->var_count; i++) {
		if (s->vars[i].nid == nid && strcmp(s->vars[i].key, key) == 0) {
			free(s->vars[i].json);
			s->vars[i].json = strdup(json);
			return;
		}
	}
	if (s->var_count >= DANDY_VAR_CACHE) return;
	s->vars[s->var_count].nid = nid;
	snprintf(s->vars[s->var_count].key, sizeof(s->vars[s->var_count].key),
	         "%s", key);
	s->vars[s->var_count].json = strdup(json);
	s->var_count++;
}

static void replay_to_page(DandySurface *s)
{
	if (!s || !s->page_ready) return;
	if (g_last_css) {
		char *esc = json_string(g_last_css);
		char *doc = g_strdup_printf("{\"type\":\"css\",\"value\":%s}", esc);
		page_push(s, doc);
		g_free(esc);
		g_free(doc);
	}
	if (s->last_tree) page_push(s, s->last_tree);
	for (int i = 0; i < s->var_count; i++)
		page_push(s, s->vars[i].json);
}

static void apply_window_chrome(DandySurface *s)
{
	if (!s || !s->win) return;
	if (s->win_title && s->win_title[0])
		gtk_window_set_title(GTK_WINDOW(s->win), s->win_title);
	if (s->win_width > 0 && s->win_height > 0) {
		gtk_window_set_default_size(GTK_WINDOW(s->win),
		                            s->win_width, s->win_height);
		if (gtk_widget_get_visible(s->win))
			gtk_window_resize(GTK_WINDOW(s->win),
			                  s->win_width, s->win_height);
	}
}

/* Window chrome comes from the staged Window node, not a string scan. */
static void scan_window_chrome(DandySurface *s)
{
	for (uint32_t i = 0; i < s->node_count; i++) {
		if (s->nodes[i].type != WIDGET_WINDOW) continue;
		wnode_t *n = &s->nodes[i];
		if (n->props.buf) {
			const char *t = strstr(n->props.buf, "\"title\":\"");
			if (t) {
				t += 9;
				const char *e = strchr(t, '"');
				if (e && e > t && (size_t)(e - t) < 200) {
					free(s->win_title);
					s->win_title = strndup(t, (size_t)(e - t));
				}
			}
			const char *w = strstr(n->props.buf, "\"width\":");
			if (w) {
				int v = atoi(w + 8);
				if (v > 0 && v < 10000) s->win_width = v;
			}
			const char *h = strstr(n->props.buf, "\"height\":");
			if (h) {
				int v = atoi(h + 9);
				if (v > 0 && v < 10000) s->win_height = v;
			}
		}
		break;
	}
	apply_window_chrome(s);
}

/* ────────────────────────────────────────────────────────────────────
 *  Face callbacks
 * ──────────────────────────────────────────────────────────────────── */

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype,
                      uint32_t nid, uint8_t child_count,
                      const uint32_t *child_ids, void *ud)
{
	(void)ud;
	/* Var is a non-rendering bind marker — the face already remaps its
	 * binding onto the parent widget. Drop it so the page never sees it. */
	if (wtype == WIDGET_VAR) return;
	DandySurface *s = create_surface(session_id, sid);
	if (!s) return;
	/* First node after a completed tree = reload/toggle: start clean. */
	if (s->tree_done) {
		tree_reset(s);
		vars_clear(s);
		s->tree_done = 0;
	}
	if (s->node_count >= MAX_NODES) return;

	wnode_t *n = &s->nodes[s->node_count++];
	memset(n, 0, sizeof(*n));
	n->type = wtype;
	n->id = nid;
	if (s->node_count == 1) s->root_id = nid;

	uint8_t nc = child_count;
	if (nc > MAX_CHILDREN) nc = MAX_CHILDREN;
	for (uint8_t i = 0; i < nc; i++)
		n->children[i] = child_ids[i];
	n->child_count = nc;
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t type, const void *val,
                    uint16_t val_len, void *ud)
{
	(void)ud;
	DandySurface *s = find_surface(session_id, sid);
	if (!s) return;
	wnode_t *n = tree_find(s, nid);
	if (!n) return;
	props_put(n, pkey, type, val, val_len);
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t btype, const char *var, void *ud)
{
	(void)session_id; (void)sid; (void)nid; (void)pkey;
	(void)btype; (void)var; (void)ud;
	/* Bindings resolve through on_var property updates. */
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	DandySurface *s = create_surface(session_id, sid);
	if (!s) return;

	/* Drop Var ids from children arrays so the client's stack walk
	 * (remaining = children.length) stays consistent with the widgets
	 * we actually emit. */
	for (uint32_t i = 0; i < s->node_count; i++) {
		wnode_t *n = &s->nodes[i];
		uint8_t kept = 0;
		for (uint8_t c = 0; c < n->child_count; c++) {
			if (tree_find(s, n->children[c]))
				n->children[kept++] = n->children[c];
		}
		n->child_count = kept;
	}

	scan_window_chrome(s);
	create_surface_window(s);
	apply_window_chrome(s);
	/* Map only now, at the Window node's size (or the 800x500 fallback). */
	if (s->win && !gtk_widget_get_visible(s->win)) {
		gtk_widget_show_all(s->win);
		gtk_window_present(GTK_WINDOW(s->win));
		log_info("dandy: window shown s%u/%u %dx%d",
		         s->session_id, s->surface_id,
		         s->win_width > 0 ? s->win_width : 800,
		         s->win_height > 0 ? s->win_height : 500);
	}
	char *doc = tree_to_json(s);
	log_info("dandy: on_done s%u/%u widgets=%u root=%u",
	         session_id, sid, s->node_count, s->root_id);
	free(s->last_tree);
	s->last_tree = doc;
	page_push(s, doc);

	s->tree_done = 1;
	if (!s->ready_sent) {
		s->ready_sent = 1;
		facade_face_ready(g_face, s->session_id, s->surface_id);
	}
}

/* One GtkWindow + WebView per surface. Independent JS contexts. */
static void create_surface_window(DandySurface *s)
{
	if (!s || s->win) return;

	s->webview = WEBKIT_WEB_VIEW(webkit_web_view_new_with_context(g_ctx));
	g_object_set_data(G_OBJECT(s->webview), "dandy-surface", s);

	WebKitUserContentManager *ucm =
		webkit_web_view_get_user_content_manager(s->webview);
	webkit_user_content_manager_register_script_message_handler(ucm, "dandy");
	g_signal_connect(ucm, "script-message-received::dandy",
	                 G_CALLBACK(on_script_message), s);

	WebKitSettings *settings = webkit_web_view_get_settings(s->webview);
	webkit_settings_set_enable_javascript(settings, TRUE);
	webkit_settings_set_javascript_can_open_windows_automatically(settings, FALSE);
	webkit_settings_set_enable_html5_local_storage(settings, FALSE);
	webkit_settings_set_enable_html5_database(settings, FALSE);

	s->win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(s->win), "dandy");
	/* Size from the staged Window node when known (scan_window_chrome runs
	 * before us in on_done). Hardcoding 800x500 here made every new window
	 * flash oversized until apply_window_chrome resized it — visible on
	 * toggle where a fresh surface is created each time. */
	int w = s->win_width > 0 ? s->win_width : 800;
	int h = s->win_height > 0 ? s->win_height : 500;
	gtk_window_set_default_size(GTK_WINDOW(s->win), w, h);
	gtk_container_add(GTK_CONTAINER(s->win), GTK_WIDGET(s->webview));

	g_signal_connect(s->win, "delete-event", G_CALLBACK(on_delete), s);
	g_signal_connect(s->webview, "decide-policy", G_CALLBACK(on_decide_policy), NULL);
	g_signal_connect(s->webview, "permission-request", G_CALLBACK(on_permission), NULL);
	g_signal_connect(s->webview, "create", G_CALLBACK(on_create), NULL);
	g_signal_connect(s->webview, "notify::title", G_CALLBACK(on_doc_title), NULL);
	g_signal_connect(s->webview, "run-file-chooser",
	                 G_CALLBACK(on_run_file_chooser), NULL);
	g_signal_connect(s->webview, "load-changed", G_CALLBACK(on_load_changed), NULL);
	g_signal_connect(s->webview, "load-failed", G_CALLBACK(on_load_failed), NULL);
	/* Ctrl+wheel zoom — connect before WebKit's default so we consume it. */
	g_signal_connect(s->webview, "scroll-event", G_CALLBACK(on_scroll), s);

	/* Deliberately not shown here: on_done calls apply_window_chrome to
	 * set title/size from the Window node, then shows. Mapping first would
	 * flash the default size for a frame (very obvious on toggle). */
	webkit_web_view_load_uri(s->webview, "dandy://dandy/index.html");
	log_info("dandy: window created (hidden) s%u/%u, loading page",
	         s->session_id, s->surface_id);
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid,
                   int32_t pkey, uint8_t type, const void *val,
                   uint16_t val_len, void *ud)
{
	(void)ud;
	DandySurface *s = find_surface(session_id, sid);
	if (!s) return;
	const char *kn = prop_name(pkey);
	if (!kn) return;

	json_buf_t out = {0};
	jb_put(&out, "{\"type\":\"var\",\"id\":");
	jb_printf(&out, "%u", nid);
	jb_put(&out, ",\"key\":\"");
	jb_put(&out, kn);
	jb_put(&out, "\",\"value\":");
	switch (type) {
	case TAG_BOOL:
		jb_put(&out, (val && *(const uint8_t *)val) ? "true" : "false");
		break;
	case TAG_INT:
		jb_printf(&out, "%lld",
		          (long long)(val ? *(const int64_t *)val : 0));
		break;
	case TAG_FLOAT:
		jb_printf(&out, "%g", val ? *(const double *)val : 0.0);
		break;
	case TAG_STRING:
	default: {
		char *v = json_string(val ? (const char *)val : "");
		jb_put(&out, v ? v : "\"\"");
		free(v);
		break;
	}
	}
	jb_put(&out, "}");
	if (out.buf) {
		vars_store(s, nid, kn, out.buf);
		page_push(s, out.buf);
		free(out.buf);
	}
	(void)val_len;
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name,
                      uint8_t type, const void *val, uint16_t val_len, void *ud)
{
	(void)session_id; (void)sid; (void)name; (void)type;
	(void)val; (void)val_len; (void)ud;
	/* App→face signals are not mirrored into the page. */
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	DandySurface *s = find_surface(session_id, sid);
	log_info("dandy: on_close s%u/%u — destroy this surface only",
	         session_id, sid);
	if (s) {
		page_push(s, "{\"type\":\"hide\"}");
		surface_destroy(s);
	}
	schedule_quit_if_idle();
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	DandySurface *s = find_surface(session_id, sid);
	log_info("dandy: on_close_ack s%u/%u", session_id, sid);
	if (s) surface_destroy(s);
	schedule_quit_if_idle();
}

static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud)
{
	(void)reason; (void)ud;
	DandySurface *s = find_surface(session_id, sid);
	log_info("dandy: on_hide s%u/%u — keep slot, hide window",
	         session_id, sid);
	if (s) {
		page_push(s, "{\"type\":\"hide\"}");
		if (s->win) gtk_widget_hide(s->win);
	}
}

/* Window pixels (same as veneer). Text is unsupported — face lib replies
 * empty automatically when on_capture_text is unregistered. */
static void on_capture(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)ud;
	DandySurface *s = find_surface(session_id, sid);
	if (!s || !s->win) {
		log_warn("dandy: on_capture s%u/%u — no window", session_id, sid);
		facade_face_send_capture_image(g_face, session_id, sid, NULL, 0);
		return;
	}

	GdkWindow *gdk_win = gtk_widget_get_window(s->win);
	if (!gdk_win) {
		log_warn("dandy: on_capture s%u/%u — no GdkWindow", session_id, sid);
		facade_face_send_capture_image(g_face, session_id, sid, NULL, 0);
		return;
	}

	/* GTK 3.24.49: -1 (full window) trips a gdk_pixbuf_get_from_surface
	 * width/height assertion — resolve the size explicitly (veneer trap). */
	int gw = gdk_window_get_width(gdk_win);
	int gh = gdk_window_get_height(gdk_win);
	if (gw <= 0 || gh <= 0) {
		log_warn("dandy: on_capture s%u/%u — empty drawable (%dx%d)",
		         session_id, sid, gw, gh);
		facade_face_send_capture_image(g_face, session_id, sid, NULL, 0);
		return;
	}

	GdkPixbuf *pix = gdk_pixbuf_get_from_window(gdk_win, 0, 0, gw, gh);
	if (!pix) {
		log_warn("dandy: on_capture s%u/%u — gdk_pixbuf_get_from_window failed",
		         session_id, sid);
		facade_face_send_capture_image(g_face, session_id, sid, NULL, 0);
		return;
	}

	gchar *buf = NULL;
	gsize len = 0;
	GError *err = NULL;
	gdk_pixbuf_save_to_buffer(pix, &buf, &len, "png", &err, NULL);
	g_object_unref(pix);

	if (err) {
		log_warn("dandy: on_capture s%u/%u — PNG encode: %s",
		         session_id, sid, err->message);
		g_error_free(err);
		facade_face_send_capture_image(g_face, session_id, sid, NULL, 0);
		return;
	}

	log_info("dandy: on_capture s%u/%u — %zu bytes PNG", session_id, sid, len);
	facade_face_send_capture_image(g_face, session_id, sid,
	                               (const uint8_t *)buf, (uint32_t)len);
	g_free(buf);
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect,
                      const char *content, uint32_t len, void *ud)
{
	(void)session_id; (void)sid; (void)dialect; (void)ud;
	/* CSS is session-level (veneer: one provider on the screen). Same
	 * stylesheet for every surface of this face — not per-window. */
	if (!content || !len) return;

	free(g_last_css);
	g_last_css = strndup(content, len);

	char *esc = json_string(g_last_css);
	char *doc = g_strdup_printf("{\"type\":\"css\",\"value\":%s}", esc);
	for (int i = 0; i < MAX_SURFACES; i++)
		if (g_surfaces[i].in_use)
			page_push(&g_surfaces[i], doc);
	g_free(esc);
	g_free(doc);
}

static void on_log(int level, const char *msg, void *ud)
{
	(void)ud;
	if (level >= 4) log_debug("%s", msg);
	else            log_info("%s", msg);
}

/* ────────────────────────────────────────────────────────────────────
 *  Page → App
 * ──────────────────────────────────────────────────────────────────── */

static void handle_signal_msg(DandySurface *s, JSCValue *obj)
{
	if (!s) return;
	JSCValue *jn = jsc_value_object_get_property(obj, "name");
	char *name = jn ? jsc_value_to_string(jn) : NULL;
	if (!name) return;

	JSCValue *jv = jsc_value_object_get_property(obj, "value");
	if (!jv || jsc_value_is_undefined(jv) || jsc_value_is_null(jv)) {
		facade_face_send_signal_none(g_face, s->session_id, s->surface_id, name);
	} else {
		char *sv = jsc_value_to_string(jv);
		log_info("dandy: signal '%s' s%u/%u", name, s->session_id, s->surface_id);
		facade_face_send_signal_string(g_face, s->session_id, s->surface_id,
		                              name, sv ? sv : "");
		g_free(sv);
	}
	g_free(name);
}

static void handle_var_msg(DandySurface *s, JSCValue *obj)
{
	if (!s) return;
	/* JS send_var is a named variable toward the app, not a node prop. */
	JSCValue *jk = jsc_value_object_get_property(obj, "key");
	if (!jk) jk = jsc_value_object_get_property(obj, "name");
	char *key = jk ? jsc_value_to_string(jk) : NULL;
	if (!key) return;

	JSCValue *jv = jsc_value_object_get_property(obj, "value");
	if (!jv || jsc_value_is_undefined(jv) || jsc_value_is_null(jv)) {
		g_free(key);
		return;
	}
	if (jsc_value_is_boolean(jv)) {
		facade_face_send_var_bool(g_face, s->session_id, s->surface_id, key,
		                         jsc_value_to_boolean(jv) ? 1 : 0);
	} else if (jsc_value_is_number(jv)) {
		double d = jsc_value_to_double(jv);
		if (d == (double)(int64_t)d)
			facade_face_send_var_int(g_face, s->session_id, s->surface_id,
			                        key, (int64_t)d);
		else
			facade_face_send_var_float(g_face, s->session_id, s->surface_id,
			                          key, d);
	} else {
		char *sv = jsc_value_to_string(jv);
		facade_face_send_var_string(g_face, s->session_id, s->surface_id,
		                           key, sv ? sv : "");
		g_free(sv);
	}
	g_free(key);
}

static void on_script_message(WebKitUserContentManager *mgr,
                              WebKitJavascriptResult *jsr, gpointer ud)
{
	DandySurface *s = ud;
	(void)mgr;
	JSCValue *val = webkit_javascript_result_get_js_value(jsr);
	if (!val || !jsc_value_is_object(val)) return;
	JSCValue *t = jsc_value_object_get_property(val, "type");
	char *type = t ? jsc_value_to_string(t) : NULL;
	if (!type) return;
	if (strcmp(type, "signal") == 0)      handle_signal_msg(s, val);
	else if (strcmp(type, "var") == 0)    handle_var_msg(s, val);
	g_free(type);
}

static const char *mime_for(const char *path)
{
	if (g_str_has_suffix(path, ".html")) return "text/html; charset=utf-8";
	if (g_str_has_suffix(path, ".css"))  return "text/css; charset=utf-8";
	if (g_str_has_suffix(path, ".js"))   return "application/javascript; charset=utf-8";
	return "application/octet-stream";
}

static int path_is_allowed(const char *p)
{
	if (!p || !*p) return 0;
	if (p[0] == '/') p++;
	if (strstr(p, "..")) return 0;
	if (strcmp(p, "index.html") == 0) return 1;
	if (strcmp(p, "style.css") == 0) return 1;
	if (strcmp(p, "client.js") == 0) return 1;
	if (strcmp(p, "theme.css") == 0) return 1;
	if (strncmp(p, "styles/", 7) == 0 && g_str_has_suffix(p, ".css")) return 1;
	return 0;
}

static void on_scheme(WebKitURISchemeRequest *req, gpointer user_data)
{
	(void)user_data;
	const char *path = webkit_uri_scheme_request_get_path(req);
	const char *serve = path ? path : "";
	if (serve[0] == '/') serve++;

	char *resolved = NULL;
	if (strcmp(serve, "theme.css") == 0) {
		if (g_theme_name && g_theme_name[0]) {
			resolved = g_strdup_printf("styles/%s.css", g_theme_name);
			serve = resolved;
		} else {
			GInputStream *empty = g_memory_input_stream_new_from_data("", 0, NULL);
			webkit_uri_scheme_request_finish(req, empty, 0, "text/css");
			g_object_unref(empty);
			return;
		}
	}

	if (!path_is_allowed(serve)) {
		GError *err = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "not found");
		webkit_uri_scheme_request_finish_error(req, err);
		g_error_free(err);
		g_free(resolved);
		return;
	}

	char *full = g_strdup_printf("%s/%s", g_docroot ? g_docroot : ".", serve);
	size_t len = 0;
	char *data = read_file(full, &len);
	g_free(full);
	g_free(resolved);

	if (!data) {
		GError *err = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "not found");
		webkit_uri_scheme_request_finish_error(req, err);
		g_error_free(err);
		return;
	}

	GInputStream *stream = g_memory_input_stream_new_from_data(data, (gssize)len, g_free);
	webkit_uri_scheme_request_finish(req, stream, (gint64)len, mime_for(serve));
	g_object_unref(stream);
}

/* ────────────────────────────────────────────────────────────────────
 *  Security policy
 * ──────────────────────────────────────────────────────────────────── */

static gboolean on_decide_policy(WebKitWebView *view, WebKitPolicyDecision *dec,
                                 WebKitPolicyDecisionType type, gpointer ud)
{
	(void)view; (void)ud;

	if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION ||
	    type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
		WebKitNavigationPolicyDecision *nd = WEBKIT_NAVIGATION_POLICY_DECISION(dec);
		WebKitNavigationAction *act =
			webkit_navigation_policy_decision_get_navigation_action(nd);
		WebKitURIRequest *req = act ? webkit_navigation_action_get_request(act) : NULL;
		const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;

		if (!uri) {
			webkit_policy_decision_ignore(dec);
			return TRUE;
		}
		if (g_str_has_prefix(uri, "dandy:"))
			return FALSE;

		if ((g_str_has_prefix(uri, "http://") ||
		     g_str_has_prefix(uri, "https://")) &&
		    act &&
		    webkit_navigation_action_get_navigation_type(act) ==
		        WEBKIT_NAVIGATION_TYPE_LINK_CLICKED) {
			GError *err = NULL;
			if (!g_app_info_launch_default_for_uri(uri, NULL, &err))
				log_warn("dandy: could not open %s: %s", uri,
				         err ? err->message : "?");
			if (err) g_error_free(err);
		} else {
			log_info("dandy: blocked navigation to %s", uri);
		}
		webkit_policy_decision_ignore(dec);
		return TRUE;
	}
	return FALSE;
}

static gboolean on_permission(WebKitWebView *view, WebKitPermissionRequest *req,
                              gpointer ud)
{
	(void)view; (void)ud;
	webkit_permission_request_deny(req);
	return TRUE;
}

static GtkWidget *on_create(WebKitWebView *view, WebKitNavigationAction *act,
                            gpointer ud)
{
	(void)view; (void)act; (void)ud;
	return NULL;
}

/* HTML <input type=file> would open on "Recent" and expose only the
 * basename to JS. Own the chooser: start in cwd, send the absolute
 * path to the app. */
static gboolean on_run_file_chooser(WebKitWebView *view,
                                    WebKitFileChooserRequest *request,
                                    gpointer ud)
{
	(void)view; (void)ud;
	DandySurface *s = g_object_get_data(G_OBJECT(view), "dandy-surface");
	GtkWidget *parent = s ? s->win : NULL;
	GtkWidget *dialog = gtk_file_chooser_dialog_new(
		"Open File", GTK_WINDOW(parent), GTK_FILE_CHOOSER_ACTION_OPEN,
		"_Cancel", GTK_RESPONSE_CANCEL,
		"_Open", GTK_RESPONSE_ACCEPT, NULL);

	if (webkit_file_chooser_request_get_select_multiple(request))
		gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dialog), TRUE);

	char *cwd = g_get_current_dir();
	if (cwd) {
		gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), cwd);
		g_free(cwd);
	}

	GtkFileFilter *ff = webkit_file_chooser_request_get_mime_types_filter(request);
	if (ff) gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), ff);

	if (gtk_dialog_run(GTK_DIALOG(dialog)) != GTK_RESPONSE_ACCEPT) {
		webkit_file_chooser_request_cancel(request);
		gtk_widget_destroy(dialog);
		return TRUE;
	}

	GSList *files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dialog));
	guint n = g_slist_length(files);
	const char **names = g_new0(const char *, n + 1);
	guint i = 0;
	for (GSList *l = files; l; l = l->next)
		names[i++] = (const char *)l->data;

	webkit_file_chooser_request_select_files(request, names);

	if (n > 0 && g_face && s) {
		log_info("dandy: file picked %s → signal '%s'",
		         names[0], filepicker_onchange(s));
		facade_face_send_signal_string(g_face, s->session_id, s->surface_id,
		                               filepicker_onchange(s), names[0]);
	}

	g_free(names);
	g_slist_free_full(files, g_free);
	gtk_widget_destroy(dialog);
	return TRUE;
}

/* ────────────────────────────────────────────────────────────────────
 *  Window close — veneer/flintlock lifecycle table
 * ──────────────────────────────────────────────────────────────────── */

static gboolean on_delete(GtkWidget *w, GdkEvent *ev, gpointer ud)
{
	DandySurface *s = ud;
	(void)w; (void)ev;
	if (!s || s->closing) return TRUE;

	log_info("dandy: close-request s%u/%u — hide-first, CMD_CLOSE",
	         s->session_id, s->surface_id);
	gtk_widget_hide(s->win);
	s->closing = 1;
	s->close_ticks = 0;
	if (g_face && facade_face_close(g_face, s->session_id, s->surface_id) < 0) {
		log_error("dandy: CMD_CLOSE send failed, destroying surface");
		surface_destroy(s);
		schedule_quit_if_idle();
	}
	return TRUE;
}

/* ────────────────────────────────────────────────────────────────────
 *  Event loop
 * ──────────────────────────────────────────────────────────────────── */

static gboolean ipc_poll(gpointer data)
{
	facade_face_conn_t *face = data;

	/* User-X per surface: CMD_CLOSE waits for CLOSE_ACK (5s, veneer). */
	for (int i = 0; i < MAX_SURFACES; i++) {
		DandySurface *s = &g_surfaces[i];
		if (!s->in_use || !s->closing) continue;
		if (++s->close_ticks > 500) {
			log_warn("dandy: close ACK timeout s%u/%u, destroying",
			         s->session_id, s->surface_id);
			surface_destroy(s);
			schedule_quit_if_idle();
		}
	}

	int rc = facade_face_drain(face);
	if (rc < 0) {
		log_error("dandy: facade drain error %d, exiting", rc);
		gtk_main_quit();
		return G_SOURCE_REMOVE;
	}
	return G_SOURCE_CONTINUE;
}

static void on_doc_title(WebKitWebView *view, GParamSpec *ps, gpointer ud)
{
	(void)ps; (void)ud;
	DandySurface *s = g_object_get_data(G_OBJECT(view), "dandy-surface");
	char *title = NULL;
	g_object_get(view, "title", &title, NULL);
	if (title && s && s->win) {
		free(s->win_title);
		s->win_title = title;
		gtk_window_set_title(GTK_WINDOW(s->win), s->win_title);
		title = NULL;
	}
	g_free(title);
}

static void on_load_changed(WebKitWebView *view, WebKitLoadEvent ev, gpointer ud)
{
	(void)ud;
	DandySurface *s = g_object_get_data(G_OBJECT(view), "dandy-surface");
	if (ev == WEBKIT_LOAD_FINISHED && s) {
		log_info("dandy: page load finished s%u/%u",
		         s->session_id, s->surface_id);
		s->page_ready = 1;
		replay_to_page(s);
	} else if (ev == WEBKIT_LOAD_COMMITTED) {
		log_info("dandy: page load committed");
	}
}

static gboolean on_load_failed(WebKitWebView *view, WebKitLoadEvent ev,
                               gchar *failing_uri, GError *err, gpointer ud)
{
	(void)view; (void)ev; (void)ud;
	log_error("dandy: page load failed uri=%s err=%s",
	          failing_uri ? failing_uri : "?",
	          err && err->message ? err->message : "?");
	return FALSE;
}

static void sighandler(int sig)
{
	(void)sig;
	if (!g_face) return;
	for (int i = 0; i < MAX_SURFACES; i++) {
		DandySurface *s = &g_surfaces[i];
		if (s->in_use)
			facade_face_close(g_face, s->session_id, s->surface_id);
	}
}

/* ────────────────────────────────────────────────────────────────────
 *  Capabilities
 * ──────────────────────────────────────────────────────────────────── */

static void send_capabilities(void)
{
	static const uint32_t widgets[] = {
		WIDGET_APP, WIDGET_WINDOW, WIDGET_VAR, WIDGET_BOX, WIDGET_LABEL,
		WIDGET_SCROLLEDVIEWPORT, WIDGET_NOTEBOOK, WIDGET_HSPACER, WIDGET_VSPACER,
		WIDGET_IMAGE, WIDGET_SEPARATOR, WIDGET_LINK, WIDGET_ENTRY,
		WIDGET_TEXTAREA, WIDGET_STEPPER, WIDGET_SLIDER, WIDGET_BUTTON,
		WIDGET_CHECKBOX, WIDGET_RADIO, WIDGET_COMBOBOX, WIDGET_PROGRESSBAR,
		WIDGET_MENUBAR, WIDGET_MENU, WIDGET_MENUITEM, WIDGET_TOOLBAR,
		WIDGET_TOOLITEM, WIDGET_STATUSBAR, WIDGET_GRID, WIDGET_FILEPICKER,
		WIDGET_DIALOG, WIDGET_EMOJI, WIDGET_TITLE, WIDGET_EXPANDER,
		WIDGET_MARKDOWN
	};
	static const uint32_t props[] = {
		PROP_NAME, PROP_TEXT, PROP_ALT_TEXT, PROP_TITLE, PROP_TYPE,
		PROP_WIDTH, PROP_HEIGHT, PROP_RESIZABLE, PROP_BIND, PROP_DEFAULT,
		PROP_ORIENTATION, PROP_ALIGN, PROP_HINT, PROP_WRAP, PROP_TOOLTIP,
		PROP_ONCLICK, PROP_PLACEHOLDER, PROP_PASSWORD, PROP_NUMERIC,
		PROP_ONCHANGE, PROP_TARGET_URL, PROP_CHECKED, PROP_MIN, PROP_VALUE,
		PROP_MAX, PROP_OPTIONS, PROP_ROW_SPACING, PROP_COL_SPACING, PROP_STEP,
		PROP_URI, PROP_BOLD, PROP_ITALIC, PROP_HEFT, PROP_EXPANDED
	};
	facade_face_set_capabilities(g_face, widgets,
	                             sizeof(widgets) / sizeof(widgets[0]),
	                             props, sizeof(props) / sizeof(props[0]));
}

/* ────────────────────────────────────────────────────────────────────
 *  Docroot / CLI
 * ──────────────────────────────────────────────────────────────────── */

static char *find_docroot(const char *argv0)
{
	char exe[PATH_MAX];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n > 0) {
		exe[n] = 0;
		char *dir = dirname(exe);
		char probe[PATH_MAX];
		snprintf(probe, sizeof(probe), "%s/client.js", dir);
		if (access(probe, R_OK) == 0) return strdup(dir);
		snprintf(probe, sizeof(probe), "%s/index.html", dir);
		if (access(probe, R_OK) == 0) return strdup(dir);
	}
	if (argv0 && strchr(argv0, '/')) {
		char *copy = strdup(argv0);
		char *dir = dirname(copy);
		char probe[PATH_MAX];
		snprintf(probe, sizeof(probe), "%s/client.js", dir);
		if (access(probe, R_OK) == 0) {
			char *out = strdup(dir);
			free(copy);
			return out;
		}
		free(copy);
	}
	return strdup(".");
}

static void usage(const char *argv0)
{
	fprintf(stderr,
	        "usage: %s --facaded-socket URI --session-id N [--theme NAME]\n"
	        "  --facaded-socket URI   broker socket (or $FACADE_SOCKET)\n"
	        "  --session-id N         facade session id\n"
	        "  --theme NAME           load styles/NAME.css as the page theme\n",
	        argv0);
}

int main(int argc, char **argv)
{
	const char *socket_uri = NULL;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			socket_uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc) {
			free(g_theme_name);
			g_theme_name = strdup(argv[++i]);
		} else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
			usage(argv[0]);
			return 0;
		} else if (strcmp(argv[i], "--") == 0) {
			break;
		} else if (!socket_uri) {
			socket_uri = argv[i];
		} else if (!session_id) {
			session_id = (uint32_t)atoi(argv[i]);
		} else {
			fprintf(stderr, "dandy: unknown argument '%s'\n", argv[i]);
			usage(argv[0]);
			return 2;
		}
	}
	if (!socket_uri) socket_uri = getenv("FACADE_SOCKET");
	if (!socket_uri || !session_id) {
		fprintf(stderr, "dandy: --facaded-socket and --session-id required\n");
		usage(argv[0]);
		return 2;
	}

	char log_path[256];
	snprintf(log_path, sizeof(log_path), "%s/dev/tmp/dandy-%u.log",
	         getenv("HOME") ? getenv("HOME") : "/tmp", session_id);
	log_init(log_path);
	log_set_session(session_id);
	log_info("dandy starting: uri=%s session=%u theme=%s",
	         socket_uri, session_id, g_theme_name ? g_theme_name : "(none)");

	g_docroot = find_docroot(argv[0]);
	log_info("dandy: docroot %s", g_docroot);

	gtk_init(&argc, &argv);

	/* Ephemeral context — no disk cache, no cookies, no leftover state.
	 * Shared by every surface's WebView (one dandy:// scheme handler). */
	WebKitWebsiteDataManager *dm = webkit_website_data_manager_new_ephemeral();
	g_ctx = webkit_web_context_new_with_website_data_manager(dm);
	webkit_web_context_register_uri_scheme(g_ctx, "dandy", on_scheme, NULL, NULL);

	/* Custom scheme must be local+secure or the page is treated as
	 * remote: JS bridges and same-origin asset loads get restricted. */
	WebKitSecurityManager *sec = webkit_web_context_get_security_manager(g_ctx);
	webkit_security_manager_register_uri_scheme_as_local(sec, "dandy");
	webkit_security_manager_register_uri_scheme_as_secure(sec, "dandy");
	webkit_security_manager_register_uri_scheme_as_cors_enabled(sec, "dandy");

	/* Windows are created per surface in create_surface_window(). */
	log_info("connecting to facaded...");
	g_face = facade_face_connect(socket_uri, session_id);
	if (!g_face) {
		log_error("failed to connect to %s", socket_uri);
		return 1;
	}
	log_info("connected to facaded");

	{
		uint8_t dialects[] = { STYLE_DIALECT_CSS, STYLE_DIALECT_FACADE_KV };
		facade_face_set_style_dialects(g_face, dialects, 2);
	}
	facade_face_on_widget(g_face, on_widget, NULL);
	facade_face_on_prop(g_face, on_prop, NULL);
	facade_face_on_bind(g_face, on_bind, NULL);
	facade_face_on_done(g_face, on_done, NULL);
	facade_face_on_var(g_face, on_var, NULL);
	facade_face_on_signal(g_face, on_signal, NULL);
	facade_face_on_config(g_face, on_config, NULL);
	facade_face_on_close(g_face, on_close, NULL);
	facade_face_on_close_ack(g_face, on_close_ack, NULL);
	facade_face_on_hide(g_face, on_hide, NULL);
	facade_face_on_capture(g_face, on_capture, NULL);
	facade_face_set_log(g_face, on_log, NULL);
	send_capabilities();

	char listen_path[128];
	snprintf(listen_path, sizeof(listen_path), "unix:///tmp/dandy-%u.sock", session_id);
	log_info("sending FACE_HELLO uri=%s", listen_path);
	if (facade_face_hello(g_face, listen_path) != 0) {
		log_error("facade_face_hello failed");
		return 1;
	}

	g_timeout_add(10, ipc_poll, g_face);
	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	gtk_main();

	for (int i = 0; i < MAX_SURFACES; i++)
		if (g_surfaces[i].in_use) surface_destroy(&g_surfaces[i]);
	free(g_last_css);
	free(g_docroot);
	free(g_theme_name);
	facade_face_disconnect(g_face);
	log_info("dandy exiting");
	log_close();
	return 0;
}
