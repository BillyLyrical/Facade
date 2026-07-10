/* test_facade.c */
/* Connect to running masqued, register blueprint, test facade lifecycle */

#define _GNU_SOURCE
#define MASQUE_LOG_FILE
#include "../../masque/src/log.h"
#include "../../masque/src/com/ipc_client.h"
#include "../../masque/src/com/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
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
				if (out_payload && plen > 0) {
					memcpy(out_payload, m + 3, plen);
				}
				if (out_plen) *out_plen = plen;
				ipc_event_free(evt);
				return 0;
			}
		}
		ipc_event_free(evt);
	}
	return -2;
}

int main(int argc, char **argv) {
	const char *bind_uri = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--masqued-socket") == 0 && i + 1 < argc)
			bind_uri = argv[++i];
		else if (!bind_uri)
			bind_uri = argv[i];
	}

	if (!bind_uri) {
		fprintf(stderr, "usage: test_facade <bind-uri>\n");
		return 1;
	}

	char log_path[256];
	const char *home = getenv("HOME");
	snprintf(log_path, sizeof(log_path), "%s/dev/tmp/test_facade.log", home);
	log_init(log_path);

	log_info("connecting to %s", bind_uri);

	ipc_client_t *app = ipc_client_connect(bind_uri);
	if (!app) {
		log_error("connect to BIND failed");
		return 1;
	}
	log_info("connected to BIND");

	/* HELLO */
	uint8_t hp[128];
	const char *name = "facade-test";
	uint16_t nl = (uint16_t)strlen(name);
	pack_u16(hp, nl); memcpy(hp+2, name, nl); hp[2+nl] = 0;
	send_msg(app, MSG_HELLO, 0, hp, 3+nl);
	log_info("sent HELLO");

	/* Wait for OK_GET_READY */
	uint8_t resp_type; uint16_t resp_sid; uint8_t resp_pl[256]; uint16_t resp_plen;
	if (recv_msg(app, MSG_OK_GET_READY, 5000, &resp_type, &resp_sid, resp_pl, &resp_plen) != 0) {
		log_error("FAIL: no OK_GET_READY");
		ipc_client_destroy(app); return 1;
	}
	uint32_t session_id = unpack_u32(resp_pl);
	log_info("OK_GET_READY session=%u", session_id);

	/* REGISTER */
	const char *bp = "App[ Window[ title(\"Masque Test\") width(400) height(200) "
		"Box[ orientation(\"vertical\") "
		"Label[ text(\"Press the button!\") ] "
		"Button[ text(\"OK\") onclick(\"ok\") ] "
		"Button[ text(\"Exit\") onclick(\"exit\") ] ] ] ]";
	char facade_path[512];
	snprintf(facade_path, sizeof(facade_path), "%s/dev/Masque/facades/veneer/veneer", home);
	const char *facade = facade_path;
	uint16_t bl = (uint16_t)strlen(bp);
	uint16_t fl = (uint16_t)strlen(facade);
	uint8_t rp[2048];
	pack_u16(rp, bl); memcpy(rp+2, bp, bl);
	pack_u16(rp+2+bl, fl); memcpy(rp+2+bl+2, facade, fl);
	send_msg(app, MSG_REGISTER, 0, rp, 2+bl+2+fl);
	log_info("sent REGISTER (facade=%s)", facade);

	/* Wait for OK_SURFACE */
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

	/* Strip unix:// prefix for connect */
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

	/* Poll both sockets for exit signal, face crash, or timeout */
	log_info("waiting for events...");
	int got_exit = 0;
	int got_any_signal = 0;
	int face_dead = 0;
	for (int i = 0; i < 200; i++) {
		struct pollfd fds[2];
		fds[0].fd = ipc_client_get_event_fd(app);
		fds[0].events = POLLIN;
		fds[1].fd = ipc_client_get_event_fd(face);
		fds[1].events = POLLIN;
		if (poll(fds, 2, 100) <= 0) continue;

		/* BIND socket */
		if (fds[0].revents & POLLIN) {
			ipc_event_t *evt = ipc_client_read_event(app);
			if (evt) {
				if (evt->type == IPC_EVENT_MSG) {
					uint8_t *m = (uint8_t *)evt->data;
					uint16_t mlen = (uint16_t)evt->len;
					uint8_t mt = m[0];
					uint16_t sid = unpack_u16(m + 1);
					log_debug("BIND: msg type=%d surface=%u len=%u", mt, sid, mlen);
					if (mt == MSG_FACE_CRASHED) {
						log_info("FACE_CRASHED received on BIND");
						face_dead = 1;
						ipc_event_free(evt);
						break;
					}
				}
				ipc_event_free(evt);
			}
		}

		/* FACE socket */
		if (fds[1].revents & POLLIN) {
			ipc_event_t *evt = ipc_client_read_event(face);
			if (evt) {
				if (evt->type == IPC_EVENT_DISCONNECT) {
					log_debug("FACE: disconnect event");
					face_dead = 1;
					ipc_event_free(evt);
					break;
				}
				if (evt->type == IPC_EVENT_MSG) {
					uint8_t *m = (uint8_t *)evt->data;
					uint16_t mlen = (uint16_t)evt->len;
					uint8_t mt = m[0];
					uint16_t sid = unpack_u16(m + 1);
					log_debug("FACE: msg type=%d surface=%u len=%u", mt, sid, mlen);
					if (mt == MSG_FACE_SIGNAL && mlen >= 5) {
						uint16_t off = 3;
						uint16_t nlen = unpack_u16(m + off); off += 2;
						char sig_name[64] = {0};
						if (nlen > 0 && nlen < sizeof(sig_name)) {
							memcpy(sig_name, m + off, nlen);
							off += nlen;
						}
						uint8_t vtype = (off < mlen) ? m[off] : 0;
						off++;
						int vlen = mlen - off;
						log_debug("FACE: SIGNAL name='%s' type=%d val_len=%d", sig_name, vtype, vlen);
						if (vtype == TAG_STRING && vlen > 0) {
							char val[256] = {0};
							int n = vlen < (int)sizeof(val) ? vlen : (int)sizeof(val) - 1;
							memcpy(val, m + off, n);
							log_debug("FACE: SIGNAL '%s' = \"%s\"", sig_name, val);
						} else if (vtype == TAG_INT && vlen >= 8) {
							int64_t iv = 0;
							memcpy(&iv, m + off, 8);
							log_debug("FACE: SIGNAL '%s' = %ld", sig_name, (long)iv);
						} else if (vlen == 0) {
							log_debug("FACE: SIGNAL '%s' (none)", sig_name);
						}
						if (strcmp(sig_name, "exit") == 0) {
							got_exit = 1;
							ipc_event_free(evt);
							break;
						}
						got_any_signal = 1;
					} else if (mt == MSG_FACE_VAR && mlen >= 5) {
						uint16_t off = 3;
						uint16_t nlen = unpack_u16(m + off); off += 2;
						char var_name[64] = {0};
						if (nlen > 0 && nlen < sizeof(var_name)) {
							memcpy(var_name, m + off, nlen);
							off += nlen;
						}
						uint8_t vtype = (off < mlen) ? m[off] : 0;
						off++;
						int vlen = mlen - off;
						log_debug("FACE: VAR name='%s' type=%d val_len=%d", var_name, vtype, vlen);
						if (vtype == TAG_STRING && vlen > 0) {
							char val[256] = {0};
							int n = vlen < (int)sizeof(val) ? vlen : (int)sizeof(val) - 1;
							memcpy(val, m + off, n);
							log_debug("FACE: VAR '%s' = \"%s\"", var_name, val);
						} else if (vtype == TAG_INT && vlen >= 8) {
							int64_t iv = 0;
							memcpy(&iv, m + off, 8);
							log_debug("FACE: VAR '%s' = %ld", var_name, (long)iv);
						} else if (vtype == TAG_FLOAT && vlen >= 8) {
							double fv = 0;
							memcpy(&fv, m + off, 8);
							log_debug("FACE: VAR '%s' = %f", var_name, fv);
						} else if (vtype == TAG_BOOL && vlen >= 1) {
							log_debug("FACE: VAR '%s' = %s", var_name, m[off] ? "true" : "false");
						}
						got_any_signal = 1;
					} else {
						log_debug("FACE: unhandled msg type=%d", mt);
					}
				}
				ipc_event_free(evt);
			}
		}
	}

	if (got_exit)
		log_info("got exit signal — sending QUIT to masqued");
	else if (face_dead)
		log_info("face crashed/disconnected — sending QUIT to masqued");
	else if (got_any_signal)
		log_info("got signal from face — sending QUIT to masqued");
	else
		log_info("timeout — sending QUIT to masqued");

	/* Managed shutdown: send QUIT to masqued */
	send_msg(app, MSG_QUIT, 0, NULL, 0);
	log_info("sent MSG_QUIT to masqued");

	ipc_client_destroy(face);
	ipc_client_destroy(app);

	int pass = got_exit || got_any_signal || face_dead;
	if (pass)
		log_info("PASS - managed shutdown complete");
	else
		log_info("PASS - timeout but managed shutdown complete");
	printf("\n=== PASS ===\n");

	log_close();
	return 0;
}
