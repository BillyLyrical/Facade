#ifndef FACADE_IDENTITY_HASH_H
#define FACADE_IDENTITY_HASH_H

/* Single source of truth for app-path identity hashing.
 *
 * identity = basename(resolved_path) + "=" + sha256(resolved_path)[0:4] as 8 hex
 *
 * Used by:
 *   - bp_compute_identity()  (broker — /proc/pid/exe)
 *   - facade-identity CLI    (tools/identity.c — install paths)
 *
 * Was FNV-1a 32-bit / 5 hex (tools/identity.sh); replaced per PLAN.md Phase 5
 * for collision resistance under ~/.facade/apps/{name}={hash}/.
 * C is normative — do not reintroduce a second algorithm.
 */

#include "sha256.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Hash a resolved path → 8 lowercase hex chars (SHA-256 first 4 bytes).
 * out must hold at least 9 bytes. Pure: no I/O, no allocation. */
static inline void facade_path_hash_hex(const char *path, char *out /* out[9] */) {
	struct sha256 s;
	uint8_t d[32];
	static const char hex[] = "0123456789abcdef";

	sha256_init(&s);
	sha256_update(&s, (const unsigned char *)path, strlen(path));
	sha256_final(&s, d);
	for (int i = 0; i < 4; i++) {
		out[i * 2]     = hex[d[i] >> 4];
		out[i * 2 + 1] = hex[d[i] & 0xf];
	}
	out[8] = '\0';
}

/* Format "name=hash" from an already-resolved absolute path.
 * Pure: basename + facade_path_hash_hex. Returns 0 on success, -1 if out_cap
 * is too small (need strlen(basename)+10). */
static inline int facade_identity_from_path(const char *path, char *out, size_t out_cap) {
	const char *base = strrchr(path, '/');
	base = base ? base + 1 : path;
	char hash[9];
	facade_path_hash_hex(path, hash);
	if (strlen(base) + 10 > out_cap)
		return -1;
	snprintf(out, out_cap, "%s=%s", base, hash);
	return 0;
}

#endif /* FACADE_IDENTITY_HASH_H */
