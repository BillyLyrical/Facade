/* dandy.c — HTML face for Facade, in-process via WebKitGTK.
 *
 * One GtkWindow hosts one WebKitWebView. Widget trees from the broker are
 * pushed into page JS as JSON; user events come back as script messages.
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
 * Close lifecycle follows the veneer/flint table:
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

#define MAX_NODES   512
#define MAX_CHILDREN 64

typedef struct {
	int32_t     type;
	uint32_t    id;
	uint32_t    children[MAX_CHILDREN];
	uint8_t     child_count;
	json_buf_t  props;
	int         has_props;
} wnode_t;

static wnode_t  g_nodes[MAX_NODES];
static uint32_t g_node_count;
static uint32_t g_root_id;
static uint16_t g_session_id;
static uint16_t g_surface_id;

static void tree_reset(void)
{
	for (uint32_t i = 0; i < g_node_count; i++) {
		free(g_nodes[i].props.buf);
		memset(&g_nodes[i], 0, sizeof(g_nodes[i]));
	}
	g_node_count = 0;
	g_root_id = 0;
}

static wnode_t *tree_find(uint32_t id)
{
	for (uint32_t i = 0; i < g_node_count; i++)
		if (g_nodes[i].id == id) return &g_nodes[i];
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
static const char *filepicker_onchange(void)
{
	static char sig[64];
	if (sig[0]) return sig;
	for (uint32_t i = 0; i < g_node_count; i++) {
		if (g_nodes[i].type != WIDGET_FILEPICKER) continue;
		if (!g_nodes[i].props.buf) continue;
		char *s = props_get_string(g_nodes[i].props.buf, "onchange");
		if (!s) s = props_get_string(g_nodes[i].props.buf, "signal");
		if (s) {
			snprintf(sig, sizeof(sig), "%s", s);
			free(s);
			return sig;
		}
	}
	snprintf(sig, sizeof(sig), "onchange");
	return sig;
}

/* Serialize the staged tree. Returns a full {"type":"tree",...} doc. */
static char *tree_to_json(void)
{
	json_buf_t out = {0};
	jb_put(&out, "{\"type\":\"tree\",\"widgets\":[");
	for (uint32_t i = 0; i < g_node_count; i++) {
		wnode_t *n = &g_nodes[i];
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
	jb_printf(&out, "],\"root\":%u}", g_root_id);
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

static WebKitWebView     *g_webview;
static GtkWidget         *g_window;
static facade_face_conn_t *g_face;
static char              *g_last_tree;
static char              *g_last_css;
static char              *g_theme_name;
static char              *g_docroot;
static int                g_page_ready;
static int                g_closing;
static int                g_close_ticks; /* 10ms ticks since we asked to close */
static int                g_ready_sent;

static char *g_win_title;
static int   g_win_width;
static int   g_win_height;
/* User zoom (Ctrl+wheel): WebKit zoom level. In-process only. */
static double g_zoom = 1.0;

/* Pure step: 0.5..3.0, ~1.1 per notch. dir>0 = wheel up = larger. */
static double zoom_step(double z, int dir)
{
	z *= (dir > 0) ? 1.1 : 1.0 / 1.1;
	if (z < 0.5) z = 0.5;
	if (z > 3.0) z = 3.0;
	return z;
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *e, gpointer ud)
{
	(void)w; (void)ud;
	if (!(e->state & GDK_CONTROL_MASK)) return FALSE;
	int dir = 0;
	if (e->direction == GDK_SCROLL_UP) dir = 1;
	else if (e->direction == GDK_SCROLL_DOWN) dir = -1;
	else if (e->direction == GDK_SCROLL_SMOOTH)
		dir = (e->delta_y < 0) ? 1 : (e->delta_y > 0) ? -1 : 0;
	if (dir == 0) return FALSE;
	g_zoom = zoom_step(g_zoom, dir);
	if (g_webview) webkit_web_view_set_zoom_level(g_webview, g_zoom);
	log_info("dandy: zoom %.2f", g_zoom);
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
static void page_push(const char *json)
{
	if (!g_webview || !json) return;
	char *script = g_strdup_printf("window.__dandy_recv(%s);", json);
	webkit_web_view_evaluate_javascript(g_webview, script, -1, NULL, NULL,
	                                    NULL, NULL, NULL);
	g_free(script);
}

/* Vars that arrived before the page defined __dandy_recv would vanish.
 * Keep last-value-per-(id,key) and replay after load. Same reason
 * g_last_tree exists — evaluate_javascript is a no-op on a blank page. */
#define DANDY_VAR_CACHE 64
typedef struct {
	uint32_t nid;
	char     key[32];
	char    *json;
} dandy_var_t;
static dandy_var_t g_vars[DANDY_VAR_CACHE];
static int         g_var_count;

static void vars_clear(void)
{
	for (int i = 0; i < g_var_count; i++)
		free(g_vars[i].json);
	g_var_count = 0;
}

static void vars_store(uint32_t nid, const char *key, const char *json)
{
	for (int i = 0; i < g_var_count; i++) {
		if (g_vars[i].nid == nid && strcmp(g_vars[i].key, key) == 0) {
			free(g_vars[i].json);
			g_vars[i].json = strdup(json);
			return;
		}
	}
	if (g_var_count >= DANDY_VAR_CACHE) return;
	g_vars[g_var_count].nid = nid;
	snprintf(g_vars[g_var_count].key, sizeof(g_vars[g_var_count].key), "%s", key);
	g_vars[g_var_count].json = strdup(json);
	g_var_count++;
}

static void replay_to_page(void)
{
	if (!g_page_ready) return;
	if (g_last_css) {
		char *esc = json_string(g_last_css);
		char *doc = g_strdup_printf("{\"type\":\"css\",\"value\":%s}", esc);
		page_push(doc);
		g_free(esc);
		g_free(doc);
	}
	if (g_last_tree) page_push(g_last_tree);
	for (int i = 0; i < g_var_count; i++)
		page_push(g_vars[i].json);
}

static void apply_window_chrome(void)
{
	if (!g_window) return;
	if (g_win_title && g_win_title[0])
		gtk_window_set_title(GTK_WINDOW(g_window), g_win_title);
	if (g_win_width > 0 && g_win_height > 0) {
		gtk_window_set_default_size(GTK_WINDOW(g_window),
		                            g_win_width, g_win_height);
		/* set_default_size is a no-op once the window is mapped —
		 * the initial 800x500 from main() would stick without this. */
		if (gtk_widget_get_visible(g_window))
			gtk_window_resize(GTK_WINDOW(g_window),
			                  g_win_width, g_win_height);
	}
}

/* Window chrome comes from the staged Window node, not a string scan. */
static void scan_window_chrome(void)
{
	for (uint32_t i = 0; i < g_node_count; i++) {
		if (g_nodes[i].type != WIDGET_WINDOW) continue;
		wnode_t *n = &g_nodes[i];
		/* props buf is "key":value pairs — pull the three we care about */
		if (n->props.buf) {
			const char *t = strstr(n->props.buf, "\"title\":\"");
			if (t) {
				t += 9;
				const char *e = strchr(t, '"');
				if (e && e > t && (size_t)(e - t) < 200) {
					free(g_win_title);
					g_win_title = strndup(t, (size_t)(e - t));
				}
			}
			const char *w = strstr(n->props.buf, "\"width\":");
			if (w) {
				int v = atoi(w + 8);
				if (v > 0 && v < 10000) g_win_width = v;
			}
			const char *h = strstr(n->props.buf, "\"height\":");
			if (h) {
				int v = atoi(h + 9);
				if (v > 0 && v < 10000) g_win_height = v;
			}
		}
		break;
	}
	apply_window_chrome();
}

/* ────────────────────────────────────────────────────────────────────
 *  Face callbacks
 * ──────────────────────────────────────────────────────────────────── */

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype,
                      uint32_t nid, uint8_t child_count,
                      const uint32_t *child_ids, void *ud)
{
	(void)ud;
	g_session_id = session_id;
	g_surface_id = sid;

	/* Var is a non-rendering bind marker — the face already remaps its
	 * binding onto the parent widget. Drop it so the page never sees it. */
	if (wtype == WIDGET_VAR) return;
	if (g_node_count >= MAX_NODES) return;

	wnode_t *n = &g_nodes[g_node_count++];
	memset(n, 0, sizeof(*n));
	n->type = wtype;
	n->id = nid;
	if (g_node_count == 1) g_root_id = nid;

	uint8_t nc = child_count;
	if (nc > MAX_CHILDREN) nc = MAX_CHILDREN;
	/* Record every child id now; on_done drops the Var ones so the
	 * client's children.length walk stays consistent with what we emit. */
	for (uint8_t i = 0; i < nc; i++)
		n->children[i] = child_ids[i];
	n->child_count = nc;
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid,
                    int32_t pkey, uint8_t type, const void *val,
                    uint16_t val_len, void *ud)
{
	(void)session_id; (void)sid; (void)ud;
	wnode_t *n = tree_find(nid);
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
	g_session_id = session_id;
	g_surface_id = sid;

	/* Drop Var ids from children arrays so the client's stack walk
	 * (remaining = children.length) stays consistent with the widgets
	 * we actually emit. */
	for (uint32_t i = 0; i < g_node_count; i++) {
		wnode_t *n = &g_nodes[i];
		uint8_t kept = 0;
		for (uint8_t c = 0; c < n->child_count; c++) {
			wnode_t *ch = tree_find(n->children[c]);
			if (ch) n->children[kept++] = n->children[c];
		}
		n->child_count = kept;
	}

	scan_window_chrome();

	vars_clear(); /* new tree → old (id,key) bindings are stale */
	char *doc = tree_to_json();
	free(g_last_tree);
	g_last_tree = doc;
	log_info("dandy: on_done s%u/%u widgets=%u root=%u",
	         session_id, sid, g_node_count, g_root_id);
	page_push(doc);

	if (!g_ready_sent) {
		g_ready_sent = 1;
		facade_face_ready(g_face, g_session_id, g_surface_id);
	}
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid,
                   int32_t pkey, uint8_t type, const void *val,
                   uint16_t val_len, void *ud)
{
	(void)session_id; (void)sid; (void)ud;
	const char *kn = prop_name(pkey);
	if (!kn) return;

	json_buf_t out = {0};
	char *k = json_string(kn);
	jb_printf(&out, "{\"type\":\"var\",\"id\":%u,\"key\":%s,\"value\":", nid, k);
	free(k);

	switch (type) {
	case TAG_BOOL:
		jb_put(&out, (val && *(const uint8_t *)val) ? "true" : "false");
		break;
	case TAG_INT:
		jb_printf(&out, "%lld", (long long)(val ? *(const int64_t *)val : 0));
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
		vars_store(nid, kn, out.buf);
		page_push(out.buf);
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
	(void)session_id; (void)sid; (void)ud;
	/* Broker-initiated teardown (app quit / force). The surface is
	 * already gone on the broker side — CLOSE_ACK is not coming, so
	 * do not wait for it. User X goes the other way (see on_delete). */
	log_info("dandy: on_close — tearing surface down, exiting");
	g_closing = 1;
	if (g_window) gtk_widget_hide(g_window);
	page_push("{\"type\":\"hide\"}");
	tree_reset();
	gtk_main_quit();
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud)
{
	(void)session_id; (void)sid; (void)ud;
	log_info("dandy: on_close_ack — done");
	gtk_main_quit();
}

static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud)
{
	(void)session_id; (void)sid; (void)reason; (void)ud;
	log_info("dandy: on_hide — keeping slot, hiding window");
	if (g_window) gtk_widget_hide(g_window);
	page_push("{\"type\":\"hide\"}");
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect,
                      const char *content, uint32_t len, void *ud)
{
	(void)session_id; (void)sid; (void)dialect; (void)ud;
	if (!content || !len) return;

	free(g_last_css);
	g_last_css = strndup(content, len);

	char *esc = json_string(g_last_css);
	char *doc = g_strdup_printf("{\"type\":\"css\",\"value\":%s}", esc);
	page_push(doc);
	free(esc);
	free(doc);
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

static void handle_signal_msg(JSCValue *obj)
{
	JSCValue *jn = jsc_value_object_get_property(obj, "name");
	char *name = jn ? jsc_value_to_string(jn) : NULL;
	if (!name) return;

	JSCValue *jv = jsc_value_object_get_property(obj, "value");
	if (!jv || jsc_value_is_undefined(jv) || jsc_value_is_null(jv)) {
		facade_face_send_signal_none(g_face, g_session_id, g_surface_id, name);
	} else {
		char *sv = jsc_value_to_string(jv);
		facade_face_send_signal_string(g_face, g_session_id, g_surface_id,
		                              name, sv ? sv : "");
		g_free(sv);
	}
	g_free(name);
}

static void handle_var_msg(JSCValue *obj)
{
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
		facade_face_send_var_bool(g_face, g_session_id, g_surface_id, key,
		                         jsc_value_to_boolean(jv) ? 1 : 0);
	} else if (jsc_value_is_number(jv)) {
		double d = jsc_value_to_double(jv);
		if (d == (double)(int64_t)d)
			facade_face_send_var_int(g_face, g_session_id, g_surface_id,
			                        key, (int64_t)d);
		else
			facade_face_send_var_float(g_face, g_session_id, g_surface_id,
			                          key, d);
	} else {
		char *sv = jsc_value_to_string(jv);
		facade_face_send_var_string(g_face, g_session_id, g_surface_id,
		                           key, sv ? sv : "");
		g_free(sv);
	}
	g_free(key);
}

static void on_script_message(WebKitUserContentManager *mgr,
                              WebKitJavascriptResult *js, gpointer ud)
{
	(void)mgr; (void)ud;
	JSCValue *val = webkit_javascript_result_get_js_value(js);
	if (!val || !jsc_value_is_object(val)) return;

	JSCValue *jt = jsc_value_object_get_property(val, "type");
	char *type = jt ? jsc_value_to_string(jt) : NULL;
	if (!type) return;

	if (strcmp(type, "signal") == 0)      handle_signal_msg(val);
	else if (strcmp(type, "var") == 0)    handle_var_msg(val);

	g_free(type);
}

/* ────────────────────────────────────────────────────────────────────
 *  dandy:// scheme
 * ──────────────────────────────────────────────────────────────────── */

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
	GtkWidget *dialog = gtk_file_chooser_dialog_new(
		"Open File", GTK_WINDOW(g_window), GTK_FILE_CHOOSER_ACTION_OPEN,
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

	if (n > 0 && g_face) {
		log_info("dandy: file picked %s → signal '%s'",
		         names[0], filepicker_onchange());
		facade_face_send_signal_string(g_face, g_session_id, g_surface_id,
		                               filepicker_onchange(), names[0]);
	}

	g_free(names);
	g_slist_free_full(files, g_free);
	gtk_widget_destroy(dialog);
	return TRUE;
}

/* ────────────────────────────────────────────────────────────────────
 *  Window close — veneer/flint lifecycle table
 * ──────────────────────────────────────────────────────────────────── */

static gboolean on_delete(GtkWidget *w, GdkEvent *ev, gpointer ud)
{
	(void)w; (void)ev; (void)ud;
	if (g_closing) return TRUE;

	log_info("dandy: close-request — hide-first, CMD_CLOSE");
	gtk_widget_hide(g_window);
	g_closing = 1;
	g_close_ticks = 0;
	if (g_face && facade_face_close(g_face, g_session_id, g_surface_id) < 0) {
		log_error("dandy: CMD_CLOSE send failed, forcing exit");
		gtk_main_quit();
	}
	return TRUE;
}

/* ────────────────────────────────────────────────────────────────────
 *  Event loop
 * ──────────────────────────────────────────────────────────────────── */

static gboolean ipc_poll(gpointer data)
{
	facade_face_conn_t *face = data;

	/* User-X path: we sent CMD_CLOSE and are waiting for CLOSE_ACK.
	 * The broker force-teardown path never acks (it sends CMD_CLOSE
	 * instead and on_close exits), but if the broker dies mid-handshake
	 * we would wait forever — match veneer's 5s ACK timeout. */
	if (g_closing) {
		if (++g_close_ticks > 500) {
			log_warn("dandy: close ACK timeout, forcing exit");
			gtk_main_quit();
			return G_SOURCE_REMOVE;
		}
	}

	int rc = facade_face_drain(face);
	if (rc < 0) {
		/* Any drain error is fatal — including peer death. */
		log_error("dandy: facade drain error %d, exiting", rc);
		gtk_main_quit();
		return G_SOURCE_REMOVE;
	}
	return G_SOURCE_CONTINUE;
}

static void on_doc_title(WebKitWebView *view, GParamSpec *ps, gpointer ud)
{
	(void)ps; (void)ud;
	char *title = NULL;
	g_object_get(view, "title", &title, NULL);
	if (title && g_window) {
		free(g_win_title);
		g_win_title = title;
		gtk_window_set_title(GTK_WINDOW(g_window), g_win_title);
		title = NULL;
	}
	g_free(title);
}

static void on_load_changed(WebKitWebView *view, WebKitLoadEvent ev, gpointer ud)
{
	(void)view; (void)ud;
	if (ev == WEBKIT_LOAD_FINISHED) {
		log_info("dandy: page load finished");
		g_page_ready = 1;
		replay_to_page();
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
	if (g_face)
		facade_face_close(g_face, g_session_id, g_surface_id);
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

	/* Ephemeral context — no disk cache, no cookies, no leftover state. */
	WebKitWebsiteDataManager *dm = webkit_website_data_manager_new_ephemeral();
	WebKitWebContext *ctx = webkit_web_context_new_with_website_data_manager(dm);
	webkit_web_context_register_uri_scheme(ctx, "dandy", on_scheme, NULL, NULL);

	/* Custom scheme must be local+secure or the page is treated as
	 * remote: JS bridges and same-origin asset loads get restricted. */
	WebKitSecurityManager *sec = webkit_web_context_get_security_manager(ctx);
	webkit_security_manager_register_uri_scheme_as_local(sec, "dandy");
	webkit_security_manager_register_uri_scheme_as_secure(sec, "dandy");
	webkit_security_manager_register_uri_scheme_as_cors_enabled(sec, "dandy");

	g_webview = WEBKIT_WEB_VIEW(webkit_web_view_new_with_context(ctx));
	WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(g_webview);
	webkit_user_content_manager_register_script_message_handler(ucm, "dandy");
	g_signal_connect(ucm, "script-message-received::dandy",
	                 G_CALLBACK(on_script_message), NULL);

	/* Ephemeral + locked down: JS on, everything else that can leave
	 * the page (plugins, storage, popups) off. Java/plugin setters are
	 * deprecated in this WebKit and default to off — don't call them. */
	WebKitSettings *settings = webkit_web_view_get_settings(g_webview);
	webkit_settings_set_enable_javascript(settings, TRUE);
	webkit_settings_set_javascript_can_open_windows_automatically(settings, FALSE);
	webkit_settings_set_enable_html5_local_storage(settings, FALSE);
	webkit_settings_set_enable_html5_database(settings, FALSE);

	g_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(g_window), "dandy");
	gtk_window_set_default_size(GTK_WINDOW(g_window), 800, 500);
	gtk_container_add(GTK_CONTAINER(g_window), GTK_WIDGET(g_webview));

	g_signal_connect(g_window, "delete-event", G_CALLBACK(on_delete), NULL);
	g_signal_connect(g_webview, "decide-policy", G_CALLBACK(on_decide_policy), NULL);
	g_signal_connect(g_webview, "permission-request", G_CALLBACK(on_permission), NULL);
	g_signal_connect(g_webview, "create", G_CALLBACK(on_create), NULL);
	g_signal_connect(g_webview, "notify::title", G_CALLBACK(on_doc_title), NULL);
	g_signal_connect(g_webview, "run-file-chooser",
	                 G_CALLBACK(on_run_file_chooser), NULL);
	g_signal_connect(g_webview, "load-changed", G_CALLBACK(on_load_changed), NULL);
	g_signal_connect(g_webview, "load-failed", G_CALLBACK(on_load_failed), NULL);
	/* Ctrl+wheel zoom — connect before WebKit's default so we consume it. */
	g_signal_connect(g_webview, "scroll-event", G_CALLBACK(on_scroll), NULL);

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

	gtk_widget_show_all(g_window);
	gtk_window_present(GTK_WINDOW(g_window));
	webkit_web_view_load_uri(g_webview, "dandy://dandy/index.html");
	log_info("dandy: window shown, loading page");

	gtk_main();

	tree_reset();
	vars_clear();
	free(g_last_tree);
	free(g_last_css);
	free(g_docroot);
	free(g_theme_name);
	free(g_win_title);
	facade_face_disconnect(g_face);
	log_info("dandy exiting");
	log_close();
	return 0;
}
