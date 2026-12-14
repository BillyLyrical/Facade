/* identity.c — facade-identity: compute app identity from a binary path.
 *
 * Single source of truth: facade/src/identity_hash.h (same hash as
 * bp_compute_identity in the broker). Replaces tools/identity.sh.
 *
 * Usage: facade-identity <path>
 * Output: name=hash[0:8]   (basename + sha256(path)[0:4] as 8 hex)
 *
 * Existing paths are resolved with realpath() before hashing so a symlink
 * and its target yield the same identity (matches /proc/pid/exe from the
 * broker). Missing paths hash the string as given (tests / docs).
 */

#define _GNU_SOURCE /* realpath */
#include "../facade/src/identity_hash.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

int main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "usage: facade-identity <app-path>\n");
		return 1;
	}

	char resolved[PATH_MAX];
	const char *path = argv[1];
	if (realpath(argv[1], resolved))
		path = resolved;

	char id[PATH_MAX + 16];
	if (facade_identity_from_path(path, id, sizeof(id)) != 0) {
		fprintf(stderr, "facade-identity: buffer too small\n");
		return 1;
	}
	puts(id);
	return 0;
}
