/* mock_face.c */
/* Minimal face process for integration testing */

#define _GNU_SOURCE
#define MASQUE_LOG_FILE
#include "../../src/log.h"
#include "../../src/com/ipc_client.h"
#include "../../src/com/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>

static void pack_u16(uint8_t *b, uint16_t v) { b[0]=v; b[1]=v>>8; }
static void pack_u32(uint8_t *b, uint32_t v) { b[0]=v; b[1]=v>>8; b[2]=v>>16; b[3]=v>>24; }
static uint32_t unpack_u32(const uint8_t *b) { return b[0]|(b[1]<<8)|(b[2]<<16)|(b[3]<<24); }

static int send_msg(ipc_client_t *c, uint8_t type, uint16_t sid,
                    const uint8_t *payload, uint16_t plen) {
	uint8_t hdr[3];
	hdr[0] = type;
	pack_u16(hdr + 1, sid);
	size_t total = 3 + plen;
	uint8_t *buf = malloc(total);
	if (!buf) return -1;
	memcpy(buf, hdr, 3);
	if (plen > 0) memcpy(buf + 3, payload, plen);
	int rc = ipc_client_send(c, buf, total);
	free(buf);
	return rc;
}

int main(int argc, char **argv) {
	log_init("/home/masque/dev/tmp/mock_face.log");

	uint32_t session_id = 0;
	const char *masqued_uri = NULL;
	const char *listen_uri = "unix:///home/masque/dev/tmp/mock-face-test.sock";

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--session-id") == 0 && i+1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (strcmp(argv[i], "--masqued-socket") == 0 && i+1 < argc)
			masqued_uri = argv[++i];
	}

	/* Strip unix:// prefix */
	char uri_buf[512];
	if (masqued_uri && strncmp(masqued_uri, "unix://", 7) == 0) {
		snprintf(uri_buf, sizeof(uri_buf), "%s", masqued_uri + 7);
		masqued_uri = uri_buf;
	}

	if (!masqued_uri || session_id == 0) {
		log_error("need --masqued-socket and --session-id");
		return 1;
	}

	log_info("connecting to %s session=%u", masqued_uri, session_id);
	ipc_client_t *c = ipc_client_connect(masqued_uri);
	if (!c) {
		log_error("connect failed");
		return 1;
	}
	log_info("connected");

	/* FACE_HELLO: session_id(u32) + uri(str) */
	uint8_t payload[256];
	pack_u32(payload, session_id);
	uint16_t ulen = (uint16_t)strlen(listen_uri);
	pack_u16(payload + 4, ulen);
	memcpy(payload + 6, listen_uri, ulen);
	send_msg(c, MSG_FACE_HELLO, 0, payload, 6 + ulen);
	log_info("sent FACE_HELLO");

	/* Wait for NEW_SURFACE, then send FACE_READY */
	int ready = 0;
	for (int i = 0; i < 100; i++) {
		int fd = ipc_client_get_event_fd(c);
		struct pollfd pfd = {fd, POLLIN, 0};
		if (poll(&pfd, 1, 100) <= 0) continue;

		ipc_event_t *evt = ipc_client_read_event(c);
		if (!evt) continue;

		if (evt->type == IPC_EVENT_MSG) {
			uint8_t *m = (uint8_t *)evt->data;
			uint8_t mt = m[0];
			if (mt == MSG_NEW_SURFACE) {
				uint32_t tree_len = unpack_u32(m + 3);
				log_info("NEW_SURFACE tree=%u bytes", tree_len);

				uint8_t rp[2];
				pack_u16(rp, 1);
				send_msg(c, MSG_FACE_READY, 0, rp, 2);
				log_info("sent FACE_READY");
				ready = 1;
			} else if (mt == MSG_FACE_VAR_SET || mt == MSG_FACE_SIGNAL_SEND) {
				log_info("app msg type=%d", mt);
				uint8_t vp[64];
				const char *vn = "counter";
				uint16_t vlen = (uint16_t)strlen(vn);
				pack_u16(vp, vlen);
				memcpy(vp + 2, vn, vlen);
				vp[2 + vlen] = TAG_STRING;
				const char *vv = "42";
				uint16_t vvl = (uint16_t)strlen(vv);
				pack_u16(vp + 2 + vlen + 1, vvl);
				memcpy(vp + 2 + vlen + 1 + 2, vv, vvl);
				send_msg(c, MSG_FACE_VAR, 1, vp, 2 + vlen + 1 + 2 + vvl);
				log_info("sent var counter=42");
			}
		}
		ipc_event_free(evt);

		if (ready && i > 5) break;
	}

	ipc_client_destroy(c);
	log_info("done");
	log_close();
	return 0;
}
