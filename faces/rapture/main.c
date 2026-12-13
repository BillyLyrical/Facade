/* main.c */
/* Rapture face — Clay + Raylib renderer */

#define _DEFAULT_SOURCE
#include "widget.h"
#include "rapture.h"
#include "../../facade/src/face/face.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#define FACADE_LOG_FILE

static RaptureTree tree;
static facade_face_conn_t *face = NULL;
static uint16_t g_session_id = 0;
static uint16_t g_surface_id = 0;
volatile int g_capture_pending = 0;
volatile uint16_t g_capture_surface = 0;
/* Shared with render_loop: broker close / user-close ACK / SIGTERM. */
volatile int g_running = 1;
volatile int g_shutdown = 0;
volatile int g_close_acked = 0;

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
	(void)sid;
	RaptureTree *t = ud;
	/* Node ids restart at 0 on every NEW_SURFACE — begin a fresh tree so
	 * hot-reload does not leave stale widgets from the previous blueprint. */
	if (nid == 0) rapture_tree_init(t);
	RaptureWidget *w = rapture_add(t, nid, wtype);
	if (t->count == 1) t->root_id = nid;
	if (w && child_ids && child_count > 0) {
		int n = child_count < RAPTURE_MAX_CHILDREN ? child_count : RAPTURE_MAX_CHILDREN;
		memcpy(w->children, child_ids, n * sizeof(uint32_t));
		w->child_count = n;
	}
	log_debug("rapture: widget type=%d node=%u children=%d", wtype, nid, w->child_count);
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                     uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)sid; (void)len;
	RaptureWidget *w = rapture_find(ud, nid);
	if (!w) return;
	switch (type) {
	case TAG_STRING:
		rapture_set_str(w, pkey, val ? (const char *)val : "");
		break;
	case TAG_INT:
		if (val && len >= 8) rapture_set_int(w, pkey, *(const int64_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= 8) rapture_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val) rapture_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	}
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                     uint8_t btype, const char *var, void *ud) {
	(void)sid; (void)nid; (void)pkey; (void)btype; (void)var; (void)ud;
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	g_session_id = session_id;
	g_surface_id = sid;
	log_info("rapture: surface %u tree done", sid);
	render_show();
	/* Reuse path (face-swap back to an idle rapture): broker sends
	 * NEW_SURFACE and waits for FACE_READY — not only on first boot. */
	facade_face_ready(face, session_id, sid);
	log_info("rapture: FACE_READY for s%u/%u (tree)", session_id, sid);
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)session_id; (void)sid; (void)len;
	RaptureWidget *w = rapture_find(ud, nid);
	if (!w) return;
	if (type == TAG_STRING && val)
		rapture_set_str(w, pkey, (const char *)val);
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name, uint8_t type,
                       const void *val, uint16_t len, void *ud) {
	(void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("rapture: signal '%s'", name);
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lvl[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	if (level >= 0 && level <= 3)
		fprintf(stderr, "[rapture %s] %s\n", lvl[level], msg);
}

static void sighandler(int sig) { (void)sig; g_running = 0; }

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect, const char *content,
                       uint32_t len, void *ud) {
	(void)sid; (void)ud;
	render_apply_stylesheet(dialect, content, len);
}

/* Broker-initiated destroy (teardown / SURFACE_GONE). Hide immediately and
 * exit the render loop — without this the window sits until face_kill_ms
 * SIGKILL (~20s). Hide-for-replace uses on_hide, not on_close. */
static void on_close(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	log_info("rapture: surface %u closed — shutting down", sid);
	render_hide();
	g_shutdown = 1;
	g_running = 0;
}

/* Phase 5/6: hide for replace — keep the raylib window, just hide it. */
static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud) {
	(void)sid; (void)ud;
	log_info("rapture: HIDE_SURFACE reason=%u", reason);
	render_hide();
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud) {
	(void)session_id; (void)sid; (void)ud;
	log_info("rapture: CLOSE_ACK — exit");
	g_close_acked = 1;
	g_shutdown = 1;
	g_running = 0;
}

static void on_capture(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	g_capture_surface = sid;
	g_capture_pending = 1;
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
		fprintf(stderr, "usage: rapture --facaded-socket <uri> --session-id <id>\n");
		return 1;
	}

	char log_path[128];
	snprintf(log_path, sizeof(log_path), "/home/clam/dev/tmp/rapture-%u.log", session_id);
	log_init(log_path);
	log_set_session(session_id);
	log_info("rapture starting: uri=%s session=%u", uri, session_id);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	rapture_tree_init(&tree);

	log_info("connecting to facaded...");
	face = facade_face_connect(uri, session_id);
	if (!face) {
		log_error("failed to connect to %s", uri);
		return 1;
	}
	log_info("connected to facaded");

	facade_face_on_widget(face, on_widget, &tree);
	facade_face_on_prop(face, on_prop, &tree);
	facade_face_on_bind(face, on_bind, &tree);
	facade_face_on_done(face, on_done, &tree);
	facade_face_on_close(face, on_close, NULL);
	facade_face_on_close_ack(face, on_close_ack, NULL);
	facade_face_on_hide(face, on_hide, NULL);
	facade_face_on_capture(face, on_capture, NULL);
	facade_face_on_var(face, on_var, &tree);
	facade_face_on_signal(face, on_signal, &tree);
	facade_face_set_log(face, on_log, NULL);
	facade_face_on_config(face, on_config, NULL);

	char listen_path[128];
	snprintf(listen_path, sizeof(listen_path),
	         "unix:///tmp/rapture-%u.sock", session_id);
	log_info("sending FACE_HELLO uri=%s", listen_path);
	facade_face_hello(face, listen_path);

	/* Wait for tree to arrive */
	log_info("waiting for tree...");
	for (int i = 0; i < 100; i++) {
		facade_face_drain(face);
		if (tree.count > 0) break;
		usleep(10000);
	}

	if (tree.count == 0) {
		log_error("no tree received");
		facade_face_disconnect(face);
		return 1;
	}

	/* Init Clay/Raylib and run render loop.
	 * FACE_READY is sent from on_done (first tree + any later rebuild). */
	render_set_tree(&tree);
	RaptureWidget *root = rapture_find(&tree, tree.root_id);
	render_init(root, face);

	render_loop(&tree, face, g_session_id, g_surface_id);

	facade_face_disconnect(face);
	log_close();
	return 0;
}
