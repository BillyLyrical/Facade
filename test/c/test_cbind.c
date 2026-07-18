/* test_cbind.c — C SDK integration test: app via facade-bind.h → facaded → mock_face */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include <facade/facade-bind.h>
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <errno.h>
#include <poll.h>

static char TMP_DIR[256];
#define BIND_SOCK TMP_DIR "/bind.sock"
#define FACE_SOCK TMP_DIR "/face.sock"
#define DB_PATH   TMP_DIR "/test.db"
#define MOCK_BIN  TMP_DIR "/mock_face"
static char MOCK_SRC[512];
static char FACADED[256];
#define CONFIG    TMP_DIR "/config.ini"

#define TIMEOUT 10

static volatile int timed_out = 0;

static void sighandler(int sig) {
	(void)sig;
	timed_out = 1;
}

static void cleanup(void) {
	unlink(BIND_SOCK);
	unlink(FACE_SOCK);
	unlink(DB_PATH);
	unlink(DB_PATH "-journal");
	unlink(MOCK_BIN);
	unlink(CONFIG);
	rmdir(TMP_DIR);
}

static int got_signal = 0;
static int got_var = 0;

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	(void)b; (void)type; (void)val; (void)val_len; (void)ud;
	log_info("received signal: %s", name);
	got_signal = 1;
}

static void on_var(facade_bind_t *b, const char *name,
                   uint8_t type, const void *val,
                   uint16_t val_len, void *ud) {
	(void)b; (void)type; (void)val; (void)val_len; (void)ud;
	log_info("received var: %s", name);
	got_var = 1;
}

int main(void) {
	const char *home = getenv("HOME");
	const char *repo = getenv("REPO");
	if (!repo) repo = getenv("PWD");

	snprintf(TMP_DIR, sizeof(TMP_DIR), "%s/test/tmp/facade-test-cbind", repo);
	snprintf(MOCK_SRC, sizeof(MOCK_SRC), "%s/test/facebind/mock_face", repo);
	snprintf(FACADED, sizeof(FACADED), "%s/bin/facaded", home);

	cleanup();
	mkdir(TMP_DIR, 0755);
	log_init(TMP_DIR "/test.log");
	log_info("C SDK integration test starting");

	signal(SIGALRM, sighandler);
	alarm(TIMEOUT);

	/* Symlink mock_face */
	if (access(MOCK_SRC, X_OK) != 0) {
		log_error("mock_face not found at %s — run make first", MOCK_SRC);
		cleanup();
		return 1;
	}
	if (symlink(MOCK_SRC, MOCK_BIN) != 0) {
		log_error("symlink mock_face: %s", strerror(errno));
		cleanup();
		return 1;
	}

	/* Write config */
	FILE *cf = fopen(CONFIG, "w");
	if (!cf) {
		log_error("open config: %s", strerror(errno));
		cleanup();
		return 1;
	}
	fprintf(cf, "[broker]\nlisten = %s\nface_listen = %s\ndb_path = %s\n",
	        BIND_SOCK, FACE_SOCK, DB_PATH);
	fclose(cf);

	/* Start facaded */
	log_info("starting facaded...");
	pid_t facaded_pid = fork();
	if (facaded_pid == 0) {
		execl(FACADED, "facaded", "--config", CONFIG, NULL);
		_exit(1);
	}
	usleep(300000);

	if (timed_out) {
		log_error("timeout during startup");
		kill(facaded_pid, SIGTERM);
		waitpid(facaded_pid, NULL, 0);
		cleanup();
		return 1;
	}

	/* Connect via C SDK */
	log_info("connecting via facade-bind...");
	facade_bind_t *b = facade_bind_connect("unix://" BIND_SOCK);
	if (!b) {
		log_error("connect failed");
		kill(facaded_pid, SIGTERM);
		waitpid(facaded_pid, NULL, 0);
		cleanup();
		return 1;
	}
	log_info("[OK] connected");

	/* HELLO */
	int rc = facade_bind_hello(b, "c-test-app", 0);
	log_info("hello rc=%d", rc);

	/* Let facaded process */
	for (int i = 0; i < 5; i++) {
		facade_bind_poll(b, 100);
		facade_bind_drain(b);
	}

	/* REGISTER */
	const char *bp =
		"App[]\n"
		"  Window[ title(\"C SDK test\") width(400) height(200) ]\n"
		"    Box[ orientation(\"vertical\") ]\n"
		"      Var[ bind(\"greeting\") default(\"hello from C\") ]\n"
		"      Label[ text(\"hello from C\") ]\n"
		"      Box[ orientation(\"horizontal\") ]\n"
		"        Button[ text(\"say hi\") onclick(\"hi\") ]\n"
		"        Button[ text(\"count up\") onclick(\"inc\") ]\n";

	log_info("registering blueprint...");
	rc = facade_bind_register(b, bp);
	log_info("register rc=%d", rc);

	/* Set up callbacks */
	facade_bind_on_signal(b, "click", on_signal, NULL);
	facade_bind_on_var(b, "greeting", on_var, NULL);

	/* Wait for face signals */
	log_info("waiting for face signals...");
	for (int i = 0; i < 100 && !timed_out; i++) {
		facade_bind_poll(b, 100);
		facade_bind_drain(b);
		if (got_signal && got_var) break;
		usleep(50000);
	}

	/* Send test signals */
	log_info("sending test signals...");
	facade_bind_send_signal_string_to(b, facade_bind_surface_id(b), "hi", "hello from C app");
	facade_bind_send_var_string_to(b, facade_bind_surface_id(b), "greeting", "updated by C");

	/* Let things settle */
	for (int i = 0; i < 20 && !timed_out; i++) {
		facade_bind_poll(b, 100);
		facade_bind_drain(b);
		usleep(50000);
	}

	/* Report */
	int pass = 1;
	if (got_signal) {
		log_info("[OK] received signal from face");
	} else {
		log_error("FAIL: no signal received");
		pass = 0;
	}

	if (got_var) {
		log_info("[OK] received var update from face");
	} else {
		log_error("FAIL: no var update received");
		pass = 0;
	}

	/* Cleanup */
	facade_bind_disconnect(b);
	kill(facaded_pid, SIGTERM);
	waitpid(facaded_pid, NULL, 0);

	if (pass)
		log_info("[OK] === PASS ===");
	else
		log_error("=== FAIL ===");

	alarm(0);
	cleanup();
	log_close();
	return pass ? 0 : 1;
}
