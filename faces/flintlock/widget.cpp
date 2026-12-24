/* widget.cpp — FLTK widget creation dispatch (veneer parity) */
#include "widget.h"
#include "flintlock.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Flex.H>
#include <FL/Fl_Grid.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Help_View.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Input_.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/Fl_Menu_Button.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Progress.H>
#include <FL/Fl_Radio_Round_Button.H>
#include <FL/Fl_Scroll.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Shared_Image.H>
#include <FL/Fl_Slider.H>
#include <FL/Fl_Spinner.H>
#include <FL/Fl_Tabs.H>
#include <FL/Fl_Text_Editor.H>
#include <FL/Fl_Toggle_Button.H>
#include <FL/Fl_Value_Slider.H>
#include <FL/fl_ask.H>
#include <FL/filename.H>

#include <cmark.h>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include <facade/log.h>
}

static Fl_Widget *widget_build(FlintlockWidget *w, FlintlockCtx *ctx);

/* ── Bluesteel (light): paint at birth. facade-kv may override later. ── */
static Fl_Color bluesteel(uint32_t rgb)
{
	return (Fl_Color)fl_rgb_color((uchar)((rgb >> 16) & 0xff),
	                              (uchar)((rgb >> 8) & 0xff),
	                              (uchar)(rgb & 0xff));
}

static void paint_button(Fl_Widget *b)
{
	b->box(FL_THIN_UP_BOX);
	b->color(bluesteel(FLINTLOCK_COL_STEEL_HI));
	b->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	b->selection_color(bluesteel(FLINTLOCK_COL_BRASS));
}

static void paint_field(Fl_Widget *f)
{
	f->color(bluesteel(FLINTLOCK_COL_SURFACE));
	f->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	f->selection_color(bluesteel(FLINTLOCK_COL_STEEL_HI));
	if (auto *in = dynamic_cast<Fl_Input_ *>(f)) {
		in->textcolor(bluesteel(FLINTLOCK_COL_TEXT));
		in->cursor_color(bluesteel(FLINTLOCK_COL_TEXT));
	}
}

/* Heap callback context — owned by the Fl_Widget via auto_free.
 * Never point callbacks at stack FlintlockCtx (rebuild frees it). */
struct FlintlockCb : Fl_Callback_User_Data {
	facade_face_conn_t *face = nullptr;
	uint16_t session_id = 0;
	uint16_t surface_id = 0;
	uint32_t node_id = 0;
	std::string sig;
	bool suppress = false;
	/* filepicker */
	std::string filter;
	int mode = 0;
	/* expander body */
	Fl_Widget *body = nullptr;
};

static FlintlockCb *make_cb(FlintlockCtx *ctx, uint32_t node_id, const char *sig) {
	auto *cb = new FlintlockCb();
	cb->face = ctx->face;
	cb->session_id = ctx->session_id;
	cb->surface_id = ctx->surface_id;
	cb->node_id = node_id;
	if (sig) cb->sig = sig;
	return cb;
}

void flintlock_choice_suppress(void *fl_widget, int on) {
	auto *w = static_cast<Fl_Widget *>(fl_widget);
	if (!w) return;
	auto *cb = static_cast<FlintlockCb *>(w->user_data());
	/* Only Fl_Choice with onchange carries FlintlockCb* — user_data() otherwise. */
	if (cb) cb->suppress = on != 0;
}

static void send_sig(FlintlockCb *cb, const char *val) {
	if (!cb || !cb->face || cb->suppress) return;
	if (cb->sig.empty()) return;
	facade_face_send_signal_string(cb->face, cb->session_id, cb->surface_id,
	                               cb->sig.c_str(), val);
}

/* --- generic callbacks --- */

static void cb_click(Fl_Widget *, void *ud) {
	send_sig(static_cast<FlintlockCb *>(ud), nullptr);
}

static void cb_changed(Fl_Widget *w, void *ud) {
	auto *cb = static_cast<FlintlockCb *>(ud);
	if (!cb || cb->suppress) return;
	if (auto *in = dynamic_cast<Fl_Input *>(w))
		send_sig(cb, in->value());
	else if (auto *sp = dynamic_cast<Fl_Spinner *>(w)) {
		char buf[64];
		snprintf(buf, sizeof(buf), "%g", sp->value());
		send_sig(cb, buf);
	} else if (auto *vs = dynamic_cast<Fl_Value_Slider *>(w)) {
		char buf[64];
		snprintf(buf, sizeof(buf), "%g", vs->value());
		send_sig(cb, buf);
	} else if (auto *sl = dynamic_cast<Fl_Slider *>(w)) {
		char buf[64];
		snprintf(buf, sizeof(buf), "%g", sl->value());
		send_sig(cb, buf);
	} else if (auto *ck = dynamic_cast<Fl_Check_Button *>(w))
		send_sig(cb, ck->value() ? "true" : "false");
	else if (auto *ch = dynamic_cast<Fl_Choice *>(w)) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%d", ch->value());
		send_sig(cb, buf);
	} else if (auto *tb = dynamic_cast<Fl_Toggle_Button *>(w))
		send_sig(cb, tb->value() ? "true" : "false");
}

static void cb_entry_enter(Fl_Widget *w, void *ud) {
	auto *in = static_cast<Fl_Input *>(w);
	auto *cb = static_cast<FlintlockCb *>(ud);
	if (cb && !cb->suppress) send_sig(cb, in->value());
}

static void cb_link(Fl_Widget *, void *ud) {
	auto *cb = static_cast<FlintlockCb *>(ud);
	/* sig holds target_url for links — open URI, no facade signal required */
	if (cb && !cb->sig.empty())
		fl_open_uri(cb->sig.c_str());
}

static void cb_filepicker(Fl_Widget *, void *ud) {
	auto *cb = static_cast<FlintlockCb *>(ud);
	if (!cb || !cb->face) return;

	Fl_Native_File_Chooser chooser;
	if (cb->mode == 1) {
		chooser.title("Save File");
		chooser.type(Fl_Native_File_Chooser::BROWSE_SAVE_FILE);
	} else if (cb->mode == 2) {
		chooser.title("Select Folder");
		chooser.type(Fl_Native_File_Chooser::BROWSE_DIRECTORY);
	} else {
		chooser.title("Open File");
		chooser.type(Fl_Native_File_Chooser::BROWSE_FILE);
	}
	if (!cb->filter.empty()) {
		std::string f = cb->filter;
		/* Gtk-style "*.ext" → "Text\t*.txt" style single pattern */
		if (f[0] != '*') f = "*" + f;
		chooser.filter(f.c_str());
	}
	if (chooser.show() == 0 && chooser.filename()) {
		send_sig(cb, chooser.filename());
	}
}

static void cb_expander(Fl_Widget *w, void *ud) {
	auto *cb = static_cast<FlintlockCb *>(ud);
	auto *tb = static_cast<Fl_Toggle_Button *>(w);
	if (!cb || !tb) return;
	if (cb->body) {
		if (tb->value()) cb->body->show();
		else cb->body->hide();
	}
	send_sig(cb, tb->value() ? "true" : "false");
}

/* main.cpp owns the close-once state machine; hide-first here. */
extern void flintlock_note_user_close(uint16_t session_id, uint16_t sid);

static void cb_window_close2(Fl_Widget *w, void *ud) {
	auto *surf = static_cast<FlintlockSurface *>(ud);
	w->hide();
	if (!surf || !surf->face) return;
	flintlock_note_user_close(surf->session_id, surf->id);
	facade_face_close(surf->face, surf->session_id, surf->id);
}

/* --- helpers --- */

static bool is_passthrough(int32_t t) {
	return t == WIDGET_APP || t == WIDGET_VAR || t == WIDGET_BLUEPRINT ||
	       t == WIDGET_MACRO || t == WIDGET_END || t == WIDGET_ERROR;
}

static void build_children(FlintlockWidget *w, Fl_Group *container, FlintlockCtx *ctx) {
	container->begin();
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw) continue;
		if (is_passthrough(cw->type)) {
			build_children(cw, container, ctx);
			continue;
		}
		Fl_Widget *child = widget_build(cw, ctx);
		if (child) cw->fl = reinterpret_cast<FlintlockWidgetFl *>(child);
	}
	container->end();
}

/* --- property jump table (shared traits) --- */

static void apply_common(FlintlockWidget *w, Fl_Widget *fl) {
	const char *tooltip = flintlock_get_str(w, PROP_TOOLTIP, nullptr);
	if (tooltip) fl->tooltip(tooltip);

	int64_t width = flintlock_get_int(w, PROP_WIDTH, 0);
	int64_t height = flintlock_get_int(w, PROP_HEIGHT, 0);
	if (width > 0 || height > 0) {
		/* fixed size for flex children when both known */
		if (width > 0 && height > 0 && fl->parent()) {
			/* applied after insert by callers that care */
		}
	}
}

static void apply_label_style(FlintlockWidget *w, Fl_Widget *fl) {
	if (flintlock_get_bool(w, PROP_BOLD, 0))
		fl->labelfont(fl->labelfont() | FL_BOLD);
	if (flintlock_get_bool(w, PROP_ITALIC, 0))
		fl->labelfont(fl->labelfont() | FL_ITALIC);
	/* strikethrough / underline / muted: no direct FLTK label flags —
	 * approximate muted with color; others left for stylesheet pass */
	if (flintlock_get_bool(w, PROP_MUTED, 0))
		fl->labelcolor(fl_darker(fl->labelcolor()));
	const char *heft = flintlock_get_str(w, PROP_HEFT, nullptr);
	if (heft) {
		Fl_Fontsize base = fl->labelsize();
		if (strcmp(heft, "small") == 0) fl->labelsize((Fl_Fontsize)(base * 0.8));
		else if (strcmp(heft, "large") == 0) fl->labelsize((Fl_Fontsize)(base * 1.2));
	}
	const char *colour = flintlock_get_str(w, PROP_COLOUR, nullptr);
	if (colour && colour[0] == '#') {
		Fl_Color c = (Fl_Color)fl_rgb_color(
		    (uchar)strtol(colour + 1, nullptr, 16),
		    (uchar)strtol(colour + 3, nullptr, 16),
		    (uchar)strtol(colour + 5, nullptr, 16));
		fl->labelcolor(c);
	}

	/* align("center") etc. — same map as veneer ph_align */
	const char *align = flintlock_get_str(w, PROP_ALIGN, nullptr);
	if (align) {
		Fl_Align a = fl->align() | FL_ALIGN_INSIDE;
		if (strcmp(align, "center") == 0 || strcmp(align, "centre") == 0)
			a = FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP;
		else if (strcmp(align, "left") == 0)
			a = FL_ALIGN_LEFT | FL_ALIGN_INSIDE;
		else if (strcmp(align, "right") == 0)
			a = FL_ALIGN_RIGHT | FL_ALIGN_INSIDE;
		else if (strcmp(align, "top") == 0)
			a = FL_ALIGN_TOP | FL_ALIGN_INSIDE;
		else if (strcmp(align, "bottom") == 0)
			a = FL_ALIGN_BOTTOM | FL_ALIGN_INSIDE;
		fl->align(a);
	}
}

/* --- opcode builders --- */

static Fl_Widget *w_app(FlintlockWidget *, FlintlockCtx *) { return nullptr; }

/* Ctrl+wheel user zoom. Subclass so FL_MOUSEWHEEL is seen even over
 * Fl_Scroll (which would otherwise consume the event). */
class ZoomWindow : public Fl_Double_Window {
public:
	FlintlockSurface *surf;
	ZoomWindow(int w, int h, const char *title, FlintlockSurface *s)
		: Fl_Double_Window(w, h, title), surf(s) {}
	int handle(int e) override {
		if (e == FL_MOUSEWHEEL && (Fl::event_state() & FL_CTRL) && surf) {
			int dir = Fl::event_dy() < 0 ? 1 : -1;
			if (Fl::event_dy() == 0 && Fl::event_dx() != 0)
				dir = Fl::event_dx() < 0 ? 1 : -1;
			flintlock_zoom_step(surf, dir);
			return 1;
		}
		return Fl_Double_Window::handle(e);
	}
};

static Fl_Widget *w_window(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *title = flintlock_get_str(w, PROP_TITLE, "flintlock");
	int64_t width = flintlock_get_int(w, PROP_WIDTH, 400);
	int64_t height = flintlock_get_int(w, PROP_HEIGHT, 300);

	auto *win = new ZoomWindow((int)width, (int)height, title, ctx->surface);
	win->color(bluesteel(FLINTLOCK_COL_BG));
	win->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	win->begin();
	/* Single flex column holds all children; window resizes the flex. */
	auto *content = new Fl_Flex(0, 0, (int)width, (int)height, Fl_Flex::VERTICAL);
	content->color(bluesteel(FLINTLOCK_COL_BG));
	content->spacing(4);
	content->begin();
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw) continue;
		if (is_passthrough(cw->type)) {
			for (int j = 0; j < cw->child_count; j++) {
				FlintlockWidget *gw = flintlock_find(&ctx->surface->tree, cw->children[j]);
				if (!gw) continue;
				Fl_Widget *ch = widget_build(gw, ctx);
				if (ch) gw->fl = reinterpret_cast<FlintlockWidgetFl *>(ch);
			}
			continue;
		}
		Fl_Widget *ch = widget_build(cw, ctx);
		if (ch) cw->fl = reinterpret_cast<FlintlockWidgetFl *>(ch);
	}
	content->end();
	win->resizable(content);
	win->end();

	if (!flintlock_get_bool(w, PROP_RESIZABLE, 1))
		win->size_range((int)width, (int)height, (int)width, (int)height);

	/* statusbar last child → stick to bottom via flex spacer trick skipped;
	 * statusbar is packed in order. Fine for MVP parity. */

	apply_common(w, win);
	win->callback(cb_window_close2, ctx->surface);
	return win;
}

static Fl_Widget *w_box(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *orient = flintlock_get_str(w, PROP_ORIENTATION, nullptr);
	bool horiz = orient && strcmp(orient, "horizontal") == 0;
	auto *flex = new Fl_Flex(0, 0, 100, 30,
	                         horiz ? Fl_Flex::HORIZONTAL : Fl_Flex::VERTICAL);
	flex->spacing(4);
	build_children(w, flex, ctx);
	apply_common(w, flex);
	return flex;
}

static Fl_Widget *w_label(FlintlockWidget *w, FlintlockCtx *) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	auto *box = new Fl_Box(0, 0, 80, 20, text);
	/* default left; apply_label_style overrides from align() prop */
	box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
	box->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	apply_label_style(w, box);
	apply_common(w, box);
	return box;
}

static Fl_Widget *w_scrolled(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *scroll = new Fl_Scroll(0, 0, 100, 100);
	scroll->type(Fl_Scroll::BOTH);
	build_children(w, scroll, ctx);
	apply_common(w, scroll);
	return scroll;
}

static Fl_Widget *w_notebook(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *tabs = new Fl_Tabs(0, 0, 100, 100);
	tabs->begin();
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw) continue;
		if (is_passthrough(cw->type)) continue;
		Fl_Widget *page = widget_build(cw, ctx);
		if (!page) continue;
		cw->fl = reinterpret_cast<FlintlockWidgetFl *>(page);
		const char *title = flintlock_get_str(cw, PROP_TITLE, nullptr);
		if (!title) title = flintlock_get_str(cw, PROP_TEXT, "Tab");
		page->copy_label(title);
		/* Fl_Tabs expects children to fill the tab body */
		page->resize(tabs->x(), tabs->y() + 24,
		             tabs->w(), tabs->h() - 24);
	}
	tabs->end();
	apply_common(w, tabs);
	return tabs;
}

static Fl_Widget *w_hspacer(FlintlockWidget *w, FlintlockCtx *) {
	int64_t width = flintlock_get_int(w, PROP_WIDTH, 20);
	auto *box = new Fl_Box(0, 0, (int)width, 1, "");
	box->box(FL_NO_BOX);
	if (auto *flex = dynamic_cast<Fl_Flex *>(Fl_Group::current()))
		flex->fixed(box, (int)width);
	return box;
}

static Fl_Widget *w_vspacer(FlintlockWidget *w, FlintlockCtx *) {
	int64_t height = flintlock_get_int(w, PROP_HEIGHT, 20);
	auto *box = new Fl_Box(0, 0, 1, (int)height, "");
	box->box(FL_NO_BOX);
	if (auto *flex = dynamic_cast<Fl_Flex *>(Fl_Group::current()))
		flex->fixed(box, (int)height);
	return box;
}

static Fl_Widget *w_image(FlintlockWidget *w, FlintlockCtx *) {
	const char *uri = flintlock_get_str(w, PROP_URI, nullptr);
	auto *box = new Fl_Box(0, 0, 64, 64, nullptr);
	if (uri && uri[0]) {
		Fl_Shared_Image *img = Fl_Shared_Image::get(uri);
		if (img) {
			Fl_Image *rgb = img->copy();
			box->image(rgb);
			box->size(rgb->w(), rgb->h());
			img->release();
		}
	}
	box->box(FL_FLAT_BOX);
	box->color(bluesteel(FLINTLOCK_COL_SURFACE));
	apply_common(w, box);
	return box;
}

static Fl_Widget *w_separator(FlintlockWidget *w, FlintlockCtx *) {
	const char *orient = flintlock_get_str(w, PROP_ORIENTATION, nullptr);
	bool vert = orient && strcmp(orient, "vertical") == 0;
	auto *box = new Fl_Box(0, 0, vert ? 1 : 100, vert ? 100 : 1, "");
	box->box(FL_FLAT_BOX);
	box->color(bluesteel(FLINTLOCK_COL_STEEL));
	return box;
}

static Fl_Widget *w_link(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *uri = flintlock_get_str(w, PROP_TARGET_URL, nullptr);
	const char *text = flintlock_get_str(w, PROP_TEXT, "link");
	auto *btn = new Fl_Button(0, 0, 80, 25, text);
	btn->box(FL_NO_BOX);
	btn->labelcolor(bluesteel(FLINTLOCK_COL_BRASS));
	btn->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
	auto *cb = make_cb(ctx, w->id, uri ? uri : "");
	btn->callback(cb_link, cb, true);
	apply_label_style(w, btn);
	apply_common(w, btn);
	return btn;
}

static Fl_Widget *w_entry(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, nullptr);
	const char *placeholder = flintlock_get_str(w, PROP_PLACEHOLDER, nullptr);
	const char *send_mode = flintlock_get_str(w, PROP_SEND_MODE, nullptr);
	bool password = flintlock_get_bool(w, PROP_PASSWORD, 0);

	Fl_Input *entry;
	if (password)
		entry = new Fl_Secret_Input(0, 0, 120, 25);
	else
		entry = new Fl_Input(0, 0, 120, 25);
	paint_field(entry);
	if (text) entry->value(text);
	if (placeholder) entry->tooltip(placeholder); /* no native placeholder */

	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		if (send_mode && (strcmp(send_mode, "enter") == 0 ||
		                  strcmp(send_mode, "submit") == 0)) {
			entry->when(FL_WHEN_ENTER_KEY);
			entry->callback(cb_entry_enter, cb, true);
		} else {
			entry->when(FL_WHEN_CHANGED);
			entry->callback(cb_changed, cb, true);
		}
	}
	apply_common(w, entry);
	return entry;
}

static Fl_Widget *w_textarea(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, nullptr);
	const char *wrap = flintlock_get_str(w, PROP_WRAP, nullptr);

	auto *scroll = new Fl_Scroll(0, 0, 120, 80);
	scroll->begin();
	auto *editor = new Fl_Text_Editor(0, 0, 120, 80);
	editor->color(bluesteel(FLINTLOCK_COL_SURFACE));
	editor->textfont(FL_COURIER);
	editor->textcolor(bluesteel(FLINTLOCK_COL_TEXT));
	editor->cursor_color(bluesteel(FLINTLOCK_COL_TEXT));
	editor->selection_color(bluesteel(FLINTLOCK_COL_STEEL_HI));
	Fl_Text_Buffer *buf = new Fl_Text_Buffer();
	editor->buffer(buf);
	if (text) buf->text(text);
	(void)wrap; /* Fl_Text_Editor wrap via wrap_mode — set if word */
	if (wrap && strcmp(wrap, "word") == 0)
		editor->wrap_mode(Fl_Text_Editor::WRAP_AT_BOUNDS, 80);

	/* Same pattern as Markdown editor: buffer text on every change.
	 * Callback set after buf->text() so birth does not emit onchange. */
	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		editor->when(FL_WHEN_CHANGED);
		editor->callback(
		    [](Fl_Widget *wgt, void *ud) {
			    auto *c = static_cast<FlintlockCb *>(ud);
			    auto *ed = static_cast<Fl_Text_Editor *>(wgt);
			    if (!c || !ed || !ed->buffer()) return;
			    /* Fl_Text_Buffer::text() is a fresh alloc. */
			    char *t = ed->buffer()->text();
			    send_sig(c, t);
			    free(t);
		    },
		    cb, true);
	}

	scroll->end();
	scroll->resizable(editor);
	apply_common(w, scroll);
	return scroll;
}

static Fl_Widget *w_stepper(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *sp = new Fl_Spinner(0, 0, 80, 25);
	paint_field(sp);
	sp->minimum((double)flintlock_get_int(w, PROP_MIN, 0));
	sp->maximum((double)flintlock_get_int(w, PROP_MAX, 100));
	sp->step((double)flintlock_get_int(w, PROP_STEP, 1));
	sp->value((double)flintlock_get_int(w, PROP_VALUE, 0));
	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		sp->when(FL_WHEN_CHANGED | FL_WHEN_ENTER_KEY);
		sp->callback(cb_changed, cb, true);
	}
	apply_common(w, sp);
	return sp;
}

static Fl_Widget *w_slider(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *sl = new Fl_Value_Slider(0, 0, 120, 25);
	sl->type(FL_HOR_NICE_SLIDER);
	sl->color(bluesteel(FLINTLOCK_COL_SURFACE), bluesteel(FLINTLOCK_COL_STEEL));
	sl->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	sl->selection_color(bluesteel(FLINTLOCK_COL_BRASS));
	sl->minimum((double)flintlock_get_int(w, PROP_MIN, 0));
	sl->maximum((double)flintlock_get_int(w, PROP_MAX, 100));
	sl->value((double)flintlock_get_int(w, PROP_VALUE, 0));
	sl->precision(2);
	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		sl->when(FL_WHEN_CHANGED);
		sl->callback(cb_changed, cb, true);
	}
	apply_common(w, sl);
	return sl;
}

static Fl_Widget *w_button(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "Button");
	auto *btn = new Fl_Button(0, 0, 80, 25, text);
	paint_button(btn);
	const char *sig = flintlock_get_str(w, PROP_ONCLICK, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		btn->callback(cb_click, cb, true);
	}
	apply_label_style(w, btn);
	apply_common(w, btn);
	return btn;
}

static Fl_Widget *w_checkbox(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	auto *ck = new Fl_Check_Button(0, 0, 100, 25, text);
	ck->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	ck->selection_color(bluesteel(FLINTLOCK_COL_BRASS));
	ck->value(flintlock_get_bool(w, PROP_CHECKED, 0));
	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		ck->when(FL_WHEN_CHANGED);
		ck->callback(cb_changed, cb, true);
	}
	apply_common(w, ck);
	return ck;
}

static Fl_Widget *w_radio(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	auto *rb = new Fl_Radio_Round_Button(0, 0, 100, 25, text);
	rb->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	rb->selection_color(bluesteel(FLINTLOCK_COL_BRASS));
	rb->value(flintlock_get_bool(w, PROP_CHECKED, 0));
	(void)ctx;
	apply_common(w, rb);
	return rb;
}

static Fl_Widget *w_combobox(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *ch = new Fl_Choice(0, 0, 100, 25);
	paint_button(ch);
	const char *options = flintlock_get_str(w, PROP_OPTIONS, nullptr);
	if (options) {
		std::string s(options);
		size_t start = 0;
		while (start <= s.size()) {
			size_t comma = s.find(',', start);
			std::string tok = s.substr(start,
			                           comma == std::string::npos
			                               ? std::string::npos
			                               : comma - start);
			size_t b = tok.find_first_not_of(' ');
			if (b != std::string::npos) {
				size_t e = tok.find_last_not_of(' ');
				ch->add(tok.substr(b, e - b + 1).c_str());
			}
			if (comma == std::string::npos) break;
			start = comma + 1;
		}
	}
	int32_t sel = (int)flintlock_get_int(w, PROP_SELECTED, -1);
	if (sel >= 0 && sel < ch->size()) ch->value(sel);

	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		ch->when(FL_WHEN_CHANGED);
		ch->callback(cb_changed, cb, true);
	}
	apply_common(w, ch);
	return ch;
}

static Fl_Widget *w_progressbar(FlintlockWidget *w, FlintlockCtx *) {
	auto *pb = new Fl_Progress(0, 0, 120, 20);
	pb->color(bluesteel(FLINTLOCK_COL_SURFACE), bluesteel(FLINTLOCK_COL_STEEL));
	pb->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	double val = (double)flintlock_get_int(w, PROP_VALUE, 0);
	double max = (double)flintlock_get_int(w, PROP_MAX, 100);
	if (max > 0) pb->maximum((float)max);
	pb->value((float)val);
	apply_common(w, pb);
	return pb;
}

/* --- menus: Fl_Menu_Bar with slash paths --- */

static void menu_add_items(Fl_Menu_Bar *mb, FlintlockWidget *w, FlintlockCtx *ctx,
                           std::string prefix) {
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw) continue;
		if (cw->type == WIDGET_MENU) {
			const char *t = flintlock_get_str(cw, PROP_TEXT,
			                              flintlock_get_str(cw, PROP_TITLE, "Menu"));
			menu_add_items(mb, cw, ctx, prefix + t + "/");
			continue;
		}
		if (cw->type != WIDGET_MENUITEM) {
			if (!is_passthrough(cw->type))
				menu_add_items(mb, cw, ctx, prefix);
			continue;
		}
		const char *text = flintlock_get_str(cw, PROP_TEXT, "item");
		std::string path = prefix + text;
		bool has_sub = false;
		for (int j = 0; j < cw->child_count; j++) {
			FlintlockWidget *sub = flintlock_find(&ctx->surface->tree, cw->children[j]);
			if (sub && (sub->type == WIDGET_MENU || sub->type == WIDGET_MENUITEM)) {
				has_sub = true;
				break;
			}
		}
		if (has_sub) {
			/* submenu header + recurse */
			mb->add((path + "/").c_str(), 0, nullptr, nullptr, FL_SUBMENU);
			menu_add_items(mb, cw, ctx, path + "/");
		} else {
			const char *sig = flintlock_get_str(cw, PROP_ONCLICK, nullptr);
			FlintlockCb *cb = sig ? make_cb(ctx, cw->id, sig) : nullptr;
			mb->add(path.c_str(), 0, cb ? cb_click : nullptr, cb, 0);
			/* menu owns cb via item user data — FLTK menu doesn't auto_free;
			 * leak-on-rebuild avoided by destroying whole window (items die
			 * with menu but cb would leak). Store on surface? For now accept
			 * small leak on hot-reload; menu rebuild is rare. */
		}
	}
}

static Fl_Widget *w_menubar(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *mb = new Fl_Menu_Bar(0, 0, 100, 25);
	menu_add_items(mb, w, ctx, "");
	apply_common(w, mb);
	return mb;
}

static Fl_Widget *w_menu(FlintlockWidget *w, FlintlockCtx *ctx) {
	/* Menu outside MenuBar → popup button with flat items */
	const char *text =
	    flintlock_get_str(w, PROP_TEXT, flintlock_get_str(w, PROP_TITLE, "Menu"));
	auto *popup = new Fl_Menu_Button(0, 0, 80, 25, text);
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw || cw->type != WIDGET_MENUITEM) continue;
		const char *t = flintlock_get_str(cw, PROP_TEXT, "item");
		const char *sig = flintlock_get_str(cw, PROP_ONCLICK, nullptr);
		FlintlockCb *cb = sig ? make_cb(ctx, cw->id, sig) : nullptr;
		popup->add(t, 0, cb ? cb_click : nullptr, cb, 0);
		/* Menu items do not auto_free user_data — see plan.md note. */
	}
	apply_common(w, popup);
	return popup;
}

static Fl_Widget *w_menuitem(FlintlockWidget *w, FlintlockCtx *ctx) {
	/* Standalone MenuItem under non-menu parent: render as button */
	const char *text = flintlock_get_str(w, PROP_TEXT, "item");
	auto *btn = new Fl_Button(0, 0, 80, 25, text);
	const char *sig = flintlock_get_str(w, PROP_ONCLICK, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		btn->callback(cb_click, cb, true);
	}
	return btn;
}

static Fl_Widget *w_toolbar(FlintlockWidget *w, FlintlockCtx *ctx) {
	auto *flex = new Fl_Flex(0, 0, 100, 32, Fl_Flex::HORIZONTAL);
	flex->spacing(4);
	build_children(w, flex, ctx);
	apply_common(w, flex);
	return flex;
}

static Fl_Widget *w_toolitem(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	auto *btn = new Fl_Button(0, 0, 60, 25, text);
	paint_button(btn);
	const char *sig = flintlock_get_str(w, PROP_ONCLICK, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		btn->callback(cb_click, cb, true);
	}
	apply_common(w, btn);
	return btn;
}

static Fl_Widget *w_statusbar(FlintlockWidget *w, FlintlockCtx *) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	auto *box = new Fl_Box(0, 0, 100, 22, text);
	box->box(FL_FLAT_BOX);
	box->color(bluesteel(FLINTLOCK_COL_WALNUT));
	box->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
	apply_common(w, box);
	return box;
}

static Fl_Widget *w_grid(FlintlockWidget *w, FlintlockCtx *ctx) {
	int64_t row_sp = flintlock_get_int(w, PROP_ROW_SPACING, 4);
	int64_t col_sp = flintlock_get_int(w, PROP_COL_SPACING, 4);
	auto *grid = new Fl_Grid(0, 0, 200, 150);
	grid->layout(8, 8, (int)row_sp, (int)col_sp);

	int auto_n = 0;
	grid->begin();
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw) continue;
		if (is_passthrough(cw->type)) continue;
		Fl_Widget *child = widget_build(cw, ctx);
		if (!child) continue;
		cw->fl = reinterpret_cast<FlintlockWidgetFl *>(child);
		int row = (int)flintlock_get_int(cw, PROP_ROW, -1);
		int col = (int)flintlock_get_int(cw, PROP_COL, -1);
		int rowspan = (int)flintlock_get_int(cw, PROP_ROWSPAN, 1);
		int colspan = (int)flintlock_get_int(cw, PROP_COLSPAN, 1);
		if (row < 0 || col < 0) {
			row = auto_n / 8;
			col = auto_n % 8;
		}
		auto_n++;
		grid->widget(child, row, col, rowspan, colspan);
	}
	grid->end();
	apply_common(w, grid);
	return grid;
}

static Fl_Widget *w_filepicker(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *label = flintlock_get_str(w, PROP_TEXT, "Browse...");
	const char *filter = flintlock_get_str(w, PROP_FILTER, nullptr);
	int64_t mode = flintlock_get_int(w, PROP_MODE, 0);
	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);

	auto *btn = new Fl_Button(0, 0, 90, 25, label);
	paint_button(btn);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		cb->filter = filter ? filter : "";
		cb->mode = (int)mode;
		btn->callback(cb_filepicker, cb, true);
	}
	apply_common(w, btn);
	return btn;
}

static Fl_Widget *w_dialog(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *title = flintlock_get_str(w, PROP_TITLE, "Dialog");
	int64_t width = flintlock_get_int(w, PROP_WIDTH, 400);
	int64_t height = flintlock_get_int(w, PROP_HEIGHT, 300);

	auto *win = new Fl_Double_Window((int)width, (int)height, title);
	win->set_modal();
	win->color(bluesteel(FLINTLOCK_COL_BG));
	win->begin();
	auto *content = new Fl_Flex(0, 0, (int)width, (int)height, Fl_Flex::VERTICAL);
	content->color(bluesteel(FLINTLOCK_COL_BG));
	content->spacing(4);
	content->begin();
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw || is_passthrough(cw->type)) continue;
		Fl_Widget *ch = widget_build(cw, ctx);
		if (ch) cw->fl = reinterpret_cast<FlintlockWidgetFl *>(ch);
	}
	content->end();
	win->resizable(content);
	win->end();
	win->callback(cb_window_close2, ctx->surface);
	apply_common(w, win);
	return win;
}

static Fl_Widget *w_emoji(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *emoji = flintlock_get_str(w, PROP_CHAR, "");
	int64_t size = flintlock_get_int(w, PROP_SIZE, 24);
	auto *box = new Fl_Box(0, 0, (int)size + 16, (int)size + 16, emoji);
	box->labelsize((Fl_Fontsize)size);
	box->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	box->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
	apply_label_style(w, box);
	const char *sig = flintlock_get_str(w, PROP_ONCLICK, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		box->callback(cb_click, cb, true);
		box->box(FL_THIN_UP_BOX);
		box->color(bluesteel(FLINTLOCK_COL_STEEL_HI));
	}
	apply_common(w, box);
	return box;
}

static Fl_Widget *w_title(FlintlockWidget *w, FlintlockCtx *) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	int64_t size = flintlock_get_int(w, PROP_SIZE, 14);
	auto *box = new Fl_Box(0, 0, 120, (int)size + 12, text);
	box->labelsize((Fl_Fontsize)size);
	/* Serif default — period engraving on the lockplate. */
	box->labelfont(FL_TIMES);
	box->labelcolor(bluesteel(FLINTLOCK_COL_TEXT));
	box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

	const char *font = flintlock_get_str(w, PROP_FONT, "system");
	if (strcmp(font, "mono") == 0 || strcmp(font, "led") == 0 ||
	    strcmp(font, "pixel") == 0)
		box->labelfont(FL_COURIER);
	else if (strcmp(font, "serif") == 0)
		box->labelfont(FL_TIMES);
	else if (strcmp(font, "system") == 0)
		box->labelfont(FL_TIMES); /* bluesteel default; not stock sans */

	const char *style = flintlock_get_str(w, PROP_STYLE, nullptr);
	if (style) {
		if (strcmp(style, "bold") == 0) box->labelfont(FL_BOLD);
		else if (strcmp(style, "italic") == 0) box->labelfont(FL_ITALIC);
		else if (strcmp(style, "bold-italic") == 0)
			box->labelfont((Fl_Font)(FL_BOLD | FL_ITALIC));
	}
	apply_label_style(w, box);
	const char *bg = flintlock_get_str(w, PROP_BG_COLOUR, nullptr);
	if (bg && bg[0] == '#') {
		box->box(FL_FLAT_BOX);
		box->color((Fl_Color)fl_rgb_color(
		    (uchar)strtol(bg + 1, nullptr, 16),
		    (uchar)strtol(bg + 3, nullptr, 16),
		    (uchar)strtol(bg + 5, nullptr, 16)));
	}
	const char *align = flintlock_get_str(w, PROP_ALIGN, nullptr);
	if (align) {
		if (strcmp(align, "center") == 0) box->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
		else if (strcmp(align, "right") == 0) box->align(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE);
	}
	apply_common(w, box);
	return box;
}

static Fl_Widget *w_expander(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	bool expanded = flintlock_get_bool(w, PROP_EXPANDED, 0);

	auto *outer = new Fl_Flex(0, 0, 100, 30, Fl_Flex::VERTICAL);
	outer->spacing(0);
	outer->begin();
	auto *header = new Fl_Toggle_Button(0, 0, 100, 25, text);
	header->value(expanded ? 1 : 0);
	header->box(FL_FLAT_BOX);
	auto *body = new Fl_Flex(0, 0, 100, 60, Fl_Flex::VERTICAL);
	body->spacing(4);
	body->begin();
	for (int i = 0; i < w->child_count; i++) {
		FlintlockWidget *cw = flintlock_find(&ctx->surface->tree, w->children[i]);
		if (!cw || is_passthrough(cw->type)) continue;
		Fl_Widget *ch = widget_build(cw, ctx);
		if (ch) cw->fl = reinterpret_cast<FlintlockWidgetFl *>(ch);
	}
	body->end();
	if (!expanded) body->hide();
	outer->end();

	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (!sig) sig = flintlock_get_str(w, PROP_ONCLICK, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		cb->body = body;
		header->callback(cb_expander, cb, true);
	}
	apply_common(w, outer);
	return outer;
}

/* --- Markdown: cmark → HTML → Fl_Help_View; editable → text editor --- */

static char *md_to_html(const char *src) {
	if (!src) return nullptr;
	return cmark_markdown_to_html(src, strlen(src),
	                              CMARK_OPT_DEFAULT | CMARK_OPT_UNSAFE);
}

static void cb_md_toggle(Fl_Widget *w, void *ud) {
	auto *cb = static_cast<FlintlockCb *>(ud);
	if (!cb || !cb->body) return;
	/* body is a group: [help, editor] — toggle visibility via tag on w */
	(void)w;
	Fl_Group *g = cb->body->as_group();
	if (!g || g->children() < 2) return;
	Fl_Widget *help = g->child(0);
	Fl_Widget *edit = g->child(1);
	if (help->visible()) {
		help->hide();
		edit->show();
	} else {
		edit->hide();
		help->show();
	}
}

static Fl_Widget *w_markdown(FlintlockWidget *w, FlintlockCtx *ctx) {
	const char *text = flintlock_get_str(w, PROP_TEXT, "");
	bool editable = flintlock_get_bool(w, PROP_EDITABLE, 0);

	auto *stack = new Fl_Group(0, 0, 200, 120);
	stack->begin();
	auto *help = new Fl_Help_View(0, 0, 200, 120);
	if (char *html = md_to_html(text)) {
		help->value(html);
		free(html);
	}
	auto *editor = new Fl_Text_Editor(0, 0, 200, 120);
	Fl_Text_Buffer *ebuf = new Fl_Text_Buffer();
	editor->buffer(ebuf);
	ebuf->text(text ? text : "");
	editor->hide();

	Fl_Button *tog = nullptr;
	if (editable)
		tog = new Fl_Button(168, 4, 28, 22, "e");
	stack->end();
	stack->resizable(help);

	const char *sig = flintlock_get_str(w, PROP_ONCHANGE, nullptr);
	if (sig) {
		auto *cb = make_cb(ctx, w->id, sig);
		editor->when(FL_WHEN_CHANGED);
		editor->callback(
		    [](Fl_Widget *wgt, void *ud) {
			    auto *c = static_cast<FlintlockCb *>(ud);
			    auto *ed = static_cast<Fl_Text_Editor *>(wgt);
			    if (c && ed && ed->buffer())
				    send_sig(c, ed->buffer()->text());
		    },
		    cb, true);
		if (tog) {
			auto *tcb = make_cb(ctx, w->id, sig);
			tcb->body = stack;
			tog->callback(cb_md_toggle, tcb, true);
		}
	} else if (tog) {
		auto *tcb = make_cb(ctx, w->id, nullptr);
		tcb->body = stack;
		tog->callback(cb_md_toggle, tcb, true);
	}

	apply_common(w, stack);
	return stack;
}

/* --- dispatch (switch — C++ lacks non-trivial designated array init) --- */

static Fl_Widget *widget_build(FlintlockWidget *w, FlintlockCtx *ctx) {
	switch (w->type) {
	case WIDGET_APP:              return w_app(w, ctx);
	case WIDGET_WINDOW:           return w_window(w, ctx);
	case WIDGET_BOX:              return w_box(w, ctx);
	case WIDGET_LABEL:            return w_label(w, ctx);
	case WIDGET_SCROLLEDVIEWPORT: return w_scrolled(w, ctx);
	case WIDGET_NOTEBOOK:         return w_notebook(w, ctx);
	case WIDGET_HSPACER:          return w_hspacer(w, ctx);
	case WIDGET_VSPACER:          return w_vspacer(w, ctx);
	case WIDGET_IMAGE:            return w_image(w, ctx);
	case WIDGET_SEPARATOR:        return w_separator(w, ctx);
	case WIDGET_LINK:             return w_link(w, ctx);
	case WIDGET_ENTRY:            return w_entry(w, ctx);
	case WIDGET_TEXTAREA:         return w_textarea(w, ctx);
	case WIDGET_STEPPER:          return w_stepper(w, ctx);
	case WIDGET_SLIDER:           return w_slider(w, ctx);
	case WIDGET_BUTTON:           return w_button(w, ctx);
	case WIDGET_CHECKBOX:         return w_checkbox(w, ctx);
	case WIDGET_RADIO:            return w_radio(w, ctx);
	case WIDGET_COMBOBOX:         return w_combobox(w, ctx);
	case WIDGET_PROGRESSBAR:      return w_progressbar(w, ctx);
	case WIDGET_MENUBAR:          return w_menubar(w, ctx);
	case WIDGET_MENU:             return w_menu(w, ctx);
	case WIDGET_MENUITEM:         return w_menuitem(w, ctx);
	case WIDGET_TOOLBAR:          return w_toolbar(w, ctx);
	case WIDGET_TOOLITEM:         return w_toolitem(w, ctx);
	case WIDGET_STATUSBAR:        return w_statusbar(w, ctx);
	case WIDGET_GRID:             return w_grid(w, ctx);
	case WIDGET_FILEPICKER:       return w_filepicker(w, ctx);
	case WIDGET_DIALOG:           return w_dialog(w, ctx);
	case WIDGET_EMOJI:            return w_emoji(w, ctx);
	case WIDGET_TITLE:            return w_title(w, ctx);
	case WIDGET_EXPANDER:         return w_expander(w, ctx);
	case WIDGET_MARKDOWN:         return w_markdown(w, ctx);
	default:                      return nullptr;
	}
}

void flintlock_destroy_windows(FlintlockSurface *surf) {
	if (!surf) return;
	for (int i = 0; i < surf->window_count; i++) {
		if (surf->windows[i]) {
			auto *win = static_cast<Fl_Window *>(surf->windows[i]);
			win->hide();
			delete win;
			surf->windows[i] = nullptr;
		}
	}
	surf->window_count = 0;
	surf->active_window = nullptr;
	/* clear dangling fl pointers */
	for (int i = 0; i < surf->tree.count; i++)
		surf->tree.widgets[i].fl = nullptr;
}

void widget_build_tree(FlintlockCtx *ctx) {
	FlintlockTree *tree = &ctx->surface->tree;
	FlintlockWidget *root = flintlock_find(tree, tree->root_id);
	if (!root) {
		log_error("flintlock: root widget %u not found", tree->root_id);
		return;
	}

	if (root->type == WIDGET_APP) {
		for (int i = 0; i < root->child_count &&
		     ctx->surface->window_count < FLINTLOCK_MAX_WINDOWS; i++) {
			FlintlockWidget *child = flintlock_find(tree, root->children[i]);
			if (!child || is_passthrough(child->type)) continue;
			Fl_Widget *fl = widget_build(child, ctx);
			if (!fl) continue;
			child->fl = reinterpret_cast<FlintlockWidgetFl *>(fl);
			ctx->surface->windows[ctx->surface->window_count++] = fl;
			if (!ctx->surface->active_window)
				ctx->surface->active_window = fl;
		}
		if (ctx->surface->window_count > 0)
			log_info("flintlock: built %d windows", ctx->surface->window_count);
		return;
	}

	Fl_Widget *fl = widget_build(root, ctx);
	if (!fl) {
		log_error("flintlock: failed to build root type=%d", root->type);
		return;
	}
	root->fl = reinterpret_cast<FlintlockWidgetFl *>(fl);
	ctx->surface->windows[0] = fl;
	ctx->surface->window_count = 1;
	ctx->surface->active_window = fl;
}
