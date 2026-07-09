/* example_facade.c — Minimal Masque facade using libmasque-face */

#include <masque/masque-face.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>

static volatile int running = 1;

static void on_widget(uint16_t sid, int32_t type, uint32_t nid, void *ud) {
	printf("surface %u: widget type=%d node=%u\n", sid, type, nid);
}

static void on_prop(uint16_t sid, uint32_t nid, int32_t pk,
                     uint8_t type, const void *val, uint16_t len, void *ud) {
	/* silently consume props */
}

static void on_done(uint16_t sid, void *ud) {
	printf("surface %u: tree ready\n", sid);
}

static void on_var(uint16_t sid, uint32_t nid, int32_t pk,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	printf("surface %u: var node=%u key=%d\n", sid, nid, pk);
}

static void on_signal(uint16_t sid, const char *name,
                       uint8_t type, const void *val,
                       uint16_t len, void *ud) {
	printf("surface %u: signal '%s'\n", sid, name);

	/* Echo back a var update */
	masque_face_conn_t *f = ud;
	masque_face_send_var_string(f, sid, "counter", "42");
}

static void on_log(int level, const char *msg, void *ud) {
	const char *levels[] = {"ERR", "WRN", "INF", "DBG", "TRC"};
	if (level >= 0 && level <= 4)
		fprintf(stderr, "[%s] %s\n", levels[level], msg);
}

static void on_sigint(int sig) {
	(void)sig;
	running = 0;
}

int main(int argc, char **argv) {
	if (argc < 3) {
		fprintf(stderr, "usage: example_facade <masqued_uri> <session_id>\n");
		return 1;
	}

	signal(SIGINT, on_sigint);

	const char *uri = argv[1];
	uint32_t session_id = (uint32_t)atoi(argv[2]);

	masque_face_conn_t *f = masque_face_connect(uri, session_id);
	if (!f) {
		fprintf(stderr, "connect failed\n");
		return 1;
	}

	/* Declare capabilities */
	uint32_t widgets[] = {3, 5, 6, 18}; /* Window, Box, Label, Button */
	masque_face_set_capabilities(f, widgets, 4, NULL, 0);

	/* Register callbacks */
	masque_face_set_log(f, on_log, NULL);
	masque_face_on_widget(f, on_widget, NULL);
	masque_face_on_prop(f, on_prop, NULL);
	masque_face_on_done(f, on_done, NULL);
	masque_face_on_var(f, on_var, NULL);
	masque_face_on_signal(f, on_signal, f);

	/* Tell masqued we're ready */
	const char *listen_uri = "unix:///tmp/example-facade.sock";
	masque_face_hello(f, listen_uri);

	printf("facade connected, processing events...\n");

	int tree_ready = 0;
	while (running) {
		masque_face_poll(f, 50);
		masque_face_drain(f);

		if (tree_ready) {
			/* Signal ready for all active surfaces */
			masque_face_ready(f, 1);
			tree_ready = 0;
		}
	}

	masque_face_disconnect(f);
	return 0;
}
