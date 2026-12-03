#define _POSIX_C_SOURCE 200809L
#define FACADE_LOG_FILE
#include "../../facade/src/log.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <wx/wx.h>
#include <wx/timer.h>
#include <wx/dcbuffer.h>
#include <wx/mstream.h>
#include "waxeye.h"
#include "dispatch.h"
#include "../../facade/src/broker/parse/opcodes.h"

extern waxeye_t g_waxeye;
static uint16_t g_surface_id = 0;

static volatile int g_running = 1;
static void sighandler(int sig) { (void)sig; g_running = 0; }

static void on_widget(uint16_t sid, int32_t wtype, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
	(void)ud; (void)child_count; (void)child_ids;
	log_debug("on_widget: sid=%u type=%d node=%u", sid, wtype, nid);
	if (wtype < 0 || wtype >= WAXEYE_OPCODE_COUNT) return;
	waxeye_create_fn fn = waxeye_create_table[wtype];
	if (fn) fn(sid, nid, NULL, 0);
}

static void on_prop(uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)ud;
	waxeye_node_t *n = waxeye_node_get(sid, nid);
	if (!n) return;
	int opcode = -1;
	switch (n->type) {
	case WTYPE_FRAME:       opcode = WIDGET_WINDOW; break;
	case WTYPE_BOXSIZER:    opcode = WIDGET_BOX; break;
	case WTYPE_STATICTEXT:  opcode = WIDGET_LABEL; break;
	case WTYPE_BUTTON:      opcode = WIDGET_BUTTON; break;
	case WTYPE_TEXTCTRL:    opcode = WIDGET_ENTRY; break;
	case WTYPE_CHECKBOX:    opcode = WIDGET_CHECKBOX; break;
	case WTYPE_RADIOBUTTON: opcode = WIDGET_RADIO; break;
	case WTYPE_COMBOBOX:    opcode = WIDGET_COMBOBOX; break;
	case WTYPE_GAUGE:       opcode = WIDGET_PROGRESSBAR; break;
	case WTYPE_SLIDER:      opcode = WIDGET_SLIDER; break;
	case WTYPE_SPINCTRL:    opcode = WIDGET_STEPPER; break;
	case WTYPE_HYPERLINK:   opcode = WIDGET_LINK; break;
	case WTYPE_STATICBITMAP:opcode = WIDGET_IMAGE; break;
	case WTYPE_STATICLINE:  opcode = WIDGET_SEPARATOR; break;
	case WTYPE_SCROLLED:    opcode = WIDGET_SCROLLEDVIEWPORT; break;
	case WTYPE_NOTEBOOK:    opcode = WIDGET_NOTEBOOK; break;
	case WTYPE_GRID:        opcode = WIDGET_GRID; break;
	case WTYPE_MENUBAR:     opcode = WIDGET_MENUBAR; break;
	case WTYPE_MENU:        opcode = WIDGET_MENU; break;
	case WTYPE_TOOLBAR:     opcode = WIDGET_TOOLBAR; break;
	case WTYPE_STATUSBAR:   opcode = WIDGET_STATUSBAR; break;
	default: return;
	}
	if (opcode < 0 || opcode >= WAXEYE_OPCODE_COUNT) return;
	waxeye_prop_fn fn = waxeye_prop_table[opcode];
	if (fn) fn(sid, nid, pkey, type, val, len);
}

static void on_bind(uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t btype, const char *var, void *ud) {
	(void)sid; (void)nid; (void)pkey; (void)btype; (void)var; (void)ud;
}

static void on_done(uint16_t sid, void *ud) {
	(void)ud;
	g_surface_id = sid;
	log_info("on_done: surface %u tree parsed", sid);
	waxeye_surface_t *s = waxeye_surface_get(sid);
	if (s && s->frame) {
		log_info("on_done: showing frame for surface %u", sid);
		((wxFrame *)s->frame)->Show(true);
		facade_face_ready(g_waxeye.face, sid);
		log_info("on_done: FACE_READY sent for surface %u", sid);
	} else {
		log_warn("on_done: no frame for surface %u", sid);
	}
}

static void on_var(uint16_t sid, uint32_t nid, int32_t pkey,
                   uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)ud;
	on_prop(sid, nid, pkey, type, val, len, ud);
}

static void on_signal(uint16_t sid, const char *name,
                      uint8_t type, const void *val,
                      uint16_t len, void *ud) {
	(void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("on_signal: surface %u name='%s'", sid, name);
}

static void on_close(uint16_t sid, void *ud) {
	(void)ud;
	log_info("on_close: surface %u", sid);
	waxeye_surface_destroy(sid);
}

/* Phase 5/6: hide for replace — keep the wxFrame, just hide it. */
static void on_hide(uint16_t sid, uint8_t reason, void *ud) {
	(void)reason; (void)ud;
	waxeye_surface_t *surf = waxeye_surface_get(sid);
	log_info("on_hide: surface %u reason=%u", sid, reason);
	if (surf && surf->frame)
		((wxFrame *)surf->frame)->Hide();
}

static void on_close_ack(uint16_t sid, void *ud) {
	(void)sid; (void)ud;
}

static void on_capture(uint16_t sid, void *ud) {
	(void)ud;
	waxeye_surface_t *surf = waxeye_surface_get(sid);
	if (!surf || !surf->frame) {
		log_warn("on_capture: surface %u not ready", sid);
		facade_face_send_capture_image(g_waxeye.face, sid, NULL, 0);
		return;
	}

	wxFrame *frame = (wxFrame *)surf->frame;
	wxSize sz = frame->GetSize();
	wxBitmap bmp(sz.x, sz.y);
	wxMemoryDC mem;
	wxScreenDC screen;
	mem.Blit(0, 0, sz.x, sz.y, &screen,
	         frame->GetPosition().x, frame->GetPosition().y);
	mem.SelectObject(wxNullBitmap);

	wxImage img = bmp.ConvertToImage();
	wxMemoryOutputStream stream;
	if (!img.SaveFile(stream, wxBITMAP_TYPE_PNG)) {
		log_warn("on_capture: PNG encode failed for surface %u", sid);
		facade_face_send_capture_image(g_waxeye.face, sid, NULL, 0);
		return;
	}

	size_t len = stream.GetSize();
	unsigned char *buf = (unsigned char *)malloc(len);
	if (!buf) {
		facade_face_send_capture_image(g_waxeye.face, sid, NULL, 0);
		return;
	}
	stream.CopyTo(buf, len);

	log_info("on_capture: surface %u captured %zu bytes PNG", sid, len);
	facade_face_send_capture_image(g_waxeye.face, sid, buf, (uint32_t)len);
	free(buf);
}

static void on_config(uint16_t sid, uint8_t dialect, const char *content,
                       uint32_t len, void *ud) {
	(void)sid; (void)dialect; (void)content; (void)len; (void)ud;
	log_info("on_config: surface %u dialect=%u len=%u", sid, dialect, len);
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	if (level >= 0 && level <= 3)
		fprintf(stderr, "[waxeye %s] %s\n", lvl[level], msg);
}

class WaxeyeApp : public wxApp {
	wxTimer *m_timer;
public:
	bool OnInit() override {
		m_timer = new wxTimer(this, 1);
		Connect(1, wxEVT_TIMER, wxTimerEventHandler(WaxeyeApp::OnTimer));
		m_timer->Start(16);
		return true;
	}
	void OnTimer(wxTimerEvent &evt) {
		(void)evt;
		if (g_waxeye.face)
			facade_face_drain(g_waxeye.face);
	}
	int OnExit() override {
		m_timer->Stop();
		delete m_timer;
		return 0;
	}
};

wxIMPLEMENT_APP_NO_MAIN(WaxeyeApp);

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
		fprintf(stderr, "usage: waxeye --facaded-socket <uri> --session-id <id>\n");
		return 1;
	}

	char log_path[128];
	snprintf(log_path, sizeof(log_path), "/home/masque/dev/tmp/waxeye-%u.log", session_id);
	log_init(log_path);
	log_info("waxeye starting: uri=%s session=%u", uri, session_id);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	waxeye_dispatch_init();

	log_info("connecting to facaded...");
	facade_face_conn_t *face = facade_face_connect(uri, session_id);
	if (!face) {
		log_error("failed to connect to %s", uri);
		return 1;
	}
	g_waxeye.face = face;
	log_info("connected to facaded");

	uint32_t widgets[WAXEYE_OPCODE_COUNT];
	int count = 0;
	for (int i = 0; i < WAXEYE_OPCODE_COUNT; i++) {
		if (waxeye_create_table[i])
			widgets[count++] = i;
	}
	facade_face_set_capabilities(face, widgets, count, NULL, 0);

	facade_face_on_widget(face, on_widget, NULL);
	facade_face_on_prop(face, on_prop, NULL);
	facade_face_on_bind(face, on_bind, NULL);
	facade_face_on_done(face, on_done, NULL);
	facade_face_on_close(face, on_close, NULL);
	facade_face_on_close_ack(face, on_close_ack, NULL);
	facade_face_on_hide(face, on_hide, NULL);
	facade_face_on_capture(face, on_capture, NULL);
	facade_face_on_var(face, on_var, NULL);
	facade_face_on_signal(face, on_signal, NULL);
	facade_face_on_config(face, on_config, NULL);
	facade_face_set_log(face, on_log, NULL);

	char listen_path[128];
	snprintf(listen_path, sizeof(listen_path),
	         "unix:///tmp/waxeye-%u.sock", session_id);
	log_info("sending FACE_HELLO uri=%s", listen_path);
	facade_face_hello(face, listen_path);
	log_info("FACE_HELLO sent, entering wxApp loop");

	/* wxEntry never returns under normal operation */
	wxApp::SetInstance(new WaxeyeApp());
	wxEntry(argc, argv);

	log_info("wxEntry returned, sending close and waiting for ACK...");

	if (g_surface_id)
		facade_face_close(face, g_surface_id);

	/* Wait for ACK with timeout */
	for (int i = 0; i < 200; i++) {
		facade_face_drain(face);
		usleep(10000);
	}

	facade_face_disconnect(face);
	log_close();
	return 0;
}
