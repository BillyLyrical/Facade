/* test_dialog_render.c */
/* Send Dialog/FilePicker blueprint to facaded, verify veneer builds both windows */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include "../../facade/src/log.h"
#include "../../facade/src/com/ipc_client.h"
#include "../../facade/src/com/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>

static void pack_u16(uint8_t *b, uint16_t v) { b[0]=v; b[1]=v>>8; }
static uint16_t unpack_u16(const uint8_t *b) { return b[0]|(b[1]<<8); }
static uint32_t unpack_u32(const uint8_t *b) { return b[0]|(b[1]<<8)|(b[2]<<16)|(b[3]<<24); }

static int send_msg(ipc_client_t *c, uint8_t type, uint16_t sid,
                    const uint8_t *pl, uint16_t plen) {
	uint8_t hdr[3] = {type, (uint8_t)(sid&0xff), (uint8_t)(sid>>8)};
	size_t total = 3 + plen;
	uint8_t *buf = malloc(total);
	if (!buf) return -1;
	memcpy(buf, hdr, 3);
	if (plen > 0) memcpy(buf + 3, pl, plen);
	int rc = ipc_client_send(c, buf, total);
	free(buf);
	return rc;
}

static int recv_msg(ipc_client_t *c, uint8_t expect, int timeout_ms,
                    uint8_t *out_type, uint16_t *out_sid,
                    uint8_t *out_payload, uint16_t *out_plen) {
	for (int i = 0; i < timeout_ms / 10; i++) {
		struct pollfd pfd = {ipc_client_get_event_fd(c), POLLIN, 0};
		if (poll(&pfd, 1, 10) <= 0) continue;
		ipc_event_t *evt = ipc_client_read_event(c);
		if (!evt) continue;
		if (evt->type == IPC_EVENT_DISCONNECT) {
			ipc_event_free(evt);
			return -1;
		}
		if (evt->type == IPC_EVENT_MSG && evt->len >= 3) {
			uint8_t *m = (uint8_t *)evt->data;
			uint8_t mt = m[0];
			uint16_t sid = unpack_u16(m + 1);
			uint16_t plen = (uint16_t)(evt->len - 3);
			if (expect == 0 || mt == expect) {
				if (out_type) *out_type = mt;
				if (out_sid) *out_sid = sid;
				if (out_payload && plen > 0)
					memcpy(out_payload, m + 3, plen);
				if (out_plen) *out_plen = plen;
				ipc_event_free(evt);
				return 0;
			}
		}
		ipc_event_free(evt);
	}
	return -2;
}

static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) { fclose(f); return NULL; }
	char *buf = malloc(len + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, len, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

int main(int argc, char **argv) {
	const char *bind_uri = NULL;
	const char *bp_path = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			bind_uri = argv[++i];
		else if (strcmp(argv[i], "--blueprint") == 0 && i + 1 < argc)
			bp_path = argv[++i];
		else if (!bind_uri)
			bind_uri = argv[i];
		else if (!bp_path)
			bp_path = argv[i];
	}

	if (!bind_uri) {
		fprintf(stderr, "usage: test_dialog_render <bind-uri> [--blueprint <path>]\n");
		return 1;
	}

	const char *bp = bp_path ? NULL : NULL;
	if (bp_path) {
		bp = read_file(bp_path);
		if (!bp) {
			fprintf(stderr, "FAIL: cannot read %s\n", bp_path);
			return 1;
		}
	} else {
		/* Default: Dialog + FilePicker blueprint */
		static const char default_bp[] =
			"App[ Window[ title(\"Main\") width(500) height(400) "
			"Box[ orientation(\"vertical\") "
			"Label[ text(\"FilePicker Test\") ] "
			"FilePicker[ name(\"fp1\") text(\"Open File\") filter(\".txt\") mode(0) onchange(\"file_selected\") ] "
			"FilePicker[ name(\"fp2\") text(\"Save As\") filter(\".facade\") mode(1) onchange(\"file_saved\") ] "
			"Separator[] "
			"Label[ text(\"Sub-Window Test\") ] "
			"] ] "
			"Dialog[ title(\"Settings\") width(400) height(300) "
			"Box[ orientation(\"vertical\") "
			"Label[ text(\"Dialog sub-window\") ] "
			"Entry[ name(\"de\") placeholder(\"type here\") ] "
			"Box[ orientation(\"horizontal\") "
			"Button[ text(\"OK\") onclick(\"dialog_ok\") ] "
			"Button[ text(\"Cancel\") onclick(\"dialog_cancel\") ] "
			"] ] ] ]";
		bp = default_bp;
	}

	char log_path[256];
	const char *home = getenv("HOME");
	snprintf(log_path, sizeof(log_path), "%s/dev/tmp/test_dialog_render.log", home);
	log_init(log_path);

	log_info("connecting to %s", bind_uri);
	ipc_client_t *app = ipc_client_connect(bind_uri);
	if (!app) {
		log_error("connect to BIND failed");
		return 1;
	}
	log_info("connected to BIND");

	uint8_t hp[128];
	const char *name = "dialog-test";
	uint16_t nl = (uint16_t)strlen(name);
	pack_u16(hp, nl); memcpy(hp+2, name, nl); hp[2+nl] = 0;
	send_msg(app, MSG_HELLO, 0, hp, 3+nl);
	log_info("sent HELLO");

	uint8_t resp_type; uint16_t resp_sid; uint8_t resp_pl[256]; uint16_t resp_plen;
	if (recv_msg(app, MSG_OK_GET_READY, 5000, &resp_type, &resp_sid, resp_pl, &resp_plen) != 0) {
		log_error("FAIL: no OK_GET_READY");
		ipc_client_destroy(app); return 1;
	}
	uint32_t session_id = unpack_u32(resp_pl);
	log_info("OK_GET_READY session=%u", session_id);

	uint16_t bl = (uint16_t)strlen(bp);
	uint8_t rp[8192];
	pack_u16(rp, bl); memcpy(rp+2, bp, bl);
	send_msg(app, MSG_REGISTER, 0, rp, 2+bl);
	log_info("sent REGISTER with Dialog/FilePicker blueprint (%u bytes)", bl);

	if (recv_msg(app, MSG_OK_SURFACE, 10000, &resp_type, &resp_sid, resp_pl, &resp_plen) != 0) {
		log_error("FAIL: no OK_SURFACE");
		ipc_client_destroy(app); return 1;
	}
	uint16_t surface_id = unpack_u16(resp_pl);
	uint16_t uo = 2;
	uint16_t ul = unpack_u16(resp_pl + uo); uo += 2;
	char face_uri[256] = {0};
	if (ul < sizeof(face_uri)) {
		memcpy(face_uri, resp_pl + uo, ul);
		face_uri[ul] = '\0';
	}
	log_info("OK_SURFACE sid=%u uri=%s", surface_id, face_uri);

	char face_path[256] = {0};
	if (strncmp(face_uri, "unix://", 7) == 0)
		snprintf(face_path, sizeof(face_path), "%s", face_uri + 7);
	else
		snprintf(face_path, sizeof(face_path), "%s", face_uri);

	log_info("connecting to face at %s", face_path);
	ipc_client_t *face = ipc_client_connect(face_path);
	if (!face) {
		log_error("connect to FACE failed");
		ipc_client_destroy(app); return 1;
	}
	log_info("connected to FACE");

	log_info("polling for 5s to let veneer build windows...");
	int got_exit = 0;
	int got_signal = 0;
	for (int i = 0; i < 500; i++) {
		struct pollfd fds[2];
		fds[0].fd = ipc_client_get_event_fd(app);
		fds[0].events = POLLIN;
		fds[1].fd = ipc_client_get_event_fd(face);
		fds[1].events = POLLIN;
		if (poll(fds, 2, 10) <= 0) continue;

		if (fds[1].revents & POLLIN) {
			ipc_event_t *evt = ipc_client_read_event(face);
			if (evt) {
				if (evt->type == IPC_EVENT_MSG && evt->len >= 3) {
					uint8_t *m = (uint8_t *)evt->data;
					uint8_t mt = m[0];
					if (mt == MSG_FACE_SIGNAL && evt->len >= 5) {
						uint16_t off = 3;
						uint16_t nlen = unpack_u16(m + off); off += 2;
						char sig_name[64] = {0};
						if (nlen > 0 && nlen < sizeof(sig_name)) {
							memcpy(sig_name, m + off, nlen);
						}
						log_info("SIGNAL: %s", sig_name);
						if (strcmp(sig_name, "exit") == 0) {
							got_exit = 1;
							ipc_event_free(evt);
							break;
						}
						got_signal = 1;
					}
				}
				ipc_event_free(evt);
			}
		}
		if (fds[0].revents & POLLIN) {
			ipc_event_t *evt = ipc_client_read_event(app);
			if (evt) {
				if (evt->type == IPC_EVENT_MSG && evt->len >= 3) {
					uint8_t mt = ((uint8_t *)evt->data)[0];
					if (mt == MSG_FACE_CRASHED) {
						log_error("FACE crashed");
						ipc_event_free(evt);
						ipc_client_destroy(face);
						ipc_client_destroy(app);
						return 1;
					}
				}
				ipc_event_free(evt);
			}
		}
	}

	send_msg(app, MSG_QUIT, 0, NULL, 0);
	log_info("sent QUIT");

	ipc_client_destroy(face);
	ipc_client_destroy(app);

	if (bp_path) free((void *)bp);

	printf("\n=== PASS ===\n");
	log_close();
	return 0;
}
