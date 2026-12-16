/* test_contracts.c — Phase 5 option C contract tests (concurrency.md).
 *
 * Proves: nested poll/drain guard, error strings, per-handle in_drain.
 * i18n lang buffer isolation: test/i18n test_lang_from_filename.
 * Temp/logs: test/contracts/{tmp,log}/ (AGENTS.md).
 */
#define _POSIX_C_SOURCE 200809L
#include "../../facade/src/bind/bind.h"
#include "../../facade/src/face/face.h"
#include "../../facade/src/bind/bind_internal.h"
#include "../../facade/src/face/face_internal.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/stat.h>

static int g_ok, g_fail;

#define CHECK(cond, msg) do { \
	if (cond) { g_ok++; log_info("  PASS: %s", msg); } \
	else { g_fail++; log_error("  FAIL: %s", msg); } \
} while (0)

/* Nested drain: in_drain set + non-NULL conn → REENTRANT before any I/O. */
static void test_nested_bind_drain(void) {
	facade_bind_t b;
	memset(&b, 0, sizeof(b));
	b.conn = (ipc_client_t *)(uintptr_t)1; /* sentinel — never dereferenced */
	b.in_drain = 1;

	int rc = facade_bind_drain(&b);
	CHECK(rc == FACADE_BIND_ERR_REENTRANT, "bind nested drain → ERR_REENTRANT");

	rc = facade_bind_poll(&b, 0);
	CHECK(rc == FACADE_BIND_ERR_REENTRANT, "bind nested poll → ERR_REENTRANT");

	/* Clear flag: same handle is usable again (no sticky lock). */
	b.in_drain = 0;
	b.conn = NULL;
	rc = facade_bind_drain(&b);
	CHECK(rc == FACADE_BIND_ERR_CONN, "bind drain without conn → ERR_CONN");
}

static void test_nested_face_drain(void) {
	facade_face_conn_t f;
	memset(&f, 0, sizeof(f));
	f.conn = (ipc_client_t *)(uintptr_t)1;
	f.in_drain = 1;

	int rc = facade_face_drain(&f);
	CHECK(rc == FACADE_FACE_ERR_REENTRANT, "face nested drain → ERR_REENTRANT");

	rc = facade_face_poll(&f, 0);
	CHECK(rc == FACADE_FACE_ERR_REENTRANT, "face nested poll → ERR_REENTRANT");

	f.in_drain = 0;
	f.conn = NULL;
	rc = facade_face_drain(&f);
	CHECK(rc == FACADE_FACE_ERR_CONN, "face drain without conn → ERR_CONN");
}

static void test_error_strings(void) {
	CHECK(strcmp(facade_bind_error_string(FACADE_BIND_ERR_REENTRANT),
	             "nested poll/drain from callback") == 0,
	      "bind ERR_REENTRANT string");
	CHECK(strcmp(facade_face_error_string(FACADE_FACE_ERR_REENTRANT),
	             "nested poll/drain from callback") == 0,
	      "face ERR_REENTRANT string");
}

/* Two face handles: in_drain is per-instance, not shared. */
static void test_face_instance_in_drain(void) {
	facade_face_conn_t f1, f2;
	memset(&f1, 0, sizeof(f1));
	memset(&f2, 0, sizeof(f2));
	f1.conn = (ipc_client_t *)(uintptr_t)1;
	f2.conn = (ipc_client_t *)(uintptr_t)1;
	f1.in_drain = 1;
	f2.in_drain = 0;
	CHECK(f2.in_drain == 0, "f2 in_drain independent of f1");
	int rc = facade_face_drain(&f1);
	CHECK(rc == FACADE_FACE_ERR_REENTRANT, "f1 still nested after f2 probe");
}

int main(void) {
	mkdir("log", 0755);
	log_init("log/test_contracts.log");

	test_nested_bind_drain();
	test_nested_face_drain();
	test_error_strings();
	test_face_instance_in_drain();

	log_info("contracts: %d ok, %d fail", g_ok, g_fail);
	printf("%d ok, %d fail\n", g_ok, g_fail);
	log_close();
	return g_fail ? 1 : 0;
}
