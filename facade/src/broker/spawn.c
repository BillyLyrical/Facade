/* spawn.c */
/* FACE process spawning via posix_spawn */

#define _POSIX_C_SOURCE 199309L
#include "spawn.h"
#include "internal.h"
#include "session/session.h"
#include "../log.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

/* --- Resolve FACE binary path --- */
/* A literal path is mechanism (just an access check); a *name* is policy
 * and goes to resolve_face. */

static char *resolve_face_path(facaded_t *m, const char *face_type) {
	if (!face_type || !*face_type) return NULL;

	/* If it's a valid path, use it directly */
	if (face_type[0] == '/' ||
	    strncmp(face_type, "./", 2) == 0 ||
	    strncmp(face_type, "../", 3) == 0) {
		if (access(face_type, X_OK) == 0)
			return strdup(face_type);
	}

	if (m->ops.resolve_face) {
		const char *p = m->ops.resolve_face(m->ops.ud, face_type);
		if (p && access(p, X_OK) == 0)
			return strdup(p);
	}

	log_error("SPAWN: face '%s' not found (not a path, resolve_face said no)",
	          face_type);
	return NULL;
}

/* --- Build argv for FACE --- */

static char **build_argv(const char *face_path, uint32_t session_id,
                         const char *facaded_uri) {
	/* argv: face --facaded-socket <uri> --session-id <id> */
	int argc = 5;
	char **argv = malloc((argc + 1) * sizeof(char *));
	if (!argv) return NULL;

	char session_id_str[16];
	snprintf(session_id_str, sizeof(session_id_str), "%u", session_id);

	argv[0] = strdup(face_path);
	argv[1] = strdup("--facaded-socket");
	argv[2] = strdup(facaded_uri);
	argv[3] = strdup("--session-id");
	argv[4] = strdup(session_id_str);
	argv[5] = NULL;

	return argv;
}

static void free_argv(char **argv) {
	if (!argv) return;
	for (int i = 0; argv[i]; i++)
		free(argv[i]);
	free(argv);
}

/* --- Spawn --- */

int facade_spawn_face(facaded_t *m, facade_session_t *session,
                      facade_surface_t *surf) {
	if (!m || !session || !surf) return -1;

	/* Use surface's face type, fall back to default */
	const char *face_type = surf->face_type ? surf->face_type : m->default_face;

	/* Resolve FACE binary path */
	char *face_path = resolve_face_path(m, face_type);
	if (!face_path) {
		log_error("SPAWN: cannot resolve FACE path");
		return -1;
	}

	/* Build FACE socket URI (facaded's FACE listener path) */
	const char *facaded_face_uri = m->face_uri;
	if (!facaded_face_uri) {
		log_error("SPAWN: no FACE URI configured");
		free(face_path);
		return -1;
	}

	/* Build argv */
	char **argv = build_argv(face_path, session->id, facaded_face_uri);
	free(face_path);
	if (!argv) return -1;

	/* Find or create face entry. face_find skips idle+kill_pending —
	 * a dying face must not absorb a new face_pid (orphan the old one). */
	facade_face_t *f = face_find(m, face_type);
	if (!f) {
		f = face_alloc(m);
		if (!f) {
			free_argv(argv);
			log_error("SPAWN: face_alloc failed");
			return -1;
		}
		f->face_type = strdup(face_type);
	} else if (f->face_pid > 0) {
		/* Already launching or up (multi-surface REGISTER siblings).
		 * Attach this surface to the same face entry and wait for
		 * FACE_HELLO / FACE_REUSE — never spawn a second process. */
		surf->face_idx = (uint32_t)(f - m->faces);
		log_info("SPAWN: face '%s' pid=%d already live — surface %u attaches",
		         face_type, f->face_pid, surf->id);
		free_argv(argv);
		return 0;
	}

	log_info("SPAWN: launching FACE '%s' for session %u surface %u", argv[0], session->id, surf->id);

	/* Push log policy at spawn (logging.md §Level). The face's log leaf
	 * reads FACADE_LOG_LEVEL on open. Single-threaded pump — setenv is safe.
	 * Per-target level comes from the host (log_level_for → store:
	 * face:N > app:N > global). Mechanism must not reach into the store;
	 * no hook = leaf level (squiz exports its own env instead). */
	{
		int lv = facade_log_get_level();
		if (m->log_level_for)
			lv = m->log_level_for(m, session->app_identity, face_type);
		char buf[8];
		snprintf(buf, sizeof(buf), "%d", lv);
		setenv("FACADE_LOG_LEVEL", buf, 1);
	}

	/* Host spawns — it owns env (LD_LIBRARY_PATH etc.) and how to run. */
	pid_t pid = -1;
	if (m->ops.spawn_face)
		pid = m->ops.spawn_face(m->ops.ud, argv[0], argv);
	free_argv(argv);

	if (pid < 0) {
		log_error("SPAWN: spawn_face failed (no hook, or host refused)");
		return -1;
	}

	f->face_pid = pid;
	surf->face_idx = (uint32_t)(f - m->faces);

	log_info("SPAWN: FACE pid=%d for session %u surface %u", pid, session->id, surf->id);
	return 0;
}

/* --- Kill --- */

/* Stale sock tidy-up is facaded's job (P4). Third-party faces may SIGKILL,
 * crash, or skip disconnect — never rely on the face to unlink.
 * Log every attempt + failure: this is the policy guarantee, not noise. */
void facade_sock_unlink(const char *face_uri) {
	if (!face_uri) {
		log_warn("SOCK_UNLINK: skip (no face_uri)");
		return;
	}
	const char *p = face_uri;
	if (!strncmp(p, "unix://", 7)) p += 7;
	if (strchr(p, ':')) {
		log_info("SOCK_UNLINK: skip non-fs uri '%s'", face_uri);
		return;
	}
	log_warn("SOCK_UNLINK: unlink %s", p);
	if (unlink(p) != 0 && errno != ENOENT)
		log_warn("SOCK_UNLINK: unlink %s failed: %s", p, strerror(errno));
}

void facade_kill_face(facade_face_t *f) {
	if (!f || f->face_pid <= 0) return;

	log_info("KILL: FACE pid=%d type='%s'", f->face_pid, f->face_type);
	kill(f->face_pid, SIGTERM);
	facade_sock_unlink(f->face_uri);

	/* Reap zombie (non-blocking) */
	int status;
	waitpid(f->face_pid, &status, WNOHANG);

	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));
}
