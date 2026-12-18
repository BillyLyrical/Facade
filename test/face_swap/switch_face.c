/* switch_face — one-shot admin driver for the face-swap gate.
 *
 * Takes the same wire path visage's Try button uses: HELLO(admin) then
 * CMD_SWITCH_FACE, through libfacade-bind. Send status only — whether
 * the face actually swapped is the gate script's job (facade-ctl
 * sessions). Keep wire and observation apart.
 *
 * Hello name "switch-face" is paired with [prefs] admin in the gate's
 * config; the broker is fail-closed on unlisted names (silently demoted,
 * swap becomes a no-op).
 *
 * usage: switch_face <bind-uri> <face_type> [app_filter]
 *   app_filter: omit/empty = all surfaces
 */
#define _DEFAULT_SOURCE
#include <facade/bind.h>
#include <stdio.h>

int main(int argc, char **argv) {
	if (argc < 3 || argc > 4) {
		fprintf(stderr, "usage: %s <bind-uri> <face_type> [app_filter]\n",
		        argv[0]);
		return 2;
	}
	const char *uri = argv[1];
	const char *face = argv[2];
	const char *filter = (argc > 3) ? argv[3] : NULL;

	facade_bind_t *b = facade_bind_connect(uri);
	if (!b) {
		fprintf(stderr, "switch_face: connect failed: %s\n", uri);
		return 1;
	}
	if (facade_bind_hello(b, "switch-face", 1) != 0) {
		fprintf(stderr, "switch_face: hello failed (is 'switch-face' in [prefs] admin?)\n");
		facade_bind_disconnect(b);
		return 1;
	}
	/* Same connection, so the broker sees HELLO before the command;
	 * the poll just keeps the stream settled around the send. */
	facade_bind_poll(b, 300);

	int rc = facade_bind_cmd_switch_face(b, face, filter);
	fprintf(stderr, "switch_face: '%s' send rc=%d\n", face, rc);

	facade_bind_poll(b, 300);
	facade_bind_disconnect(b);
	return rc == 0 ? 0 : 1;
}
