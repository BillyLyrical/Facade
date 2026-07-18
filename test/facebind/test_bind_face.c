/* test_bind_face.c */
/* Integration test: facaded ↔ mock_face ↔ app */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include "../../facade/src/log.h"
#include "../../facade/src/com/ipc_client.h"
#include "../../facade/src/com/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <errno.h>
#include <poll.h>

#define TMP_DIR   "tmp/facade-test-bf"
#define BIND_SOCK TMP_DIR "/bind.sock"
#define FACE_SOCK TMP_DIR "/face.sock"
#define DB_PATH   TMP_DIR "/test.db"
#define MOCK_BIN  TMP_DIR "/mock_face"
#define MOCK_SRC  "tests/facebind/mock_face"

static void pack_u16(uint8_t *b, uint16_t v) { b[0]=v; b[1]=v>>8; }
static uint16_t unpack_u16(const uint8_t *b) { return b[0]|(b[1]<<8); }
static uint32_t unpack_u32(const uint8_t *b) { return b[0]|(b[1]<<8)|(b[2]<<16)|(b[3]<<24); }

static void cleanup(void) {
	unlink(BIND_SOCK); unlink(FACE_SOCK); unlink(DB_PATH);
	unlink(MOCK_BIN); rmdir(TMP_DIR);
}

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
	cleanup();
	mkdir(TMP_DIR, 0755);
	log_init(TMP_DIR "/test.log");
	log_info("integration test starting");

	if (access(MOCK_SRC, X_OK) != 0) {
		log_error("mock_face not found — run make first");
		return 1;
	}
	unlink(MOCK_BIN);
	if (link(MOCK_SRC, MOCK_BIN) != 0 && symlink(MOCK_SRC, MOCK_BIN) != 0) {
		log_error("cannot copy mock_face to %s", MOCK_BIN);
		return 1;
	}

	/* Write config for facaded */
	char cfg_path[256];
	snprintf(cfg_path, sizeof(cfg_path), "%s/config", TMP_DIR);
	FILE *cf = fopen(cfg_path, "w");
	if (cf) {
		fprintf(cf, "[broker]\nlisten = %s\nface_listen = %s\ndb_path = %s\n",
		        BIND_SOCK, FACE_SOCK, DB_PATH);
		fclose(cf);
	}

	/* Start facaded */
	log_info("starting facaded");
	pid_t facaded_pid = fork();
	if (facaded_pid == 0) {
		char ld_path[512];
		snprintf(ld_path, sizeof(ld_path), "%s/.facade/lib:%s/dev/nng/build", getenv("HOME"), getenv("HOME"));
		setenv("LD_LIBRARY_PATH", ld_path, 1);
		execl("src/facaded/facaded", "facaded", "--config", cfg_path, NULL);
		log_error("exec facaded failed");
		_exit(1);
	}
	usleep(300000);

	/* Connect as app */
	ipc_client_t *app = ipc_client_connect(BIND_SOCK);
	if (!app) {
		log_error("connect to BIND failed");
		kill(facaded_pid, SIGTERM); cleanup(); return 1;
	}
	log_info("connected to BIND");

	/* HELLO */
	uint8_t hp[128];
	const char *name = "test-app";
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
		ipc_client_destroy(app); kill(facaded_pid, SIGTERM); cleanup(); return 1;
	}

	/* REGISTER: blueprint text + face_pref */
	/* facaded will spawn mock_face via posix_spawn */
	const char *bp = "App[]\n  Window[ title(\"test\") ]\n    Box[ orientation(\"vertical\") ]\n      Label[ text(\"hello\") ]\n";
	const char *face = MOCK_BIN;
	uint16_t bl = (uint16_t)strlen(bp);
	uint16_t fl = (uint16_t)strlen(face);
	uint8_t rp[1024];
	pack_u16(rp, bl); memcpy(rp+2, bp, bl);
	pack_u16(rp+2+bl, fl); memcpy(rp+2+bl+2, face, fl);
	send_msg(app, MSG_REGISTER, 0, rp, 2+bl+2+fl);
	log_info("sent REGISTER");

	/* Wait for OK_SURFACE */
	int pass = 0;
	for (int i = 0; i < 100; i++) {
		struct pollfd pfd = {ipc_client_get_event_fd(app), POLLIN, 0};
		if (poll(&pfd, 1, 200) <= 0) continue;
		ipc_event_t *evt = ipc_client_read_event(app);
		if (!evt) continue;
		if (evt->type == IPC_EVENT_MSG) {
			uint8_t mt = ((uint8_t*)evt->data)[0];
			if (mt == MSG_OK_SURFACE) {
				uint16_t sid = unpack_u16((uint8_t*)evt->data + 3);
				uint16_t uo = 5;
				uint16_t ul = unpack_u16((uint8_t*)evt->data + uo);
				uo += 2;
				log_info("OK_SURFACE sid=%u uri=%.*s", sid, ul, (char*)(evt->data+uo));
				pass = 1;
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

	ipc_client_destroy(app);
	kill(facaded_pid, SIGTERM); waitpid(facaded_pid, NULL, 0);

	if (pass)
		log_info("PASS");
	else
		log_error("FAIL");

	cleanup();
	log_close();
	return pass ? 0 : 1;
}
