/* mock_face.c — non-GTK face for lifecycle integration tests (Scenarios 1–4).
 *
 * Speaks the real libfacade-face API. Behaviour via env:
 *   MOCK_PROMPT=ok|force     answer for Reopen Prompt (default ok)
 *   MOCK_USER_CLOSE_MS=N     if >0, send facade_face_close after tree ready
 *   MOCK_PID=path            write getpid() for crash tests
 */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include "../../facade/src/face/face.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>

static facade_face_conn_t *g_face;
static volatile int g_running = 1;
static uint16_t g_sid;
static int g_hidden;
static int g_prompt_seen;
static int g_hide_seen;

static void sighandler(int sig) {
	(void)sig;
	g_running = 0;
}

static void on_done(uint16_t sid, void *ud) {
	(void)ud;
	g_sid = sid;
	log_info("mock_face: DONE sid=%u — FACE_READY", sid);
	facade_face_ready(g_face, sid);

	const char *ms = getenv("MOCK_USER_CLOSE_MS");
	if (ms && atoi(ms) > 0) {
		int delay = atoi(ms);
		log_info("mock_face: auto user-close in %d ms", delay);
		usleep((useconds_t)delay * 1000);
		if (g_running) {
			log_info("mock_face: USER_CLOSE (hide-first + CMD_CLOSE)");
			g_hidden = 1;
			facade_face_close(g_face, sid);
		}
	}
}

static void on_hide(uint16_t sid, uint8_t reason, void *ud) {
	(void)ud;
	g_hide_seen++;
	g_hidden = 1;
	log_info("mock_face: HIDE sid=%u reason=%u", sid, reason);
}

static void on_close(uint16_t sid, void *ud) {
	(void)ud;
	log_info("mock_face: CLOSE/DESTROY sid=%u", sid);
	g_hidden = 1;
}

static void on_close_ack(uint16_t sid, void *ud) {
	(void)ud;
	log_info("mock_face: CLOSE_ACK sid=%u — exit", sid);
	g_running = 0;
}

static void on_prompt_reopen(uint16_t sid, uint8_t reason, uint32_t remaining,
                             const char *text, void *ud) {
	(void)ud;
	g_prompt_seen++;
	log_info("mock_face: PROMPT_REOPEN sid=%u reason=%u remaining=%u text='%s'",
	         sid, reason, remaining, text ? text : "");
	const char *mode = getenv("MOCK_PROMPT");
	int force = mode && strcmp(mode, "force") == 0;
	if (force) {
		log_info("mock_face: Force Close");
		facade_face_force_close(g_face, sid);
		g_running = 0;
	} else {
		log_info("mock_face: Reopen OK (unhide, no rebuild)");
		g_hidden = 0;
		facade_face_reopen_ok(g_face, sid);
	}
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lv[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	fprintf(stderr, "[mock_face %s] %s\n",
	        (level >= 0 && level <= 3) ? lv[level] : "?", msg);
}

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;
	const char *log_path = getenv("MOCK_LOG");
	if (!log_path) log_path = "log/mock_face.log";
	log_init(log_path);

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
	}
	if (!uri || !session_id) {
		fprintf(stderr, "usage: mock_face --facaded-socket URI --session-id N\n");
		return 1;
	}

	const char *pid_path = getenv("MOCK_PID");
	if (pid_path) {
		FILE *pf = fopen(pid_path, "w");
		if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }
	}

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("mock_face: connect %s session=%u", uri, session_id);
	g_face = facade_face_connect(uri, session_id);
	if (!g_face) {
		log_error("mock_face: connect failed");
		return 1;
	}

	facade_face_on_done(g_face, on_done, NULL);
	facade_face_on_hide(g_face, on_hide, NULL);
	facade_face_on_close(g_face, on_close, NULL);
	facade_face_on_close_ack(g_face, on_close_ack, NULL);
	facade_face_on_prompt_reopen(g_face, on_prompt_reopen, NULL);
	facade_face_set_log(g_face, on_log, NULL);

	char listen[128];
	snprintf(listen, sizeof(listen), "unix:///tmp/mock-face-%u.sock", session_id);
	facade_face_hello(g_face, listen);

	if (facade_face_wait_for_tree(g_face, 5000) <= 0) {
		log_error("mock_face: no tree in 5s");
		facade_face_disconnect(g_face);
		return 1;
	}

	while (g_running) {
		struct pollfd p = { facade_face_fd(g_face), POLLIN, 0 };
		if (poll(&p, 1, 100) > 0) {
			if (facade_face_drain(g_face) < 0) {
				log_warn("mock_face: drain error");
				break;
			}
		}
	}

	log_info("mock_face: exit prompt=%d hide=%d hidden=%d",
	         g_prompt_seen, g_hide_seen, g_hidden);
	facade_face_disconnect(g_face);
	log_close();
	return 0;
}
