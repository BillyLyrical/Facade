/* test_cbind.c — installed-SDK smoke test (pkg-config).
 *
 * Proves the frozen SDK under ~/.facade is self-contained:
 *   - #include <facade/…> works with no facade-tree paths
 *   - both umbrellas (facade-bind.h, facade-face.h) open cleanly
 *   - Topology A callback signatures match bind.h / face.h
 *   - libs link; basic bind/face symbols resolve and run
 *
 * Not an integration test — lifecycle covers facaded + face.
 * Layout: test/c/tmp  test/c/log  (see AGENTS.md)
 */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include <facade/facade-bind.h>
#include <facade/facade-face.h>
#include <facade/log.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#define TMP_DIR "tmp"
#define LOG_DIR "log"

static int g_fail;

#define CHECK(cond, msg) do { \
	if (cond) log_info("  PASS: %s", msg); \
	else { log_error("  FAIL: %s", msg); g_fail++; } \
} while (0)

/* Topology A: surface_id on app-side signal/var callbacks. */
static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val, uint16_t val_len, void *ud)
{
	(void)b; (void)surface_id; (void)name; (void)type;
	(void)val; (void)val_len; (void)ud;
}

static void on_var(facade_bind_t *b, uint16_t surface_id, const char *name,
                   uint8_t type, const void *val, uint16_t val_len, void *ud)
{
	(void)b; (void)surface_id; (void)name; (void)type;
	(void)val; (void)val_len; (void)ud;
}

/* Topology A: face callbacks key (session_id, surface_id). */
static void on_face_signal(uint16_t session_id, uint16_t surface_id,
                           const char *name, uint8_t type,
                           const void *val, uint16_t val_len, void *ud)
{
	(void)session_id; (void)surface_id; (void)name; (void)type;
	(void)val; (void)val_len; (void)ud;
}

int main(void)
{
	mkdir(TMP_DIR, 0755);
	mkdir(LOG_DIR, 0755);
	log_init(LOG_DIR "/test_cbind.log");
	log_info("installed-SDK smoke test");

	/* Compile-time: callback types match the installed headers. */
	facade_signal_fn sig_fn = on_signal;
	facade_var_fn var_fn = on_var;
	face_signal_fn face_sig_fn = on_face_signal;
	CHECK(sig_fn && var_fn && face_sig_fn, "callback types match SDK headers");

	/* Link-time + runtime: pure face API, no broker needed. */
	facade_stylesheet_t *ss = facade_stylesheet_alloc();
	CHECK(ss != NULL, "facade_stylesheet_alloc (facade-face)");
	if (ss) {
		CHECK(facade_parse_stylesheet("label { color: #fff }", ss) == 0,
		      "facade_parse_stylesheet");
		facade_stylesheet_free(ss);
	}

	/* Runtime: connect to a socket that does not exist → clean NULL. */
	facade_bind_t *b = facade_bind_connect("unix://" TMP_DIR "/no-such.sock");
	CHECK(b == NULL, "bind connect to missing socket returns NULL");
	if (b) facade_bind_disconnect(b);

	facade_face_conn_t *f = facade_face_connect("unix://" TMP_DIR "/no-such.sock", 0);
	CHECK(f == NULL, "face connect to missing socket returns NULL");
	if (f) facade_face_disconnect(f);

	if (g_fail) {
		log_error("RESULT: %d failed", g_fail);
		printf("RESULT: %d failed\n", g_fail);
		return 1;
	}
	log_info("RESULT: all checks passed");
	printf("RESULT: all checks passed\n");
	return 0;
}
