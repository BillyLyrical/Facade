/* main.cpp — flintlock: FLTK face for Facade */
#define _DEFAULT_SOURCE

#include "flintlock.h"
#include "widget.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Help_View.H>
#include <FL/Fl_Progress.H>
#include <FL/Fl_Radio_Round_Button.H>
#include <FL/Fl_Shared_Image.H>
#include <FL/Fl_Slider.H>
#include <FL/Fl_Spinner.H>
#include <FL/Fl_Tabs.H>
#include <FL/Fl_Text_Editor.H>
#include <FL/Fl_Toggle_Button.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_PNG_Image.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

extern "C" {
#include <facade/log.h>
}

enum FlintlockState {
	FLINTLOCK_NORMAL,
	FLINTLOCK_CLOSING,
	FLINTLOCK_DEAD
};

static facade_face_conn_t *face = nullptr;
static FlintlockSurface surfaces[FLINTLOCK_MAX_SURFACES];
static int surface_count = 0;
static FlintlockState flintlock_state = FLINTLOCK_NORMAL;
static int fltk_running = 0;
static volatile sig_atomic_t g_running = 1;
static int last_activity = 0;
static int close_wait_ticks = 0;

/* Topology A: key by (session_id, surface_id) — never surface alone. */
static FlintlockSurface *find_surface(uint16_t session_id, uint16_t sid) {
	for (int i = 0; i < surface_count; i++) {
		if (surfaces[i].session_id == session_id && surfaces[i].id == sid)
			return &surfaces[i];
	}
	return nullptr;
}

static FlintlockSurface *create_surface(uint16_t session_id, uint16_t sid) {
	if (surface_count >= FLINTLOCK_MAX_SURFACES) return nullptr;
	FlintlockSurface *s = &surfaces[surface_count++];
	memset(s, 0, sizeof(*s));
	flintlock_tree_init(&s->tree);
	s->session_id = session_id;
	s->id = sid;
	s->face = face;
	s->zoom = 1.0f;
	s->base_font_size = 14;
	return s;
}

/* Called from widget.cpp when the user hits the window close box. */
void flintlock_note_user_close(uint16_t session_id, uint16_t sid) {
	(void)session_id;
	(void)sid;
	if (flintlock_state == FLINTLOCK_NORMAL)
		flintlock_state = FLINTLOCK_CLOSING;
	close_wait_ticks = 0;
}

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype,
                      uint32_t nid, uint8_t child_count,
                      const uint32_t *child_ids, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	if (!surf) surf = create_surface(session_id, sid);
	if (!surf) return;
	FlintlockTree *tree = &surf->tree;
	FlintlockWidget *w = flintlock_add(tree, nid, wtype);
	if (tree->count == 1) tree->root_id = nid;
	if (w && child_ids && child_count > 0) {
		int n = child_count < FLINTLOCK_MAX_CHILDREN ? child_count : FLINTLOCK_MAX_CHILDREN;
		memcpy(w->children, child_ids, n * sizeof(uint32_t));
		w->child_count = n;
	}
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	FlintlockWidget *w = flintlock_find(&surf->tree, nid);
	if (!w) return;
	switch (type) {
	case TAG_STRING:
		flintlock_set_str(w, pkey, val ? static_cast<const char *>(val) : "");
		break;
	case TAG_INT:
		if (val && len >= 8) flintlock_set_int(w, pkey, *static_cast<const int64_t *>(val));
		break;
	case TAG_FLOAT:
		if (val && len >= 8)
			flintlock_set_int(w, pkey, static_cast<int64_t>(*static_cast<const double *>(val)));
		break;
	case TAG_BOOL:
		if (val) flintlock_set_bool(w, pkey, *static_cast<const uint8_t *>(val));
		break;
	default:
		break;
	}
}

static void on_bind(uint16_t, uint16_t, uint32_t, int32_t, uint8_t,
                    const char *, void *) {}

static void rebuild_tree(FlintlockSurface *surf);

static void on_done(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	surf->tree_ready = 1;
	log_info("flintlock: surface %u tree done", sid);

	if (surf->rebuilding || (fltk_running && surf->window_count == 0)) {
		surf->rebuilding = 1;
		/* H1: stash vars until widgets exist (attach-live REPLACE). */
		facade_face_surface_mark_unbuilt(face, session_id, sid);
		Fl::add_timeout(0.0, [](void *data) {
			rebuild_tree(static_cast<FlintlockSurface *>(data));
		}, surf);
	}
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	log_info("flintlock: on_close sid=%u surf=%p state=%d windows=%d",
	         sid, static_cast<void *>(surf), flintlock_state,
	         surf ? surf->window_count : -1);
	if (!surf) return;

	flintlock_destroy_windows(surf);
	flintlock_tree_init(&surf->tree);
	surf->tree_ready = 0;
	surf->rebuilding = 1;
	log_info("flintlock: surface %u ready for new tree", sid);
}

static void on_prompt_reopen(uint16_t session_id, uint16_t sid, uint8_t reason,
                             uint32_t remaining, const char *text, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	log_info("flintlock: PROMPT_REOPEN sid=%u reason=%u remaining=%u text='%s'",
	         sid, reason, remaining, text ? text : "");

	const char *msg = (text && text[0]) ? text : "Keep this window open?";
	char buf[512];
	if (remaining == 0)
		snprintf(buf, sizeof(buf), "%s\nThis is the last window.", msg);
	else
		snprintf(buf, sizeof(buf), "%s\n%u other window(s) remain.",
		         msg, remaining);

	/* fl_choice: 0 = first button (OK), 1 = second (Force Close).
	 * ESC also returns 0 → treated as OK (safe default). */
	int r = fl_choice(buf, "OK", "Force Close", nullptr);

	if (r == 0) {
		log_info("flintlock: reopen OK sid=%u — unhide", sid);
		if (surf) {
			for (int i = 0; i < surf->window_count; i++)
				if (surf->windows[i])
					static_cast<Fl_Window *>(surf->windows[i])->show();
		}
		facade_face_reopen_ok(face, session_id, sid);
		flintlock_state = FLINTLOCK_NORMAL;
	} else {
		log_info("flintlock: force close sid=%u", sid);
		if (surf) flintlock_destroy_windows(surf);
		facade_face_force_close(face, session_id, sid);
		flintlock_state = FLINTLOCK_DEAD;
	}
}

static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	log_info("flintlock: HIDE_SURFACE sid=%u reason=%u", sid, reason);
	if (!surf) return;
	for (int i = 0; i < surf->window_count; i++)
		if (surf->windows[i])
			static_cast<Fl_Window *>(surf->windows[i])->hide();
}

/* Window pixels (same as veneer). Text unsupported — face lib replies
 * empty automatically when on_capture_text is unregistered. */
static uint8_t *slurp_file(const char *path, uint32_t *out_len)
{
	FILE *f = fopen(path, "rb");
	if (!f) return nullptr;
	if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return nullptr; }
	long n = ftell(f);
	if (n <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return nullptr; }
	uint8_t *buf = (uint8_t *)malloc((size_t)n);
	if (!buf) { fclose(f); return nullptr; }
	if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
		free(buf);
		fclose(f);
		return nullptr;
	}
	fclose(f);
	*out_len = (uint32_t)n;
	return buf;
}

static void on_capture(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	if (!surf || !surf->windows[0]) {
		log_warn("flintlock: on_capture s%u/%u — no window", session_id, sid);
		facade_face_send_capture_image(face, session_id, sid, nullptr, 0);
		return;
	}
	auto *win = static_cast<Fl_Window *>(surf->windows[0]);
	if (!win->shown()) {
		log_warn("flintlock: on_capture s%u/%u — window not shown", session_id, sid);
		facade_face_send_capture_image(face, session_id, sid, nullptr, 0);
		return;
	}

	int w = win->w(), h = win->h();
	if (w <= 0 || h <= 0) {
		log_warn("flintlock: on_capture s%u/%u — empty drawable (%dx%d)",
		         session_id, sid, w, h);
		facade_face_send_capture_image(face, session_id, sid, nullptr, 0);
		return;
	}

	/* Land the last draw before reading pixels (trinket XSync lesson). */
	win->make_current();
	Fl::flush();

	/* fl_read_image returns new[] RGBRGB… (3 bytes/pixel). */
	uchar *rgb = fl_read_image(nullptr, 0, 0, w, h, 0);
	if (!rgb) {
		log_warn("flintlock: on_capture s%u/%u — fl_read_image failed", session_id, sid);
		facade_face_send_capture_image(face, session_id, sid, nullptr, 0);
		return;
	}

	/* fl_write_png is file-only (FLTK 1.4). Temp beside the face's socket
	 * path; capture is synchronous per request so the name cannot collide. */
	char path[128];
	snprintf(path, sizeof path, "/tmp/flintlock-cap-%u-%u.png", session_id, sid);
	if (fl_write_png(path, rgb, w, h, 3) != 0) {
		log_warn("flintlock: on_capture s%u/%u — fl_write_png failed", session_id, sid);
		delete[] rgb;
		unlink(path);
		facade_face_send_capture_image(face, session_id, sid, nullptr, 0);
		return;
	}
	delete[] rgb;

	uint32_t len = 0;
	uint8_t *png = slurp_file(path, &len);
	unlink(path);
	if (!png || len == 0) {
		log_warn("flintlock: on_capture s%u/%u — read-back failed", session_id, sid);
		free(png);
		facade_face_send_capture_image(face, session_id, sid, nullptr, 0);
		return;
	}

	log_info("flintlock: on_capture s%u/%u — %u bytes PNG", session_id, sid, len);
	facade_face_send_capture_image(face, session_id, sid, png, len);
	free(png);
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                   uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)len;
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	if (!surf) {
		log_warn("on_var: no surface %u", sid);
		return;
	}
	FlintlockWidget *w = flintlock_find(&surf->tree, nid);
	if (!w || !w->fl) {
		log_warn("on_var: no widget for node %u", nid);
		return;
	}
	if (type != TAG_STRING || !val) return;
	const char *str = static_cast<const char *>(val);
	auto *fl = reinterpret_cast<Fl_Widget *>(w->fl);

	if (pkey == PROP_TEXT || pkey == PROP_TITLE) {
		log_debug("on_var: surface=%u node=%u label text='%s'", sid, nid, str);
		/* Title on window vs label text */
		if (auto *win = dynamic_cast<Fl_Window *>(fl)) {
			if (pkey == PROP_TITLE) win->copy_label(str);
			else fl->copy_label(str);
		} else if (auto *in = dynamic_cast<Fl_Input *>(fl)) {
			in->value(str);
		} else if (auto *ed = dynamic_cast<Fl_Text_Editor *>(fl)) {
			if (ed->buffer()) ed->buffer()->text(str);
		} else if (auto *hv = dynamic_cast<Fl_Help_View *>(fl)) {
			/* re-render markdown if this is the help pane — pass through raw
			 * text as last resort; full re-render needs cmark (widget.cpp). */
			hv->value(str);
		} else {
			fl->copy_label(str);
		}
	} else if (pkey == PROP_VALUE) {
		double v = atof(str);
		if (auto *pb = dynamic_cast<Fl_Progress *>(fl))
			pb->value((float)v);
		else if (auto *sl = dynamic_cast<Fl_Slider *>(fl))
			sl->value(v);
		else if (auto *sp = dynamic_cast<Fl_Spinner *>(fl))
			sp->value(v);
	} else if (pkey == PROP_CHECKED) {
		int on = strcmp(str, "true") == 0;
		if (auto *ck = dynamic_cast<Fl_Check_Button *>(fl)) ck->value(on);
		else if (auto *tb = dynamic_cast<Fl_Toggle_Button *>(fl)) tb->value(on);
		else if (auto *rb = dynamic_cast<Fl_Radio_Round_Button *>(fl))
			rb->value(on);
	} else if (pkey == PROP_URI) {
		if (auto *box = dynamic_cast<Fl_Box *>(fl)) {
			if (str && str[0]) {
				if (Fl_Shared_Image *img = Fl_Shared_Image::get(str)) {
					Fl_Image *rgb = img->copy();
					box->image(rgb);
					box->size(rgb->w(), rgb->h());
					img->release();
					box->redraw();
				}
			}
		}
	} else if (pkey == PROP_OPTIONS) {
		if (auto *ch = dynamic_cast<Fl_Choice *>(fl)) {
			/* Preserve selection while repopulating (suppress onchange). */
			void *raw = ch->user_data();
			bool restoring = ch->size() > 0;
			int prev = ch->value();
			flintlock_choice_suppress(ch, 1);
			ch->clear();
			std::string s(str);
			size_t start = 0;
			int n = 0;
			while (start <= s.size()) {
				size_t comma = s.find(',', start);
				std::string tok = s.substr(start, comma == std::string::npos
				                                   ? std::string::npos
				                                   : comma - start);
				size_t b = tok.find_first_not_of(' ');
				if (b != std::string::npos) {
					size_t e = tok.find_last_not_of(' ');
					ch->add(tok.substr(b, e - b + 1).c_str());
					n++;
				}
				if (comma == std::string::npos) break;
				start = comma + 1;
			}
			int sel = (restoring && prev >= 0 && prev < n) ? prev : 0;
			if (n > 0) ch->value(sel);
			flintlock_choice_suppress(ch, 0);
			(void)raw;
			ch->redraw();
		}
	} else if (pkey == PROP_SELECTED) {
		int idx = atoi(str);
		if (auto *ch = dynamic_cast<Fl_Choice *>(fl)) {
			if (idx >= 0 && idx < ch->size()) {
				flintlock_choice_suppress(ch, 1);
				ch->value(idx);
				flintlock_choice_suppress(ch, 0);
			}
		} else if (auto *tabs = dynamic_cast<Fl_Tabs *>(fl)) {
			if (idx >= 0 && idx < tabs->children())
				tabs->value(tabs->child(idx));
		}
	}
}

static void on_signal(uint16_t, uint16_t, const char *name, uint8_t,
                      const void *, uint16_t, void *) {
	log_info("flintlock: signal '%s'", name);
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect,
                      const char *content, uint32_t len, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	if (!surf) return;
	if (surf->window_count > 0 && surf->windows[0]) {
		flintlock_stylesheet_apply(surf, dialect, content, len);
	} else {
		surf->pending_dialect = dialect;
		free(surf->pending_style);
		surf->pending_style = static_cast<char *>(malloc(len));
		if (surf->pending_style) {
			memcpy(surf->pending_style, content, len);
			surf->pending_style_len = len;
		}
	}
}

static void on_log(int level, const char *msg, void *) {
	const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	if (level >= 0 && level <= 3)
		fprintf(stderr, "[flintlock %s] %s\n", lvl[level], msg);
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	FlintlockSurface *surf = find_surface(session_id, sid);
	log_info("flintlock: on_close_ack sid=%u state=%d", sid, flintlock_state);
	if (surf) flintlock_destroy_windows(surf);
	flintlock_state = FLINTLOCK_DEAD;
	Fl::program_should_quit(1);
}

static void rebuild_tree(FlintlockSurface *surf) {
	if (!surf || !surf->tree_ready || !surf->rebuilding) return;

	log_info("flintlock: rebuilding tree for surface %u", surf->id);
	flintlock_destroy_windows(surf);

	FlintlockCtx ctx = { face, surf->session_id, surf->id, surf };
	widget_build_tree(&ctx);

	if (surf->pending_style && surf->pending_style_len > 0) {
		if (surf->windows[0])
			flintlock_stylesheet_apply(surf, surf->pending_dialect,
			                       surf->pending_style,
			                       surf->pending_style_len);
		free(surf->pending_style);
		surf->pending_style = nullptr;
		surf->pending_style_len = 0;
	}

	for (int i = 0; i < surf->window_count; i++) {
		if (surf->windows[i])
			static_cast<Fl_Window *>(surf->windows[i])->show();
	}

	surf->rebuilding = 0;
	facade_face_surface_mark_built(face, surf->session_id, surf->id);
	log_info("sending FACE_READY for s%u/%u (rebuild)", surf->session_id,
	         surf->id);
	facade_face_ready(face, surf->session_id, surf->id);
}

static void ipc_poll(void *) {
	/* Re-arm while alive — main loop watches g_running / FLINTLOCK_DEAD.
	 * program_should_quit alone does NOT leave Fl::run() on X11 (FLTK 1.4);
	 * main.cpp uses Fl::wait(0.01) + flag checks instead. */
	if (!g_running) {
		log_info("flintlock: received signal, exiting");
		flintlock_state = FLINTLOCK_DEAD;
		Fl::program_should_quit(1);
		return;
	}
	if (flintlock_state == FLINTLOCK_DEAD) {
		Fl::program_should_quit(1);
		return;
	}
	if (flintlock_state == FLINTLOCK_CLOSING) {
		/* ACK timeout fallback — exit after ~5s at 10ms ticks */
		if (++close_wait_ticks > 500) {
			log_warn("flintlock: close ACK timeout, forcing exit");
			flintlock_state = FLINTLOCK_DEAD;
			Fl::program_should_quit(1);
			return;
		}
	}

	int rc = facade_face_drain(face);
	if (rc < 0) {
		log_warn("flintlock: face drain error %d, exiting", rc);
		flintlock_state = FLINTLOCK_DEAD;
		Fl::program_should_quit(1);
		return;
	}

	if (rc > 0) last_activity = 0;
	else last_activity++;

	if (last_activity > 6000) {
		int total = 0;
		for (int i = 0; i < surface_count; i++)
			total += surfaces[i].window_count;
		if (total == 0) {
			log_warn("flintlock: idle 60s with no windows, exiting");
			flintlock_state = FLINTLOCK_DEAD;
			Fl::program_should_quit(1);
			return;
		}
	}

	if (g_running && flintlock_state != FLINTLOCK_DEAD)
		Fl::repeat_timeout(0.01, ipc_poll);
}

static void sighandler(int) { g_running = 0; }

int main(int argc, char **argv) {
	const char *uri = nullptr;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = static_cast<uint32_t>(atoi(argv[++i]));
		else if (!uri)
			uri = argv[i];
		else if (!session_id)
			session_id = static_cast<uint32_t>(atoi(argv[i]));
	}

	if (!uri || !session_id) {
		fprintf(stderr,
		        "usage: flintlock --facaded-socket <uri> --session-id <id>\n");
		return 1;
	}

	/* Bluesteel: FLTK "base" is the non-glossy scheme. Plastic/gleam
	 * fight the flat light-blue-steel paint in widget.cpp. */
	Fl::scheme("base");

	char log_path[256];
	snprintf(log_path, sizeof(log_path), "%s/dev/tmp/flintlock-%u.log",
	         getenv("HOME") ? getenv("HOME") : "/tmp", session_id);
	log_init(log_path);
	log_set_session(session_id);
	log_info("flintlock starting: uri=%s session=%u", uri, session_id);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	surface_count = 0;

	log_info("connecting to facaded...");
	face = facade_face_connect(uri, session_id);
	if (!face) {
		log_error("failed to connect to %s", uri);
		return 1;
	}
	log_info("connected to facaded");

	{
		uint8_t dialects[] = { STYLE_DIALECT_FACADE_KV, STYLE_DIALECT_CSS };
		facade_face_set_style_dialects(face, dialects, 2);
	}

	facade_face_on_widget(face, on_widget, nullptr);
	facade_face_on_prop(face, on_prop, nullptr);
	facade_face_on_bind(face, on_bind, nullptr);
	facade_face_on_done(face, on_done, nullptr);
	facade_face_on_var(face, on_var, nullptr);
	facade_face_on_signal(face, on_signal, nullptr);
	facade_face_on_config(face, on_config, nullptr);
	facade_face_on_close(face, on_close, nullptr);
	facade_face_on_close_ack(face, on_close_ack, nullptr);
	facade_face_on_prompt_reopen(face, on_prompt_reopen, nullptr);
	facade_face_on_hide(face, on_hide, nullptr);
	facade_face_on_capture(face, on_capture, nullptr);
	facade_face_set_log(face, on_log, nullptr);

	char listen_path[128];
	snprintf(listen_path, sizeof(listen_path), "unix:///tmp/flintlock-%u.sock",
	         session_id);
	log_info("sending FACE_HELLO uri=%s", listen_path);
	facade_face_hello(face, listen_path);

	log_info("waiting for tree...");
	int got_tree = facade_face_wait_for_tree(face, 2000);
	if (got_tree <= 0) {
		log_error("no tree received");
		facade_face_disconnect(face);
		return 1;
	}

	for (int i = 0; i < surface_count; i++) {
		FlintlockSurface *surf = &surfaces[i];
		if (!surf->tree_ready) continue;

		log_info("building surface %u...", surf->id);
		surf->rebuilding = 1;
		rebuild_tree(surf);

		if (surf->window_count == 0) {
			log_error("surface %u: failed to build window", surf->id);
			continue;
		}
	}

	Fl::add_timeout(0.01, ipc_poll);
	fltk_running = 1;
	/* Fl::run() ignores program_should_quit on X11 — poll flags instead.
	 * Fl::wait(0.01) still fires ipc_poll timeouts and window events. */
	while (g_running && flintlock_state != FLINTLOCK_DEAD &&
	       !Fl::program_should_quit())
		Fl::wait(0.01);

	for (int i = 0; i < surface_count; i++)
		flintlock_destroy_windows(&surfaces[i]);
	facade_face_disconnect(face);
	log_info("flintlock exiting");
	log_close();
	return 0;
}
