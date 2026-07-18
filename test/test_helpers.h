#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#ifndef TEST_HELPERS_H
#define TEST_HELPERS_H

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char test_fixture_dir[512];
static char test_home_dir[512];

static const char *fpath(const char *name) {
	static char buf[512];
	snprintf(buf, sizeof(buf), "%s/%s", test_fixture_dir, name);
	return buf;
}

static const char *fpath_squiz(void) {
	static char buf[512];
	char exe[512];
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (len > 0) {
		exe[len] = '\0';
		char *sl = strrchr(exe, '/');
		if (sl) {
			*sl = '\0';
			snprintf(buf, sizeof(buf), "%s/../../facade/src/squiz/squiz", exe);
			return buf;
		}
	}
	return "../../facade/src/squiz/squiz";
}

static void init_fixture_dir(void) {
	char exe[512];
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (len > 0) {
		exe[len] = '\0';
		char *sl = strrchr(exe, '/');
		if (sl) {
			*sl = '\0';
			snprintf(test_fixture_dir, sizeof(test_fixture_dir), "%s/fixtures", exe);
		}
	} else {
		snprintf(test_fixture_dir, sizeof(test_fixture_dir), "fixtures");
	}
	snprintf(test_home_dir, sizeof(test_home_dir), "../.facade");
}

#endif /* TEST_HELPERS_H */
