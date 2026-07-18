/* mock_face.c */
/* Minimal face process for integration testing */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include "../../facade/src/log.h"
#include "../../facade/src/com/ipc.h"
#include "../../facade/src/com/ipc_client.h"
#include "../../facade/src/com/ipc_server.h"
#include "../../facade/src/com/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>

static void pack_u16(uint8_t *b, uint16_t v) { b[0]=v; b[1]=v>>8; }
static void pack_u32(uint8_t *b, uint32_t v) { b[0]=v; b[1]=v>>8; b[2]=v>>16; b[3]=v>>24; }
static uint16_t unpack_u16(const uint8_t *b) { return b[0]|(b[1]<<8); }
static uint32_t unpack_u32(const uint8_t *b) { return b[0]|(b[1]<<8)|(b[2]<<16)|(b[3]<<24); }

static int send_face_msg(ipc_client_t *c, uint8_t type, uint16_t sid,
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

static int send_app_msg(ipc_server_t *srv, int client, uint8_t type, uint16_t sid,
                    const uint8_t *payload, uint16_t plen) {
	uint8_t hdr[3];
	hdr[0] = type;
	pack_u16(hdr + 1, sid);
	size_t total = 3 + plen;
	uint8_t *buf = malloc(total);
	if (!buf) return -1;
	memcpy(buf, hdr, 3);
	if (plen > 0) memcpy(buf + 3, payload, plen);
	int rc = ipc_server_send(srv, client, buf, total);
	free(buf);
	return rc;
}

int main(int argc, char **argv) {
	log_init("tmp/mock_face.log");

	uint32_t session_id = 0;
	const char *facaded_uri = NULL;
	const char *repo = getenv("REPO");
	if (!repo) repo = ".";
	char listen_uri[256];
	snprintf(listen_uri, sizeof(listen_uri), "unix://%s/test/tmp/mock-face-test.sock", repo);
	const char *listen_path = "test/tmp/mock-face-test.sock";

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--session-id") == 0 && i+1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (strcmp(argv[i], "--facaded-socket") == 0 && i+1 < argc)
			facaded_uri = argv[++i];
	}

	char uri_buf[512];
	if (facaded_uri && strncmp(facaded_uri, "unix://", 7) == 0) {
		snprintf(uri_buf, sizeof(uri_buf), "%s", facaded_uri + 7);
		facaded_uri = uri_buf;
	}

	if (!facaded_uri || session_id == 0) {
		log_error("need --facaded-socket and --session-id");
		return 1;
	}

	/* Start listener for direct app connections */
	unlink(listen_path);
	ipc_server_t *srv = ipc_server_init(listen_path, 0);
	if (!srv) {
		log_error("failed to listen on %s", listen_path);
		return 1;
	}
	log_info("listening on %s", listen_path);

	/* Connect to facaded FACE socket */
	log_info("connecting to %s session=%u", facaded_uri, session_id);
	ipc_client_t *c = ipc_client_connect(facaded_uri);
	if (!c) {
		log_error("connect failed");
		ipc_server_destroy(srv);
		unlink(listen_path);
		return 1;
	}
	log_info("connected");

	/* FACE_HELLO: session_id(u32) + uri(str) */
	uint8_t payload[256];
	pack_u32(payload, session_id);
	uint16_t ulen = (uint16_t)strlen(listen_uri);
	pack_u16(payload + 4, ulen);
	memcpy(payload + 6, listen_uri, ulen);
	send_face_msg(c, MSG_FACE_HELLO, 0, payload, 6 + ulen);
	log_info("sent FACE_HELLO");

	/* Wait for NEW_SURFACE, then send FACE_READY */
	int ready = 0;
	int app_handle = -1;

	for (int i = 0; i < 300; i++) {
		/* Poll both facaded connection and listener */
		int facaded_fd = ipc_client_get_event_fd(c);
		int listen_fd = ipc_server_get_event_fd(srv);

		struct pollfd pfds[2];
		pfds[0].fd = facaded_fd;
		pfds[0].events = POLLIN;
		pfds[1].fd = listen_fd;
		pfds[1].events = POLLIN;
		int nfds = ready ? 2 : 1;

		if (poll(pfds, nfds, 100) <= 0) continue;

		/* Check facaded connection */
		if (pfds[0].revents & POLLIN) {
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
					send_face_msg(c, MSG_FACE_READY, 0, rp, 2);
					log_info("sent FACE_READY");
					ready = 1;
				}
			}
			ipc_event_free(evt);
		}

		/* Check listener for app connections */
		if (ready && (pfds[1].revents & POLLIN)) {
			ipc_event_t *evt = ipc_server_read_event(srv);
			if (!evt) continue;

			if (evt->type == IPC_EVENT_CONNECT) {
				app_handle = evt->client_handle;
				log_info("app connected handle=%d", app_handle);

				/* Send initial signal: MSG_FACE_SIGNAL
				 * payload: [name_len:2][name][type:1][value...] */
				{
					uint8_t sp[128];
					const char *sname = "click";
					uint16_t snlen = (uint16_t)strlen(sname);
					const char *sval = "clicked";
					uint16_t svlen = (uint16_t)strlen(sval);
					uint16_t off = 0;
					pack_u16(sp + off, snlen); off += 2;
					memcpy(sp + off, sname, snlen); off += snlen;
					sp[off++] = TAG_STRING;
					memcpy(sp + off, sval, svlen); off += svlen;
					send_app_msg(srv, app_handle, MSG_FACE_SIGNAL, 1, sp, off);
					log_info("sent signal click to app");
				}

				/* Send initial var: MSG_FACE_VAR
				 * payload: [name_len:2][name][type:1][value...] */
				{
					uint8_t vp[128];
					const char *vn = "greeting";
					uint16_t vlen = (uint16_t)strlen(vn);
					const char *vv = "hello from face";
					uint16_t vvl = (uint16_t)strlen(vv);
					uint16_t off = 0;
					pack_u16(vp + off, vlen); off += 2;
					memcpy(vp + off, vn, vlen); off += vlen;
					vp[off++] = TAG_STRING;
					memcpy(vp + off, vv, vvl); off += vvl;
					send_app_msg(srv, app_handle, MSG_FACE_VAR, 1, vp, off);
					log_info("sent var greeting=hello from face to app");
				}
			} else if (evt->type == IPC_EVENT_MSG) {
				uint8_t *m = (uint8_t *)evt->data;
				uint8_t mt = m[0];
				log_info("app msg type=%d handle=%d", mt, app_handle);

				if (mt == MSG_FACE_SIGNAL_SEND || mt == MSG_FACE_VAR_SET) {
					uint8_t vp[64];
					const char *vn = "counter";
					uint16_t vlen = (uint16_t)strlen(vn);
					const char *vv = "42";
					uint16_t vvl = (uint16_t)strlen(vv);
					uint16_t off = 0;
					pack_u16(vp + off, vlen); off += 2;
					memcpy(vp + off, vn, vlen); off += vlen;
					vp[off++] = TAG_STRING;
					memcpy(vp + off, vv, vvl); off += vvl;
					send_app_msg(srv, app_handle, MSG_FACE_VAR, 1, vp, off);
					log_info("sent var counter=42 to app");
				}
			} else if (evt->type == IPC_EVENT_DISCONNECT) {
				log_info("app disconnected");
				app_handle = -1;
			}
			ipc_event_free(evt);
		}

		if (ready && i > 5 && app_handle == -1 && i > 50) break;
	}

	ipc_client_destroy(c);
	ipc_server_destroy(srv);
	unlink(listen_path);
	log_info("done");
	log_close();
	return 0;
}
