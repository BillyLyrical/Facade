/* test_net_policy.c — CMD_SET_NETWORK / CMD_STATE_NETWORK smoke.
 *
 * Covers the broker_config.md Stage 1–2 test table: store/apply/ACK,
 * hot vs cold wording, clear-on-empty, key allowlist, non-admin reject,
 * and STATE_REFRESH merge (DB share survives a file re-read).
 *
 * Layout: test/net_policy/tmp  test/net_policy/log  (see AGENTS.md).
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

#define TMP_DIR   "tmp"
#define LOG_DIR   "log"
#define BIND_SOCK TMP_DIR "/bind.sock"
#define FACE_SOCK TMP_DIR "/face.sock"
#define DB_PATH   TMP_DIR "/net_policy.db"
#define CFG_PATH   TMP_DIR "/config"

static int g_fail;
static int g_ok;

#define CHECK(cond, msg) do { \
	if (cond) { g_ok++; log_info("  PASS: %s", msg); } \
	else { g_fail++; log_error("  FAIL: %s", msg); } \
} while (0)

static volatile int g_ack_fired;
static volatile int g_ack_ok;
static char g_ack_msg[256];

static volatile int g_net_fired;
static char g_net_payload[2048];
static uint16_t g_net_len;

static void on_ack(facade_bind_t *b, int ok, const char *msg, void *ud) {
	(void)b; (void)ud;
	g_ack_fired++;
	g_ack_ok = ok;
	snprintf(g_ack_msg, sizeof(g_ack_msg), "%s", msg ? msg : "");
	log_info("  on_ack ok=%d msg='%s'", ok, g_ack_msg);
}

static void on_state(facade_bind_t *b, uint8_t cmd,
                     const uint8_t *payload, uint16_t len, void *ud) {
	(void)b; (void)ud;
	if (cmd != CMD_STATE_NETWORK) return;
	g_net_fired++;
	g_net_len = len < sizeof(g_net_payload) ? len : sizeof(g_net_payload);
	memcpy(g_net_payload, payload, g_net_len);
	log_info("  on_state CMD_STATE_NETWORK len=%u", len);
}

static void reset_obs(void) {
	g_ack_fired = 0;
	g_ack_ok = -1;
	g_ack_msg[0] = '\0';
	g_net_fired = 0;
	g_net_len = 0;
}

static void pump(facade_bind_t *b, int ms) {
	int waited = 0;
	while (waited < ms && g_ack_fired == 0 && g_net_fired == 0) {
		facade_bind_poll(b, 50);
		waited += 50;
	}
	facade_bind_poll(b, 100);
}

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

/* STATE_NETWORK payload: [count:u16][{key}{value}{hot}{source}]… */
static int net_find(const char *want, char *val, int val_cap,
                    int *hot, int *source) {
	if (g_net_len < 2) return -1;
	uint16_t count = (uint16_t)(uint8_t)g_net_payload[0]
	               | ((uint16_t)(uint8_t)g_net_payload[1] << 8);
	uint16_t off = 2;
	for (uint16_t i = 0; i < count && off + 2 <= g_net_len; i++) {
		uint16_t klen = (uint16_t)(uint8_t)g_net_payload[off]
		              | ((uint16_t)(uint8_t)g_net_payload[off + 1] << 8);
		off += 2;
		if (off + klen > g_net_len) return -1;
		char key[64];
		int n = klen < (int)sizeof(key) - 1 ? klen : (int)sizeof(key) - 1;
		memcpy(key, g_net_payload + off, n);
		key[n] = '\0';
		off += klen;
		if (off + 2 > g_net_len) return -1;
		uint16_t vlen = (uint16_t)(uint8_t)g_net_payload[off]
		              | ((uint16_t)(uint8_t)g_net_payload[off + 1] << 8);
		off += 2;
		if (off + vlen + 2 > g_net_len) return -1;
		char v[512];
		int vn = vlen < (int)sizeof(v) - 1 ? vlen : (int)sizeof(v) - 1;
		memcpy(v, g_net_payload + off, vn);
		v[vn] = '\0';
		off += vlen;
		uint8_t h = g_net_payload[off];
		uint8_t s = g_net_payload[off + 1];
		off += 2;
		if (strcmp(key, want) == 0) {
			snprintf(val, val_cap, "%s", v);
			if (hot) *hot = h;
			if (source) *source = s;
			return 0;
		}
	}
	return -1;
}

/* --- scenarios --- */

static void scenario_share_hot(facade_bind_t *b) {
	log_info("scenario: SET net.share=hello → hot apply");
	reset_obs();
	int rc = facade_bind_cmd_set_network(b, "net.share", "hello");
	CHECK(rc == 0, "set_network share send");
	pump(b, 2000);
	CHECK(g_ack_fired == 1, "share ACK fired");
	CHECK(g_ack_ok == 1, "share ACK ok=1");
	CHECK(strcmp(g_ack_msg, "applied") == 0, "share ACK msg='applied' (hot)");

	reset_obs();
	rc = facade_bind_cmd_query_network(b);
	CHECK(rc == 0, "query_network send");
	pump(b, 2000);
	CHECK(g_net_fired == 1, "STATE_NETWORK fired");
	char val[256]; int hot = -1, src = -1;
	CHECK(net_find("net.share", val, sizeof(val), &hot, &src) == 0,
	      "net.share present");
	CHECK(strcmp(val, "hello") == 0, "net.share=hello");
	CHECK(hot == 1, "net.share hot=1");
	CHECK(src == 1, "net.share source=DB");
}

static void scenario_peers_cold(facade_bind_t *b) {
	log_info("scenario: SET net.peers=quic://127.0.0.1:4433 → restart ACK");
	reset_obs();
	int rc = facade_bind_cmd_set_network(b, "net.peers", "quic://127.0.0.1:4433");
	CHECK(rc == 0, "set_network peers send");
	pump(b, 2000);
	CHECK(g_ack_fired == 1, "peers ACK fired");
	CHECK(g_ack_ok == 1, "peers ACK ok=1");
	CHECK(strstr(g_ack_msg, "restart") != NULL, "peers ACK mentions restart");

	reset_obs();
	facade_bind_cmd_query_network(b);
	pump(b, 2000);
	char val[256]; int hot = -1, src = -1;
	CHECK(net_find("net.peers", val, sizeof(val), &hot, &src) == 0,
	      "net.peers present");
	CHECK(strcmp(val, "quic://127.0.0.1:4433") == 0, "net.peers value");
	CHECK(hot == 0, "net.peers hot=0");
	CHECK(src == 1, "net.peers source=DB");
}

static void scenario_listen_cold(facade_bind_t *b) {
	log_info("scenario: SET net.quic_listen → restart ACK");
	reset_obs();
	int rc = facade_bind_cmd_set_network(b, "net.quic_listen",
	                                     "quic://127.0.0.1:4433");
	CHECK(rc == 0, "set_network listen send");
	pump(b, 2000);
	CHECK(g_ack_ok == 1, "listen ACK ok=1");
	CHECK(strstr(g_ack_msg, "restart") != NULL, "listen ACK mentions restart");
}

static void scenario_clear_share(facade_bind_t *b) {
	log_info("scenario: SET net.share= (clear) → deny-all / unset");
	reset_obs();
	int rc = facade_bind_cmd_set_network(b, "net.share", "");
	CHECK(rc == 0, "set_network clear share send");
	pump(b, 2000);
	CHECK(g_ack_ok == 1, "clear share ACK ok=1");

	reset_obs();
	facade_bind_cmd_query_network(b);
	pump(b, 2000);
	char val[256]; int hot = -1, src = -1;
	CHECK(net_find("net.share", val, sizeof(val), &hot, &src) == 0,
	      "net.share still reported");
	CHECK(val[0] == '\0', "net.share empty after clear");
	CHECK(src == 0, "net.share source=unset after clear");
}

static void scenario_key_allowlist(facade_bind_t *b) {
	log_info("scenario: non-net.* and secrets rejected");
	reset_obs();
	facade_bind_cmd_set_network(b, "admin", "evil");
	pump(b, 2000);
	CHECK(g_ack_ok == 0, "admin key rejected");
	CHECK(strstr(g_ack_msg, "unknown") != NULL, "admin key msg=unknown");

	reset_obs();
	facade_bind_cmd_set_network(b, "quic_psk", "secret");
	pump(b, 2000);
	CHECK(g_ack_ok == 0, "quic_psk rejected (no net. prefix)");

	reset_obs();
	facade_bind_cmd_set_network(b, "net.psk_set", "1");
	pump(b, 2000);
	CHECK(g_ack_ok == 0, "net.psk_set not writable (hint only)");

	reset_obs();
	facade_bind_cmd_set_network(b, "net.share", "bad token!");
	pump(b, 2000);
	CHECK(g_ack_ok == 0, "invalid share token rejected");

	reset_obs();
	facade_bind_cmd_set_network(b, "net.peers", "http://nope");
	pump(b, 2000);
	CHECK(g_ack_ok == 0, "non-quic peer rejected");
}

static void scenario_nonadmin(facade_bind_t *b) {
	log_info("scenario: non-admin SET_NETWORK → not admin");
	reset_obs();
	int rc = facade_bind_cmd_set_network(b, "net.share", "evil");
	CHECK(rc == 0, "non-admin send rc=0");
	pump(b, 2000);
	CHECK(g_ack_fired == 1, "non-admin ACK fired");
	CHECK(g_ack_ok == 0, "non-admin ACK ok=0");
	CHECK(strcmp(g_ack_msg, "not admin") == 0, "non-admin msg='not admin'");
}

static void scenario_refresh_merge(facade_bind_t *b) {
	log_info("scenario: STATE_REFRESH keeps DB share over file");
	reset_obs();
	facade_bind_cmd_set_network(b, "net.share", "persist");
	pump(b, 2000);
	CHECK(g_ack_ok == 1, "share=persist stored");

	reset_obs();
	facade_bind_cmd_refresh(b);
	pump(b, 2000);
	CHECK(g_ack_ok == 1, "refresh ACK ok");

	reset_obs();
	facade_bind_cmd_query_network(b);
	pump(b, 2000);
	char val[256]; int hot = -1, src = -1;
	CHECK(net_find("net.share", val, sizeof(val), &hot, &src) == 0,
	      "share after refresh present");
	CHECK(strcmp(val, "persist") == 0, "share still 'persist' after refresh");
	CHECK(src == 1, "share still source=DB after refresh");
}

int main(void) {
	log_init(LOG_DIR "/test_net_policy.log");
	mkdir(TMP_DIR, 0755);
	mkdir(LOG_DIR, 0755);
	unlink(BIND_SOCK); unlink(FACE_SOCK); unlink(DB_PATH);

	write_config("net-admin");
	pid_t facaded = start_facaded();
	if (facaded < 0) {
		log_error("failed to start facaded");
		return 1;
	}

	facade_bind_t *admin = connect_hello("net-admin", 1);
	if (!admin) {
		stop_facaded(facaded);
		return 1;
	}
	facade_bind_on_ack(admin, on_ack, NULL);
	facade_bind_on_state(admin, on_state, NULL);

	scenario_share_hot(admin);
	scenario_peers_cold(admin);
	scenario_listen_cold(admin);
	scenario_clear_share(admin);
	scenario_key_allowlist(admin);
	scenario_refresh_merge(admin);

	facade_bind_disconnect(admin);

	facade_bind_t *pleb = connect_hello("net-pleb", 0);
	if (pleb) {
		facade_bind_on_ack(pleb, on_ack, NULL);
		facade_bind_on_state(pleb, on_state, NULL);
		scenario_nonadmin(pleb);
		facade_bind_disconnect(pleb);
	} else {
		CHECK(0, "non-admin connect");
	}

	stop_facaded(facaded);
	log_info("net_policy: %d ok, %d fail", g_ok, g_fail);
	printf("net_policy: %d ok, %d fail\n", g_ok, g_fail);
	return g_fail ? 1 : 0;
}
