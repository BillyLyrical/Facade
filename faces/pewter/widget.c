/* widget.c — pewter: newt widget create / measure / place / dispatch
 *
 * newt takes coordinates at creation, so we measure the tree first and
 * then place. Box = stack; Grid = newtGrid; Window = full content rect.
 * Extra surfaces are tabs (main.c), not extra windows.
 */

#define _DEFAULT_SOURCE
#include "widget.h"
#include <facade/log.h>
#include <facade/reverse_opcodes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

/* ── terminal cell size ── */

static void term_size(int *cols, int *rows)
{
	struct winsize ws;
	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
		*cols = ws.ws_col;
		*rows = ws.ws_row;
	} else {
		*cols = 80;
		*rows = 24;
	}
}

/* ── measure ── */

typedef struct { int w, h; } Sz;

static int text_w(const char *s)
{
	return s ? (int)strlen(s) : 0;
}

/* measure needs the tree — pass via a file-local during layout */
static PewTree *g_tree;

static Sz measure_node(PewWidget *w)
{
	Sz s = { 0, 0 };
	if (!w) return s;
	if (!w->visible) return s;

	switch (w->type) {
	case WIDGET_APP:
	case WIDGET_WINDOW:
	case WIDGET_DIALOG:
	case WIDGET_BOX: {
		int horiz = 0;
		if (w->type == WIDGET_BOX) {
			const char *o = pew_get_str(w, PROP_ORIENTATION, "vertical");
			horiz = (strcmp(o, "horizontal") == 0);
		}
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			Sz cs = measure_node(c);
			if (horiz) {
				s.w += cs.w + 1;
				if (cs.h > s.h) s.h = cs.h;
			} else {
				s.h += cs.h + 1;
				if (cs.w > s.w) s.w = cs.w;
			}
		}
		if (s.w == 0) s.w = 20;
		if (s.h == 0) s.h = 1;
		break;
	}
	case WIDGET_GRID: {
		int cols = (int)pew_get_int(w, PROP_COL, 2);
		if (cols < 1) cols = 2;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			Sz cs = measure_node(c);
			if (cs.w + 1 > s.w / cols) s.w = (cs.w + 1) * cols;
			s.h += cs.h;
		}
		if (s.w == 0) s.w = 40;
		if (s.h == 0) s.h = 1;
		break;
	}
	case WIDGET_LABEL:
		s.w = text_w(pew_get_str(w, PROP_TEXT, "")) + 1;
		s.h = 1;
		break;
	case WIDGET_TITLE:
		s.w = text_w(pew_get_str(w, PROP_TEXT, "")) + 1;
		s.h = 1;
		break;
	case WIDGET_EMOJI:
		s.w = (int)pew_get_int(w, PROP_SIZE, 3);
		s.h = 1;
		break;
	case WIDGET_BUTTON:
		/* newtButton draws a 3-row box (border/text/border). Measure
		 * must match or the next sibling stacks onto the border. */
		s.w = text_w(pew_get_str(w, PROP_TEXT, "OK")) + 4;
		s.h = 3;
		break;
	case WIDGET_TOOLITEM:
		s.w = text_w(pew_get_str(w, PROP_TEXT, "")) + 3;
		s.h = 1;
		break;
	case WIDGET_CHECKBOX:
	case WIDGET_RADIO:
		s.w = text_w(pew_get_str(w, PROP_TEXT, "")) + 4;
		s.h = 1;
		break;
	case WIDGET_ENTRY:
	case WIDGET_STEPPER:
	case WIDGET_FILEPICKER:
		s.w = (int)pew_get_int(w, PROP_WIDTH, 24);
		if (s.w < 8) s.w = 8;
		s.h = 1;
		break;
	case WIDGET_SLIDER:
	case WIDGET_PROGRESSBAR:
		s.w = (int)pew_get_int(w, PROP_WIDTH, 30);
		if (s.w < 10) s.w = 10;
		s.h = 2; /* scale + value label */
		break;
	case WIDGET_COMBOBOX: {
		/* Default 1 row — a toolbar combo, not a listbox that eats
		 * the layout. PROP_ROWS widens it if the app wants a list. */
		long rows = pew_get_int(w, PROP_ROWS, 1);
		if (rows < 1) rows = 1;
		if (rows > 8) rows = 8;
		s.h = (int)rows;
		s.w = 12;
		/* widen to longest option; brochure sends comma-separated keys */
		const char *opts = pew_get_str(w, PROP_OPTIONS, NULL);
		if (opts) {
			int best = 12;
			const char *p = opts;
			while (*p) {
				const char *nl = strpbrk(p, "\n|,");
				int len = nl ? (int)(nl - p) : (int)strlen(p);
				if (len + 2 > best) best = len + 2;
				if (!nl) break;
				p = nl + 1;
			}
			s.w = best;
		}
		break;
	}
	case WIDGET_TEXTAREA:
	case WIDGET_MARKDOWN:
	case WIDGET_SCROLLEDVIEWPORT: {
		s.w = (int)pew_get_int(w, PROP_WIDTH, 40);
		s.h = (int)pew_get_int(w, PROP_ROWS, 6);
		if (s.h < 2) s.h = 2;
		break;
	}
	case WIDGET_NOTEBOOK: {
		s.w = 40;
		s.h = 6;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			Sz cs = measure_node(c);
			if (cs.w + 2 > s.w) s.w = cs.w + 2;
			if (cs.h + 1 > s.h) s.h = cs.h + 1;
		}
		break;
	}
	case WIDGET_SEPARATOR:
		s.w = 30;
		s.h = 1;
		break;
	case WIDGET_IMAGE:
		s.w = text_w(pew_get_str(w, PROP_NAME, "img")) + 8;
		s.h = 3;
		break;
	case WIDGET_LINK:
		/* newtButton — 3 rows like WIDGET_BUTTON. */
		s.w = text_w(pew_get_str(w, PROP_TEXT, "link")) + 1;
		s.h = 3;
		break;
	case WIDGET_EXPANDER: {
		s.w = text_w(pew_get_str(w, PROP_TEXT, "…")) + 4;
		/* Header is a newtButton (3 rows) plus child stack. */
		s.h = 3;
		if (pew_get_bool(w, PROP_EXPANDED, 1)) {
			for (int i = 0; i < w->child_count; i++) {
				PewWidget *c = pew_find(g_tree, w->children[i]);
				Sz cs = measure_node(c);
				s.h += cs.h;
				if (cs.w > s.w) s.w = cs.w;
			}
		}
		break;
	}
	case WIDGET_HSPACER:
		s.w = 3;
		s.h = 1;
		break;
	case WIDGET_VSPACER:
		s.w = 1;
		s.h = 2;
		break;
	case WIDGET_STATUSBAR:
		s.w = 40;
		s.h = 1;
		break;
	case WIDGET_MENUBAR:
	case WIDGET_TOOLBAR: {
		s.h = 1;
		s.w = 0;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			Sz cs = measure_node(c);
			s.w += cs.w + 1;
		}
		if (s.w == 0) s.w = 20;
		break;
	}
	case WIDGET_MENU:
	case WIDGET_MENUITEM:
		s.w = text_w(pew_get_str(w, PROP_TEXT, "")) + 2;
		s.h = 1;
		break;
	default:
		s.w = 10;
		s.h = 1;
		break;
	}
	return s;
}

/* ── send helpers (main.c) ── */

void pew_signal_str(PewSurface *surf, const char *name, const char *val)
{
	if (!surf || !g_face || !name) return;
	log_info("pewter: send signal '%s' val='%s' s%u/%u",
	         name, val ? val : "", surf->session_id, surf->id);
	facade_face_send_signal_string(g_face, surf->session_id, surf->id, name, val);
}

void pew_var_str(PewSurface *surf, const char *var, const char *val)
{
	if (!surf || !g_face || !var) return;
	facade_face_send_var_string(g_face, surf->session_id, surf->id, var, val);
}

/* Weak-ish hook: main.c owns the form. Only expander/tab/geometry need it. */
static void (*g_redraw_cb)(void);
void pew_on_redraw(void (*fn)(void)) { g_redraw_cb = fn; }
void pew_request_redraw(void) { if (g_redraw_cb) g_redraw_cb(); }

/* ── activation: form exit → which component ── */

/* Look up the PewWidget that owns this newt component. */
PewWidget *pew_widget_for_co(PewTree *tree, newtComponent co)
{
	if (!tree || !co) return NULL;
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].co == co)
			return &tree->widgets[i];
	return NULL;
}

/* Open a URL without a shell. Double-fork so the grandchild is reparented
 * and we never leave a zombie (same effect as the old `xdg-open … &`).
 * Tricky: single-quote wrapping in a system() string does not survive a
 * quote in the URI — argv only. */
static void open_uri_detached(const char *uri)
{
	pid_t pid = fork();
	if (pid < 0) return;
	if (pid == 0) {
		pid_t g = fork();
		if (g < 0) _exit(127);
		if (g > 0) _exit(0);
		int n = open("/dev/null", O_RDWR);
		if (n >= 0) {
			dup2(n, STDIN_FILENO);
			dup2(n, STDOUT_FILENO);
			dup2(n, STDERR_FILENO);
			if (n > 2) close(n);
		}
		char *argv[] = { "xdg-open", (char *)uri, NULL };
		execvp(argv[0], argv);
		_exit(127);
	}
	waitpid(pid, NULL, 0);
}

/* File-local surface used while handling a form-exit activation. */
static PewSurface *g_active_surface;

void widget_set_active_surface(PewSurface *s)
{
	g_active_surface = s;
}

PewSurface *widget_active_surface(void)
{
	return g_active_surface;
}

/* Called from main when newtFormRun returns a COMPONENT. */
void widget_activate(newtComponent co)
{
	PewSurface *surf = g_active_surface;
	if (!surf) return;
	PewWidget *w = pew_widget_for_co(&surf->tree, co);
	if (!w) return;

	const char *sig = pew_get_str(w, PROP_ONCLICK, NULL);
	if (!sig)
		sig = pew_get_str(w, PROP_ONCHANGE, NULL);

	if (w->type == WIDGET_CHECKBOX) {
		char v = newtCheckboxGetValue(w->co);
		pew_set_bool(w, PROP_CHECKED, v == '*');
		if (sig) pew_signal_str(surf, sig, v == '*' ? "true" : "false");
		PewBind *b = w->bind_count ? &w->binds[0] : NULL;
		if (b) pew_var_str(surf, b->var, v == '*' ? "true" : "false");
		return;
	}
	if (w->type == WIDGET_RADIO) {
		if (sig) pew_signal_str(surf, sig, pew_get_str(w, PROP_TEXT, ""));
		return;
	}
	if (w->type == WIDGET_ENTRY || w->type == WIDGET_STEPPER ||
	    w->type == WIDGET_FILEPICKER) {
		char *val = newtEntryGetValue(w->co);
		const char *mode = pew_get_str(w, PROP_SEND_MODE, "enter");
		if (sig && mode && strcmp(mode, "change") != 0)
			pew_signal_str(surf, sig, val ? val : "");
		if (w->bind_count)
			pew_var_str(surf, w->binds[0].var, val ? val : "");
		return;
	}
	if (w->type == WIDGET_LINK) {
		const char *uri = pew_get_str(w, PROP_TARGET_URL, NULL);
		if (uri && *uri)
			open_uri_detached(uri);
		return;
	}
	if (w->type == WIDGET_EXPANDER) {
		uint8_t ex = !pew_get_bool(w, PROP_EXPANDED, 1);
		pew_set_bool(w, PROP_EXPANDED, ex);
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(&surf->tree, w->children[i]);
			if (c) c->visible = ex;
		}
		if (sig) pew_signal_str(surf, sig, ex ? "true" : "false");
		pew_request_redraw();
		return;
	}
	if (w->type == WIDGET_COMBOBOX) {
		/* Send the selected entry text (the key the app put in options),
		 * not PROP_VALUE. Data is the entry index — look the text up. */
		void *d = w->co ? newtListboxGetCurrent(w->co) : NULL;
		int idx = d ? (int)(uintptr_t)d : -1;
		char *text = NULL;
		if (idx >= 0 && w->co)
			newtListboxGetEntry(w->co, idx, &text, NULL);
		const char *val = text ? text : pew_get_str(w, PROP_SELECTED, "");
		pew_set_str(w, PROP_SELECTED, val);
		if (sig) pew_signal_str(surf, sig, val);
		return;
	}
	if (sig)
		pew_signal_str(surf, sig, pew_get_str(w, PROP_VALUE, NULL));
}

/* ── create + place ── */

typedef struct {
	PewCtx *ctx;
	newtComponent form;
	int x0, y0, x1, y1; /* content rect */
} PlaceCtx;

static void place_node(PlaceCtx *pc, PewWidget *w, int x, int y, int avail_w);

static void add(PlaceCtx *pc, PewWidget *w, newtComponent co)
{
	if (!co) return;
	w->co = co;
	newtFormAddComponent(pc->form, co);
}

static void place_node(PlaceCtx *pc, PewWidget *w, int x, int y, int avail_w)
{
	if (!w || !w->visible) return;
	PewCtx *ctx = pc->ctx;
	(void)ctx;

	switch (w->type) {
	case WIDGET_APP:
	case WIDGET_WINDOW:
	case WIDGET_DIALOG:
	case WIDGET_BOX: {
		int horiz = 0;
		if (w->type == WIDGET_BOX) {
			const char *o = pew_get_str(w, PROP_ORIENTATION, "vertical");
			horiz = (strcmp(o, "horizontal") == 0);
		}
		int cx = x, cy = y;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			if (!c || !c->visible) continue;
			Sz cs = measure_node(c);
			if (horiz) {
				place_node(pc, c, cx, cy, cs.w);
				cx += cs.w + 1;
			} else {
				place_node(pc, c, cx, cy, avail_w > 0 ? avail_w : cs.w);
				cy += cs.h + 1;
			}
		}
		w->x = x; w->y = y;
		break;
	}
	case WIDGET_GRID: {
		int cols = (int)pew_get_int(w, PROP_COL, 2);
		if (cols < 1) cols = 2;
		int cell_w = avail_w > 0 ? avail_w / cols : 20;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			if (!c || !c->visible) continue;
			int r = (int)pew_get_int(c, PROP_ROW, i / cols);
			int col = (int)pew_get_int(c, PROP_COL, i % cols);
			place_node(pc, c, x + col * cell_w, y + r, cell_w);
		}
		break;
	}
	case WIDGET_LABEL:
		w->x = x; w->y = y;
		add(pc, w, newtLabel(x, y, pew_get_str(w, PROP_TEXT, "")));
		break;
	case WIDGET_TITLE: {
		w->x = x; w->y = y;
		char buf[PEW_MAX_STR + 8];
		snprintf(buf, sizeof buf, "%s", pew_get_str(w, PROP_TEXT, ""));
		add(pc, w, newtLabel(x, y, buf));
		break;
	}
	case WIDGET_EMOJI:
		w->x = x; w->y = y;
		add(pc, w, newtLabel(x, y, pew_get_str(w, PROP_CHAR, "*")));
		break;
	case WIDGET_BUTTON:
		w->x = x; w->y = y;
		/* newtButton (not compact): Enter/Space exits formRun as
		 * NEWT_EXIT_COMPONENT — compact is visually denser but we want
		 * the obvious activation affordance. */
		add(pc, w, newtButton(x, y, pew_get_str(w, PROP_TEXT, "OK")));
		break;
	case WIDGET_TOOLITEM:
		w->x = x; w->y = y;
		add(pc, w, newtCompactButton(x, y, pew_get_str(w, PROP_TEXT, "")));
		break;
	case WIDGET_CHECKBOX: {
		w->x = x; w->y = y;
		char *res = calloc(1, 1);
		char init = pew_get_bool(w, PROP_CHECKED, 0) ? '*' : ' ';
		if (res) *res = init;
		add(pc, w, newtCheckbox(x, y, pew_get_str(w, PROP_TEXT, ""), init,
		                        NULL, res));
		break;
	}
	case WIDGET_RADIO: {
		w->x = x; w->y = y;
		/* Chain: previous sibling radio in the same parent. */
		newtComponent prev = NULL;
		/* caller doesn't give parent; use the last created radio on form
		 * via a simple scan of tree order. */
		for (int i = 0; i < g_tree->count; i++) {
			PewWidget *r = &g_tree->widgets[i];
			if (r == w) break;
			if (r->type == WIDGET_RADIO && r->co)
				prev = r->co;
		}
		int is_def = pew_get_bool(w, PROP_SELECTED, 0) ? 1 : 0;
		add(pc, w, newtRadiobutton(x, y, pew_get_str(w, PROP_TEXT, ""),
		                          is_def, prev));
		break;
	}
	case WIDGET_ENTRY: {
		w->x = x; w->y = y;
		int width = (int)pew_get_int(w, PROP_WIDTH, 24);
		int flags = 0;
		if (pew_get_bool(w, PROP_PASSWORD, 0)) flags |= NEWT_FLAG_PASSWORD;
		const char *init = pew_get_str(w, PROP_TEXT, "");
		if (!*init) init = pew_get_str(w, PROP_PLACEHOLDER, "");
		add(pc, w, newtEntry(x, y, init, width, NULL, flags));
		break;
	}
	case WIDGET_STEPPER: {
		w->x = x; w->y = y;
		char buf[32];
		snprintf(buf, sizeof buf, "%lld",
		         (long long)pew_get_int(w, PROP_VALUE, 0));
		add(pc, w, newtEntry(x, y, buf, 10, NULL, 0));
		break;
	}
	case WIDGET_FILEPICKER: {
		w->x = x; w->y = y;
		int width = (int)pew_get_int(w, PROP_WIDTH, 24);
		add(pc, w, newtEntry(x, y, pew_get_str(w, PROP_TEXT, ""), width,
		                    NULL, 0));
		break;
	}
	case WIDGET_SLIDER: {
		w->x = x; w->y = y;
		long long min = pew_get_int(w, PROP_MIN, 0);
		long long max = pew_get_int(w, PROP_MAX, 100);
		long long val = pew_get_int(w, PROP_VALUE, min);
		if (max <= min) max = min + 100;
		newtComponent sc = newtScale(x, y, avail_w > 0 ? avail_w : 30,
		                             (unsigned long long)(max - min));
		newtScaleSet(sc, (unsigned long long)(val - min));
		w->co = sc;
		newtFormAddComponent(pc->form, sc);
		char buf[32];
		snprintf(buf, sizeof buf, "%lld", (long long)val);
		newtFormAddComponent(pc->form, newtLabel(x, y + 1, buf));
		break;
	}
	case WIDGET_PROGRESSBAR: {
		w->x = x; w->y = y;
		long long val = pew_get_int(w, PROP_VALUE, 0);
		long long max = pew_get_int(w, PROP_MAX, 100);
		if (max <= 0) max = 100;
		newtComponent sc = newtScale(x, y, avail_w > 0 ? avail_w : 30,
		                             (unsigned long long)max);
		newtScaleSet(sc, (unsigned long long)val);
		newtEntrySetFlags(sc, NEWT_FLAG_DISABLED, NEWT_FLAGS_SET);
		w->co = sc;
		newtFormAddComponent(pc->form, sc);
		break;
	}
	case WIDGET_COMBOBOX: {
		w->x = x; w->y = y;
		long rows = pew_get_int(w, PROP_ROWS, 1);
		if (rows < 1) rows = 1;
		if (rows > 8) rows = 8;
		newtComponent lb = newtListbox(x, y, (int)rows, 0);
		const char *opts = pew_get_str(w, PROP_OPTIONS, NULL);
		/* Brochure sends comma-separated keys; also accept newline/pipe.
		 * Data = entry index (stable) — never strtok'd stack pointers.
		 * Heap copy: option lists can exceed PEW_MAX_STR. */
		char *tmp = opts ? strdup(opts) : NULL;
		if (tmp) {
			int i = 0;
			char *save = NULL;
			for (char *tok = strtok_r(tmp, "\n|,", &save); tok;
			     tok = strtok_r(NULL, "\n|,", &save)) {
				newtListboxAppendEntry(lb, tok, (void *)(uintptr_t)i);
				i++;
			}
			free(tmp);
		}
		const char *sel = pew_get_str(w, PROP_SELECTED, NULL);
		if (sel && *sel && opts) {
			tmp = strdup(opts);
			if (tmp) {
				int i = 0;
				char *save = NULL;
				for (char *tok = strtok_r(tmp, "\n|,", &save); tok;
				     tok = strtok_r(NULL, "\n|,", &save)) {
					if (strcmp(tok, sel) == 0) {
						newtListboxSetCurrent(lb, i);
						break;
					}
					i++;
				}
				free(tmp);
			}
		}
		add(pc, w, lb);
		break;
	}
	case WIDGET_TEXTAREA: {
		w->x = x; w->y = y;
		int width = (int)pew_get_int(w, PROP_WIDTH, 40);
		int height = (int)pew_get_int(w, PROP_ROWS, 6);
		int flags = NEWT_FLAG_SCROLL;
		add(pc, w, newtTextbox(x, y, width, height, flags));
		const char *text = pew_get_str(w, PROP_TEXT, NULL);
		if (text && w->co) newtTextboxSetText(w->co, (char *)text);
		break;
	}
	case WIDGET_MARKDOWN: {
		w->x = x; w->y = y;
		/* Fill the remaining content rect unless the app pinned size.
		 * Brochure's doc pane must not stay at the 40×6 default. */
		int width = avail_w > 0 ? avail_w : (int)pew_get_int(w, PROP_WIDTH, 40);
		int height;
		if (pew_get_prop(w, PROP_ROWS))
			height = (int)pew_get_int(w, PROP_ROWS, 6);
		else
			height = pc->y1 - y;
		if (height < 2) height = 2;
		if (width < 8) width = 8;
		const char *src = pew_get_str(w, PROP_TEXT, "");
		int tw = width, th = height;
		char *flowed = newtReflowText((char *)src, width, 0, 0, &tw, &th);
		newtComponent tb = newtTextbox(x, y, width, height, NEWT_FLAG_SCROLL);
		if (flowed) {
			newtTextboxSetText(tb, flowed);
			free(flowed);
		} else {
			newtTextboxSetText(tb, (char *)src);
		}
		add(pc, w, tb);
		break;
	}
	case WIDGET_SCROLLEDVIEWPORT: {
		/* Treat as a bordered textbox host for its first text-ish child. */
		w->x = x; w->y = y;
		int width = (int)pew_get_int(w, PROP_WIDTH, 40);
		int height = (int)pew_get_int(w, PROP_HEIGHT, 6);
		add(pc, w, newtTextbox(x, y, width, height,
		                       NEWT_FLAG_SCROLL | NEWT_FLAG_BORDER));
		int cy = y;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			if (!c || !c->visible) continue;
			place_node(pc, c, x + 1, cy, width - 2);
			Sz cs = measure_node(c);
			cy += cs.h;
		}
		break;
	}
	case WIDGET_NOTEBOOK: {
		/* Tab labels as a row; body = selected child (first visible). */
		w->x = x; w->y = y;
		int cx = x;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			if (!c) continue;
			const char *t = pew_get_str(c, PROP_TITLE,
			                            pew_get_str(c, PROP_TEXT, "tab"));
			char buf[64];
			snprintf(buf, sizeof buf, "[%s]", t);
			newtFormAddComponent(pc->form, newtLabel(cx, y, buf));
			cx += (int)strlen(buf) + 1;
		}
		/* First child body below the tab row. */
		if (w->child_count > 0) {
			PewWidget *body = pew_find(g_tree, w->children[0]);
			if (body && body->visible)
				place_node(pc, body, x, y + 1, avail_w);
		}
		break;
	}
	case WIDGET_SEPARATOR: {
		w->x = x; w->y = y;
		int width = avail_w > 0 ? avail_w : 30;
		char line[PEW_MAX_STR];
		int n = width < PEW_MAX_STR - 1 ? width : PEW_MAX_STR - 1;
		for (int i = 0; i < n; i++) line[i] = '-';
		line[n] = '\0';
		add(pc, w, newtLabel(x, y, line));
		break;
	}
	case WIDGET_IMAGE:
		w->x = x; w->y = y;
		{
			char buf[PEW_MAX_STR + 8];
			snprintf(buf, sizeof buf, "[%s]",
			         pew_get_str(w, PROP_NAME, pew_get_str(w, PROP_TEXT, "img")));
			add(pc, w, newtLabel(x, y, buf));
		}
		break;
	case WIDGET_LINK:
		w->x = x; w->y = y;
		{
			char buf[PEW_MAX_STR + 8];
			snprintf(buf, sizeof buf, "%s",
			         pew_get_str(w, PROP_TEXT, "link"));
			add(pc, w, newtButton(x, y, buf));
		}
		break;
	case WIDGET_EXPANDER: {
		w->x = x; w->y = y;
		char buf[PEW_MAX_STR + 8];
		snprintf(buf, sizeof buf, "%s %s",
		         pew_get_bool(w, PROP_EXPANDED, 1) ? "[-]" : "[+]",
		         pew_get_str(w, PROP_TEXT, ""));
		add(pc, w, newtButton(x, y, buf));
		if (pew_get_bool(w, PROP_EXPANDED, 1)) {
			/* Skip the 3-row button header. */
			int cy = y + 3;
			for (int i = 0; i < w->child_count; i++) {
				PewWidget *c = pew_find(g_tree, w->children[i]);
				if (!c || !c->visible) continue;
				place_node(pc, c, x + 1, cy, avail_w > 0 ? avail_w - 1 : 20);
				Sz cs = measure_node(c);
				cy += cs.h;
			}
		}
		break;
	}
	case WIDGET_HSPACER:
		w->x = x; w->y = y;
		add(pc, w, newtLabel(x, y, ""));
		break;
	case WIDGET_VSPACER:
		w->x = x; w->y = y;
		add(pc, w, newtLabel(x, y, ""));
		break;
	case WIDGET_STATUSBAR:
		w->x = x; w->y = y;
		add(pc, w, newtLabel(x, y, pew_get_str(w, PROP_TEXT, "")));
		break;
	case WIDGET_TOOLBAR:
	case WIDGET_MENUBAR: {
		w->x = x; w->y = y;
		int cx = x;
		for (int i = 0; i < w->child_count; i++) {
			PewWidget *c = pew_find(g_tree, w->children[i]);
			if (!c || !c->visible) continue;
			place_node(pc, c, cx, y, avail_w);
			Sz cs = measure_node(c);
			cx += cs.w + 1;
		}
		break;
	}
	case WIDGET_MENU:
	case WIDGET_MENUITEM:
		w->x = x; w->y = y;
		add(pc, w, newtCompactButton(x, y, pew_get_str(w, PROP_TEXT, "")));
		break;
	case WIDGET_VAR:
		/* parser-only */
		break;
	default:
		log_warn("pewter: no place for widget type %d (%s)", w->type,
		         widget_name(w->type));
		break;
	}
}

/* ── public build / teardown / var ── */

void widget_teardown(PewSurface *surf)
{
	if (!surf) return;
	for (int i = 0; i < surf->tree.count; i++)
		surf->tree.widgets[i].co = NULL;
}

void widget_build_tree(PewCtx *ctx, newtComponent form)
{
	if (!ctx || !ctx->surface) return;
	g_tree = &ctx->surface->tree;
	g_active_surface = ctx->surface;

	PewWidget *root = pew_find(g_tree, g_tree->root_id);
	if (!root) {
		log_error("pewter: root widget missing on surface %u", ctx->surface_id);
		return;
	}

	int cols = 80, rows = 24;
	term_size(&cols, &rows);
	/* Row 0 = tab strip (if >1 surface), last row = help line. */
	PlaceCtx pc = {
		.ctx = ctx,
		.form = form,
		.x0 = 0,
		.y0 = 1,
		.x1 = cols,
		.y1 = rows - 1,
	};

	log_info("pewter: build surface %u root=%u type=%d cells=%dx%d",
	         ctx->surface_id, root->id, root->type, cols, rows);
	for (int i = 0; i < g_tree->count; i++) {
		PewWidget *w = &g_tree->widgets[i];
		log_info("pewter:  node %u type=%s (%d) text='%s' binds=%d vis=%d",
		         w->id, widget_name(w->type), w->type,
		         pew_get_str(w, PROP_TEXT, ""), w->bind_count, w->visible);
	}

	if (root->type == WIDGET_APP) {
		int y = pc.y0;
		for (int i = 0; i < root->child_count; i++) {
			PewWidget *c = pew_find(g_tree, root->children[i]);
			if (!c) continue;
			if (c->type == WIDGET_WINDOW || c->type == WIDGET_DIALOG ||
			    c->type == WIDGET_BOX) {
				place_node(&pc, c, pc.x0, y, cols);
				Sz cs = measure_node(c);
				y += cs.h + 1;
			} else {
				place_node(&pc, c, pc.x0, y, cols);
				Sz cs = measure_node(c);
				y += cs.h + 1;
			}
		}
	} else if (root->type == WIDGET_WINDOW || root->type == WIDGET_DIALOG) {
		place_node(&pc, root, pc.x0, pc.y0, cols);
	} else {
		place_node(&pc, root, pc.x0, pc.y0, cols);
	}

	/* Window title drives the tab label. */
	const char *title = pew_get_str(root, PROP_TITLE, NULL);
	if (!title && root->child_count > 0) {
		PewWidget *c = pew_find(g_tree, root->children[0]);
		if (c) title = pew_get_str(c, PROP_TITLE, NULL);
	}
	snprintf(ctx->surface->title, sizeof ctx->surface->title, "%s",
	         title && *title ? title : "surface");

	for (int i = 0; i < g_tree->count; i++) {
		PewWidget *w = &g_tree->widgets[i];
		log_info("pewter:  placed node %u type=%s (%d) at %d,%d",
		         w->id, widget_name(w->type), w->type, w->x, w->y);
	}
	log_info("pewter: surface %u placed", ctx->surface_id);
}

void widget_apply_var(PewSurface *surf, const char *var, uint8_t type,
                      const void *val, uint16_t len)
{
	if (!surf || !var) return;
	int32_t pkey = 0;
	PewWidget *w = pew_find_bound(&surf->tree, var, &pkey);
	if (!w) return;

	switch (type) {
	case TAG_STRING:
		pew_set_str_n(w, pkey, val, len);
		break;
	case TAG_INT:
		if (val && len >= 8) pew_set_int(w, pkey, *(const int64_t *)val);
		else if (val && len >= 4) pew_set_int(w, pkey, *(const int32_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= 8) pew_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val) pew_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	default: {
		/* TAG_STRING variants from wire — length-prefixed, not C strings */
		if (val) pew_set_str_n(w, pkey, val, len);
		break;
	}
	}
	widget_refresh(w);
}

void widget_refresh(PewWidget *w)
{
	if (!w || !w->co) return;
	g_suppress_sig = 1;
	switch (w->type) {
	case WIDGET_LABEL:
	case WIDGET_TITLE:
		newtLabelSetText(w->co, pew_get_str(w, PROP_TEXT, ""));
		break;
	case WIDGET_ENTRY:
	case WIDGET_STEPPER:
	case WIDGET_FILEPICKER:
		newtEntrySet(w->co, pew_get_str(w, PROP_TEXT,
		                                pew_get_str(w, PROP_VALUE, "")), 1);
		break;
	case WIDGET_TEXTAREA:
	case WIDGET_MARKDOWN:
		newtTextboxSetText(w->co, (char *)pew_get_str(w, PROP_TEXT, ""));
		break;
	case WIDGET_CHECKBOX:
		newtCheckboxSetValue(w->co, pew_get_bool(w, PROP_CHECKED, 0) ? '*' : ' ');
		break;
	case WIDGET_SLIDER:
	case WIDGET_PROGRESSBAR:
		newtScaleSet(w->co, (unsigned long long)pew_get_int(w, PROP_VALUE, 0));
		break;
	case WIDGET_COMBOBOX: {
		/* Options are live (docs var) — rebuild entries, then select.
		 * Keys are entry indices; match SELECTED against the text. */
		const char *opts = pew_get_str(w, PROP_OPTIONS, NULL);
		newtListboxClear(w->co);
		int sel_idx = -1;
		const char *sel = pew_get_str(w, PROP_SELECTED, NULL);
		char *tmp = opts ? strdup(opts) : NULL;
		if (tmp) {
			int i = 0;
			char *save = NULL;
			for (char *tok = strtok_r(tmp, "\n|,", &save); tok;
			     tok = strtok_r(NULL, "\n|,", &save)) {
				newtListboxAppendEntry(w->co, tok, (void *)(uintptr_t)i);
				if (sel && strcmp(tok, sel) == 0) sel_idx = i;
				i++;
			}
			free(tmp);
		}
		if (sel_idx >= 0)
			newtListboxSetCurrent(w->co, sel_idx);
		break;
	}
	default:
		break;
	}
	g_suppress_sig = 0;
	newtRefresh();
}
