/* observe_close.c — OBSERVE attach then CMD_CLOSE (read-only seat guard).
 *
 * An OBSERVE handle must never close the window: facaded ignores FACE_CLOSE
 * and REOPEN_RESULT from non-seat handles (surface_handle_is_seat in
 * session.c). This helper is the regression probe for that guard.
 */

#define _POSIX_C_SOURCE 200809L
#include <facade/face.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
	}
	if (!uri || !session_id) {
		fprintf(stderr, "usage: observe_close --facaded-socket URI --session-id N\n");
		return 2;
	}

	facade_face_conn_t *f = facade_face_connect(uri, session_id);
	if (!f) {
		fprintf(stderr, "connect failed\n");
		return 1;
	}

	uint8_t out_surf = 0;
	uint32_t out_sid = 0;
	int st = facade_face_attach(f, FACADE_FACE_ATTACH_OBSERVE,
	                            session_id, 0, "observer-close",
	                            &out_surf, &out_sid);
	printf("OBSERVED status=%d session=%u surface=%u\n", st, out_sid, out_surf);
	fflush(stdout);
	if (st != FACADE_FACE_ATTACH_OK) {
		facade_face_disconnect(f);
		return 1;
	}

	uint16_t sid = (uint16_t)(out_sid ? out_sid : session_id);
	uint16_t surf = out_surf;
	int crc = facade_face_close(f, sid, surf);
	printf("CLOSE_SENT rc=%d\n", crc);
	fflush(stdout);

	int rrc = facade_face_release(f, sid, surf, NULL, NULL);
	printf("RELEASED rc=%d\n", rrc);
	fflush(stdout);

	facade_face_disconnect(f);
	return 0;
}
