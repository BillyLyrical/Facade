/* test_bind_defaults.c */
/* Var-default value-space semantics: default seeds cache, live wins,
 * default does not fire on_var. See facade/doc/todo/defaults.md. */

#define FACADE_LOG_FILE
#include "../../facade/src/bind/bind_internal.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests_run = 0, tests_passed = 0;
#define ASSERT(expr, msg) do { \
	tests_run++; \
	if (!(expr)) log_error("FAIL: %s (line %d)", msg, __LINE__); \
	else tests_passed++; \
} while (0)

int main(void) {
	log_init(NULL);

	/* Minimal surface parked in the bind's table so get_var can see it. */
	facade_bind_t b;
	memset(&b, 0, sizeof(b));
	bind_surface_t s;
	memset(&s, 0, sizeof(s));
	s.session_id = 1;
	s.surface_id = 1;
	b.surfaces[0] = s;
	b.surface_count = 1;
	bind_surface_t *sp = &b.surfaces[0];

	const char *port = "8080";
	bind_var_cache_set_default(sp, "port", TAG_STRING, port);

	uint8_t type = 0;
	const void *val = NULL;
	uint16_t len = 0;
	int origin = -1;
	int rc = facade_bind_get_var(&b, 1, "port", &type, &val, &len, &origin);
	ASSERT(rc == 0, "get_var finds default");
	ASSERT(type == TAG_STRING, "type is string");
	ASSERT(val && strcmp((const char *)val, "8080") == 0, "value = 8080");
	ASSERT(origin == FACADE_BIND_ORIGIN_DEFAULT, "origin = default");

	/* Default must not demote a live value. */
	const char *live = "9090";
	bind_var_cache_update(sp, "port", TAG_STRING, live);
	rc = facade_bind_get_var(&b, 1, "port", &type, &val, &len, &origin);
	ASSERT(rc == 0, "get_var after live");
	ASSERT(val && strcmp((const char *)val, "9090") == 0, "live wins");
	ASSERT(origin == FACADE_BIND_ORIGIN_LIVE, "origin = live");

	bind_var_cache_set_default(sp, "port", TAG_STRING, "1111");
	rc = facade_bind_get_var(&b, 1, "port", &type, &val, &len, &origin);
	ASSERT(val && strcmp((const char *)val, "9090") == 0, "default cannot override live");
	ASSERT(origin == FACADE_BIND_ORIGIN_LIVE, "still live");

	/* Fresh name: default seeds. */
	int32_t fortytwo = 42;
	bind_var_cache_set_default(sp, "count", TAG_INT, &fortytwo);
	rc = facade_bind_get_var(&b, 1, "count", &type, &val, &len, &origin);
	ASSERT(rc == 0, "count present");
	ASSERT(type == TAG_INT, "count type int");
	ASSERT(origin == FACADE_BIND_ORIGIN_DEFAULT, "count origin default");

	/* Unset name stays unset. */
	rc = facade_bind_get_var(&b, 1, "nope", &type, &val, &len, &origin);
	ASSERT(rc == -1, "unset name missing");

	bind_var_cache_free(sp);
	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
