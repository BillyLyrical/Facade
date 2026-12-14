/* example_facade.c — Minimal Facade face using libfacade-face */

#include <facade/facade-face.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>

static volatile int running = 1;

/* Topology A: callbacks key (session_id, surface_id). */
static void on_widget(uint16_t session_id, uint16_t surface_id,
                      int32_t type, uint32_t nid, uint8_t child_count,
                      const uint32_t *child_ids, void *ud) {
	(void)child_count; (void)child_ids; (void)ud;
	printf("s%u/%u: widget type=%d node=%u\n", session_id, surface_id, type, nid);
}

static void on_prop(uint16_t session_id, uint16_t surface_id, uint32_t nid,
                    int32_t pk, uint8_t type, const void *val, uint16_t len,
                    void *ud) {
	(void)session_id; (void)surface_id; (void)nid; (void)pk;
	(void)type; (void)val; (void)len; (void)ud;
}

static void on_done(uint16_t session_id, uint16_t surface_id, void *ud) {
	(void)ud;
	printf("s%u/%u: tree ready\n", session_id, surface_id);
}

static void on_var(uint16_t session_id, uint16_t surface_id, uint32_t nid,
                   int32_t pk, uint8_t type, const void *val, uint16_t len,
                   void *ud) {
	(void)type; (void)val; (void)len; (void)ud;
	printf("s%u/%u: var node=%u key=%d\n", session_id, surface_id, nid, pk);
}

static void on_signal(uint16_t session_id, uint16_t surface_id,
                      const char *name, uint8_t type, const void *val,
                      uint16_t len, void *ud) {
	facade_face_conn_t *f = ud;
	printf("s%u/%u: signal '%s'\n", session_id, surface_id, name);
	facade_face_send_var_string(f, session_id, surface_id, "counter", "42");
}

static void on_log(int level, const char *msg, void *ud) {
	const char *levels[] = {"ERR", "WRN", "INF", "DBG", "TRC"};
	(void)ud;
	if (level >= 0 && level <= 4)
		fprintf(stderr, "[%s] %s\n", levels[level], msg);
}

static void on_sigint(int sig) {
	(void)sig;
	running = 0;
}

int main(int argc, char **argv) {
	if (argc < 3) {
		fprintf(stderr, "usage: example_face <facaded_uri> <session_id>\n");
		return 1;
	}

	signal(SIGINT, on_sigint);

	const char *uri = argv[1];
	uint32_t session_id = (uint32_t)atoi(argv[2]);

	facade_face_conn_t *f = facade_face_connect(uri, session_id);
	if (!f) {
		fprintf(stderr, "connect failed\n");
		return 1;
	}

	/* Declare capabilities */
	uint32_t widgets[] = {3, 5, 6, 18}; /* Window, Box, Label, Button */
	facade_face_set_capabilities(f, widgets, 4, NULL, 0);

	/* Register callbacks */
	facade_face_set_log(f, on_log, NULL);
	facade_face_on_widget(f, on_widget, NULL);
	facade_face_on_prop(f, on_prop, NULL);
	facade_face_on_done(f, on_done, NULL);
	facade_face_on_var(f, on_var, NULL);
	facade_face_on_signal(f, on_signal, f);

	/* Tell facaded we're ready */
	const char *listen_uri = "unix:///tmp/example-face.sock";
	facade_face_hello(f, listen_uri);

	printf("face connected, processing events...\n");

	while (running) {
		facade_face_poll(f, 50);
		facade_face_drain(f);
	}

	facade_face_disconnect(f);
	return 0;
}
