/* mid_replace_take.c — deterministic mid-replace TAKE helper for test/ctl.
 *
 * Arms FACE_ATTACH(TAKE) and pauses before FACE_HELLO so the test can send
 * app QUIT while the surface is in SURFACE_REPLACING, then proceeds with
 * FACE_HELLO + FACE_RELEASE to verify facaded handles late frames cleanly.
 *
 * --mode arm-disconnect: arm TAKE then drop the socket without FACE_HELLO.
 * Broker must restore prev_face_type and respawn it (attach_cancel_pending),
 * never the cancelled caller (facade-ctl).
 */

#define _POSIX_C_SOURCE 200809L
#include <facade/face.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void on_done(uint16_t sid, uint16_t surf, void *ud) {
	(void)sid; (void)surf; (void)ud;
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;
	int mode_disconnect = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
			i++;
			if (strcmp(argv[i], "arm-disconnect") == 0)
				mode_disconnect = 1;
		}
	}
	if (!uri || !session_id) {
		fprintf(stderr, "usage: mid_replace_take --facaded-socket URI --session-id N\n");
		return 2;
	}

	facade_face_conn_t *f = facade_face_connect(uri, session_id);
	if (!f) {
		fprintf(stderr, "connect failed\n");
		return 1;
	}
	facade_face_on_done(f, on_done, NULL);

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_attach(f, FACADE_FACE_ATTACH_TAKE,
	                            session_id, 0, "facade-ctl",
	                            &out_surf, &out_sid);
	printf("ARMED status=%d session=%u surface=%u\n", st, out_sid, out_surf);
	fflush(stdout);
	if (st != FACADE_FACE_ATTACH_OK) {
		facade_face_disconnect(f);
		return 1;
	}

	if (mode_disconnect) {
		/* Pre-hello TAKE cancel: see face_handlers.c attach_cancel_pending. */
		printf("DISCONNECTING\n");
		fflush(stdout);
		facade_face_disconnect(f);
		return 0;
	}

	/* Wait for parent test to finish app QUIT while surface is REPLACING. */
	char buf[64];
	if (!fgets(buf, sizeof(buf), stdin)) {
		facade_face_disconnect(f);
		return 0;
	}

	char listen[128];
	snprintf(listen, sizeof(listen), "unix:///tmp/mid-replace-take-%d.sock", (int)getpid());
	int hrc = facade_face_hello(f, listen);
	int trc = (hrc == 0) ? facade_face_wait_for_tree(f, 1000) : -1;
	int rrc = facade_face_release(f, out_sid ? out_sid : session_id,
	                              out_surf, NULL, NULL);
	printf("AFTER hello=%d tree=%d release=%d\n", hrc, trc, rrc);
	fflush(stdout);

	facade_face_disconnect(f);
	unlink(listen + 7);
	return 0;
}
