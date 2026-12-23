/* test_bind_ack.c — facade_bind_on_ack actually fires (CMD_STATE_ACK dispatch).
 *
 * Path A: admin CMD_* results land on on_ack(ok, msg) when registered;
 * on_state still sees the raw frame only when nobody claimed on_ack.
 *
 * Layout: test/bind_ack/tmp  test/bind_ack/log  (see AGENTS.md).
 */
#define _GNU_SOURCE
#include "../../facade/src/bind/bind.h"
#include "../../facade/src/com/wire.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>

#define TMP_DIR   "tmp"
#define LOG_DIR   "log"
#define BIND_SOCK TMP_DIR "/bind.sock"
#define FACE_SOCK TMP_DIR "/face.sock"
#define DB_PATH   TMP_DIR "/bind_ack.db"
#define CFG_PATH  TMP_DIR "/config"

static int g_fail;
static int g_ok;

#define CHECK(cond, msg) do { \
	if (cond) { g_ok++; log_info("  PASS: %s", msg); } \
	else { g_fail++; log_error("  FAIL: %s", msg); } \
} while (0)

/* --- captured ack / state --- */

static volatile int g_ack_fired;
static volatile int g_ack_ok;
static char g_ack_msg[256];
static volatile int g_state_ack_fired;
static volatile int g_state_other;

static void on_ack(facade_bind_t *b, int ok, const char *msg, void *ud) {
	(void)b; (void)ud;
	g_ack_fired++;
	g_ack_ok = ok;
	snprintf(g_ack_msg, sizeof(g_ack_msg), "%s", msg ? msg : "");
	log_info("  on_ack ok=%d msg='%s'", ok, g_ack_msg);
}

static void on_state(facade_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)payload; (void)len; (void)ud;
	if (cmd == CMD_STATE_ACK) {
		g_state_ack_fired++;
		log_info("  on_state CMD_STATE_ACK");
	} else {
		g_state_other++;
		log_info("  on_state cmd=0x%02X", cmd);
	}
}

static void reset_obs(void) {
	g_ack_fired = 0;
	g_ack_ok = -1;
	g_ack_msg[0] = '\0';
	g_state_ack_fired = 0;
	g_state_other = 0;
}

/* --- harness --- */

static void write_config(const char *admin_list) {
	FILE *cf = fopen(CFG_PATH, "w");
	if (!cf) { perror("config"); exit(1); }
	fprintf(cf,
	        "[broker]\n"
	        "listen = unix://%s\n"
	        "face_listen = unix://%s\n"
	        "db_path = %s\n"
	        "[prefs]\n"
	        "admin = %s\n"
	        "[face]\n"
	        "default = /bin/true\n",
	        BIND_SOCK, FACE_SOCK, DB_PATH, admin_list);
	fclose(cf);
}

static pid_t start_facaded(void) {
	pid_t pid = fork();
	if (pid == 0) {
		const char *nng = getenv("NNG_LIB");
		char ld[512];
		snprintf(ld, sizeof(ld), "%s:%s",
		         nng ? nng : "../../facade/lib",
		         "../../facade/lib");
		setenv("LD_LIBRARY_PATH", ld, 1);
		setenv("FACADE_HOME", TMP_DIR, 1);
		execl("../../facade/src/broker/facaded", "facaded",
		      "--config", CFG_PATH, NULL);
		perror("execl facaded");
		_exit(127);
	}
	usleep(300000);
	return pid;
}

static void stop_facaded(pid_t pid) {
	if (pid > 0) {
		kill(pid, SIGTERM);
		waitpid(pid, NULL, 0);
	}
}

static facade_bind_t *connect_hello(const char *name, int is_admin) {
	char uri[256];
	snprintf(uri, sizeof(uri), "unix://%s", BIND_SOCK);
	facade_bind_t *b = facade_bind_connect(uri);
	if (!b) {
		log_error("connect failed: %s", uri);
		return NULL;
	}
	if (facade_bind_hello(b, name, is_admin) != 0) {
		log_error("hello failed for '%s'", name);
		facade_bind_disconnect(b);
		return NULL;
	}
	facade_bind_poll(b, 200);
	return b;
}

static void pump(facade_bind_t *b, int ms) {
	int waited = 0;
	while (waited < ms && g_ack_fired == 0 && g_state_ack_fired == 0) {
		facade_bind_poll(b, 50);
		waited += 50;
	}
	if (g_ack_fired == 0 && g_state_ack_fired == 0)
		facade_bind_poll(b, 100);
}

/* --- scenarios --- */

static void scenario_admin_on_ack(void) {
	log_info("scenario: admin + on_ack → CMD_SET_PREF → on_ack(1,'ok')");
	reset_obs();
	facade_bind_t *b = connect_hello("ack-admin", 1);
	if (!b) { CHECK(0, "admin connect"); return; }
	facade_bind_on_ack(b, on_ack, NULL);
	int rc = facade_bind_cmd_set_pref(b, "veneer", "font_size", "14");
	CHECK(rc == 0, "set_pref send rc=0");
	pump(b, 2000);
	CHECK(g_ack_fired == 1, "on_ack fired once");
	CHECK(g_ack_ok == 1, "on_ack ok=1");
	CHECK(strcmp(g_ack_msg, "ok") == 0, "on_ack msg='ok'");
	CHECK(g_state_ack_fired == 0, "on_state did not steal ACK when on_ack set");
	facade_bind_disconnect(b);
}

static void scenario_nonadmin_nack(void) {
	log_info("scenario: non-admin + on_ack → CMD_SET_PREF → on_ack(0,'not admin')");
	reset_obs();
	facade_bind_t *b = connect_hello("ack-pleb", 0);
	if (!b) { CHECK(0, "non-admin connect"); return; }
	facade_bind_on_ack(b, on_ack, NULL);
	int rc = facade_bind_cmd_set_pref(b, "veneer", "font_size", "14");
	CHECK(rc == 0, "set_pref send rc=0 (rejected at broker, not send)");
	pump(b, 2000);
	CHECK(g_ack_fired == 1, "on_ack fired once");
	CHECK(g_ack_ok == 0, "on_ack ok=0");
	CHECK(strcmp(g_ack_msg, "not admin") == 0, "on_ack msg='not admin'");
	facade_bind_disconnect(b);
}

static void scenario_state_fallback(void) {
	log_info("scenario: on_state only → ACK still arrives as CMD_STATE_ACK");
	reset_obs();
	facade_bind_t *b = connect_hello("ack-state", 1);
	if (!b) { CHECK(0, "state-only connect"); return; }
	facade_bind_on_state(b, on_state, NULL);
	int rc = facade_bind_cmd_set_pref(b, "veneer", "font_size", "15");
	CHECK(rc == 0, "set_pref send rc=0");
	pump(b, 2000);
	CHECK(g_ack_fired == 0, "on_ack not registered");
	CHECK(g_state_ack_fired == 1, "on_state saw CMD_STATE_ACK");
	facade_bind_disconnect(b);
}

static void scenario_both_registered(void) {
	log_info("scenario: on_ack + on_state → ACK exclusive to on_ack");
	reset_obs();
	facade_bind_t *b = connect_hello("ack-both", 1);
	if (!b) { CHECK(0, "both connect"); return; }
	facade_bind_on_ack(b, on_ack, NULL);
	facade_bind_on_state(b, on_state, NULL);
	int rc = facade_bind_cmd_set_pref(b, "veneer", "font_size", "16");
	CHECK(rc == 0, "set_pref send rc=0");
	pump(b, 2000);
	CHECK(g_ack_fired == 1, "on_ack fired once");
	CHECK(g_ack_ok == 1, "on_ack ok=1");
	CHECK(g_state_ack_fired == 0, "on_state did not also get ACK");
	facade_bind_disconnect(b);
}

int main(void) {
	log_init(LOG_DIR "/test_bind_ack.log");
	mkdir(TMP_DIR, 0755);
	mkdir(LOG_DIR, 0755);
	unlink(BIND_SOCK); unlink(FACE_SOCK); unlink(DB_PATH);

	/* Admin allowlist: only "ack-admin" and "ack-both". */
	write_config("ack-admin,ack-both");
	pid_t facaded = start_facaded();
	if (facaded < 0) {
		log_error("failed to start facaded");
		return 1;
	}

	scenario_admin_on_ack();
	scenario_nonadmin_nack();
	scenario_state_fallback();
	scenario_both_registered();

	stop_facaded(facaded);
	unlink(BIND_SOCK); unlink(FACE_SOCK); unlink(DB_PATH); unlink(CFG_PATH);

	log_info("test_bind_ack: %d ok, %d fail", g_ok, g_fail);
	fprintf(stdout, "\ntest_bind_ack: %d ok, %d fail\n", g_ok, g_fail);
	return g_fail ? 1 : 0;
}
