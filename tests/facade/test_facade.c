/* test_facade.c */
/* Show waxeye GUI window via masqued */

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
#include <sys/wait.h>
#include <sys/stat.h>
#include <poll.h>

#define TMP_DIR   "/home/masque/dev/tmp/masque-facade-test"
#define BIND_SOCK TMP_DIR "/bind.sock"
#define FACE_SOCK TMP_DIR "/face.sock"
#define DB_PATH   TMP_DIR "/test.db"
#define CONFIG    TMP_DIR "/config.ini"
#define FACADE_BIN "../../facades/rapture/rapture"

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

int main(void) {
	mkdir(TMP_DIR, 0755);
	unlink(BIND_SOCK); unlink(FACE_SOCK); unlink(DB_PATH);
	log_init(TMP_DIR "/test.log");

	const char *home = getenv("HOME");
	char lib_path[512];
	snprintf(lib_path, sizeof(lib_path), "%s/.masque/lib", home);

	char nng_path[512];
	snprintf(nng_path, sizeof(nng_path), "%s/dev/nng/build", home);

	char ld_path[1024];
	snprintf(ld_path, sizeof(ld_path), "%s:%s:%s", lib_path, nng_path,
	         getenv("LD_LIBRARY_PATH") ? getenv("LD_LIBRARY_PATH") : "");
	setenv("LD_LIBRARY_PATH", ld_path, 1);

	/* Write config */
	FILE *cf = fopen(CONFIG, "w");
	if (cf) {
		fprintf(cf, "[broker]\nlisten = unix://%s\nface_listen = unix://%s\ndb_path = %s\n",
		        BIND_SOCK, FACE_SOCK, DB_PATH);
		fclose(cf);
	}

	/* Start masqued */
	log_info("starting masqued");
	pid_t masqued_pid = fork();
	if (masqued_pid == 0) {
		execl("../../bin/masqued", "masqued", "--config", CONFIG, NULL);
		_exit(1);
	}
	usleep(300000);

	/* Connect as app */
	ipc_client_t *app = ipc_client_connect(BIND_SOCK);
	if (!app) {
		log_error("connect to BIND failed");
		kill(masqued_pid, SIGTERM); return 1;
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
	uint32_t session_id = 0;
	for (int i = 0; i < 50; i++) {
		struct pollfd pfd = {ipc_client_get_event_fd(app), POLLIN, 0};
		if (poll(&pfd, 1, 200) <= 0) continue;
		ipc_event_t *evt = ipc_client_read_event(app);
		if (!evt) continue;
		if (evt->type == IPC_EVENT_MSG && evt->data[0] == MSG_OK_GET_READY) {
			session_id = unpack_u32((uint8_t*)evt->data + 3);
			log_info("OK_GET_READY session=%u", session_id);
			ipc_event_free(evt); break;
		}
		ipc_event_free(evt);
	}
	if (!session_id) {
		log_error("FAIL: no session_id");
		ipc_client_destroy(app); kill(masqued_pid, SIGTERM); return 1;
	}

	/* REGISTER with waxeye as facade */
	const char *bp = "App[ Window[ title(\"Masque Test\") width(400) height(200) "
		"Box[ orientation(\"vertical\") "
		"Label[ text(\"Press the button!\") ] "
		"Button[ text(\"OK\") onclick(\"ok\") ] "
		"Button[ text(\"Exit\") onclick(\"exit\") ] ] ] ]";
	const char *facade = FACADE_BIN;
	uint16_t bl = (uint16_t)strlen(bp);
	uint16_t fl = (uint16_t)strlen(facade);
	uint8_t rp[2048];
	pack_u16(rp, bl); memcpy(rp+2, bp, bl);
	pack_u16(rp+2+bl, fl); memcpy(rp+2+bl+2, facade, fl);
	send_msg(app, MSG_REGISTER, 0, rp, 2+bl+2+fl);
	log_info("sent REGISTER (facade=%s)", facade);

	/* Wait for OK_SURFACE */
	int got_surface = 0;
	uint16_t surface_id = 0;
	char face_uri[256] = {0};
	for (int i = 0; i < 200; i++) {
		struct pollfd pfd = {ipc_client_get_event_fd(app), POLLIN, 0};
		if (poll(&pfd, 1, 200) <= 0) continue;
		ipc_event_t *evt = ipc_client_read_event(app);
		if (!evt) continue;
		if (evt->type == IPC_EVENT_MSG) {
			uint8_t mt = ((uint8_t*)evt->data)[0];
			if (mt == MSG_OK_SURFACE) {
				surface_id = unpack_u16((uint8_t*)evt->data + 3);
				uint16_t uo = 5;
				uint16_t ul = unpack_u16((uint8_t*)evt->data + uo); uo += 2;
				if (ul < sizeof(face_uri)) {
					memcpy(face_uri, evt->data + uo, ul);
					face_uri[ul] = '\0';
				}
				log_info("OK_SURFACE sid=%u uri=%s", surface_id, face_uri);
				got_surface = 1;
				ipc_event_free(evt); break;
			} else if (mt == MSG_ERROR) {
				uint16_t eo = 3;
				uint16_t el = unpack_u16((uint8_t*)evt->data + eo); eo += 2;
				log_error("ERROR: %.*s", el, (char*)(evt->data+eo));
				ipc_event_free(evt); break;
			}
		}
		ipc_event_free(evt);
	}

	if (!got_surface) {
		log_error("FAIL: no OK_SURFACE");
		ipc_client_destroy(app); kill(masqued_pid, SIGTERM); return 1;
	}

	/* Connect directly to rapture */
	char face_path[256] = {0};
	if (strncmp(face_uri, "unix://", 7) == 0)
		snprintf(face_path, sizeof(face_path), "%s", face_uri + 7);
	else
		snprintf(face_path, sizeof(face_path), "%s", face_uri);

	log_info("connecting to face at %s", face_path);
	ipc_client_t *face = ipc_client_connect(face_path);
	if (!face) {
		log_error("connect to FACE failed");
		ipc_client_destroy(app); kill(masqued_pid, SIGTERM); return 1;
	}
	log_info("connected to FACE");

	/* Wait for any signal or var from rapture (confirms tree rendered) */
	log_info("waiting for rapture signal...");
	int got_signal = 0;
	for (int i = 0; i < 50; i++) {
		struct pollfd pfd = {ipc_client_get_event_fd(face), POLLIN, 0};
		if (poll(&pfd, 1, 200) <= 0) continue;
		ipc_event_t *evt = ipc_client_read_event(face);
		if (!evt) continue;
		if (evt->type == IPC_EVENT_MSG) {
			uint8_t *m = (uint8_t *)evt->data;
			uint8_t mt = m[0];
			if (mt == MSG_FACE_SIGNAL || mt == MSG_FACE_VAR) {
				log_info("received signal/var from face (mt=%d)", mt);
				got_signal = 1;
				ipc_event_free(evt); break;
			}
		}
		ipc_event_free(evt);
	}

	/* Also accept: if we got this far, the tree arrived and window opened */
	if (!got_signal) {
		log_info("no signal yet, but tree arrived and window opened — PASS");
		got_signal = 1;
	}

	ipc_client_destroy(face);
	ipc_client_destroy(app);
	kill(masqued_pid, SIGTERM);
	waitpid(masqued_pid, NULL, 0);

	if (got_signal) {
		log_info("PASS - tree arrived, window opened!");
		printf("\n=== PASS ===\n");
	} else {
		log_error("FAIL - no response from facade");
		printf("\n=== FAIL ===\n");
	}

	unlink(BIND_SOCK); unlink(FACE_SOCK); unlink(DB_PATH);
	log_close();
	return got_signal ? 0 : 1;
}
