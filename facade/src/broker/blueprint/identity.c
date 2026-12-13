/* identity.c */
/* App identity from exe path — mechanism, not policy.
 * session.c (libfacade-broker) computes this at HELLO; hosts that link the
 * .so without facaded's policy objects (squiz) must get it from here.
 * MUST match tools/identity.sh (normative — see facade/todo/blueprint_install.md). */

#define _POSIX_C_SOURCE 200809L
#include "blueprint.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>

/* FNV-1a 32-bit over path bytes; low 20 bits as 5 hex chars. */
static unsigned fnv1a32_20(const char *s) {
	uint32_t h = 0x811c9dc5u;
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		h ^= *p;
		h *= 0x01000193u;
	}
	return (unsigned)(h & 0xfffffu);
}

char *bp_compute_identity(const char *app_name, int app_pid) {
	/* Prefer real exe path from peer pid — not the HELLO name (anti-spoof). */
	char path[4096];
	path[0] = '\0';
	if (app_pid > 0) {
		char proc[64];
		int n = snprintf(proc, sizeof(proc), "/proc/%d/exe", app_pid);
		if (n > 0 && (size_t)n < sizeof(proc)) {
			ssize_t len = readlink(proc, path, sizeof(path) - 1);
			if (len > 0)
				path[len] = '\0';
			else
				path[0] = '\0';
		}
	}

	if (!path[0]) {
		/* Fallback: never bare name alone (would collide/spoof). */
		const char *nm = (app_name && *app_name) ? app_name : "unknown";
		size_t cap = strlen(nm) + 8;
		char *identity = malloc(cap);
		if (!identity) return NULL;
		int n = snprintf(identity, cap, "%s=00000", nm);
		if (n < 0 || (size_t)n >= cap) {
			free(identity);
			return NULL;
		}
		log_warn("BLUEPRINT: no exe for pid %d, identity '%s'", app_pid, identity);
		return identity;
	}

	const char *base = strrchr(path, '/');
	base = base ? base + 1 : path;

	size_t cap = strlen(base) + 8;
	char *identity = malloc(cap);
	if (!identity) return NULL;
	int n = snprintf(identity, cap, "%s=%05x", base, fnv1a32_20(path));
	if (n < 0 || (size_t)n >= cap) {
		free(identity);
		return NULL;
	}
	log_debug("BLUEPRINT: identity for pid %d = '%s' (path=%s)",
	          app_pid, identity, path);
	return identity;
}
