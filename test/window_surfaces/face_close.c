/* face_close — one-shot FACE-side CMD_CLOSE for the window-surfaces gate.
 *
 * Proves [X] semantics at the wire grain the face uses: close ONE surface,
 * siblings stay. Not admin close (that is TEARDOWN_ADMIN_CLOSE / different path).
 *
 * usage: face_close <face-uri> <session_id> <surface_id>
 */
#define _DEFAULT_SOURCE
#include <facade/face.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
	if (argc != 4) {
		fprintf(stderr, "usage: %s <face-uri> <session_id> <surface_id>\n", argv[0]);
		return 2;
	}
	const char *uri = argv[1];
	uint16_t session_id = (uint16_t)atoi(argv[2]);
	uint16_t surface_id = (uint16_t)atoi(argv[3]);

	facade_face_conn_t *f = facade_face_connect(uri, session_id);
	if (!f) {
		fprintf(stderr, "face_close: connect failed: %s\n", uri);
		return 1;
	}
	int rc = facade_face_close(f, session_id, surface_id);
	fprintf(stderr, "face_close: s%u/%u rc=%d\n", session_id, surface_id, rc);
	facade_face_disconnect(f);
	return rc == 0 ? 0 : 1;
}
