/* spawn.c */
/* FACE process spawning via posix_spawn */

#define _POSIX_C_SOURCE 199309L
#include "spawn.h"
#include "internal.h"
#include "session/session.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

/* --- Resolve FACE binary path --- */

static char *resolve_face_path(facaded_t *m, const char *face_type) {
	if (!face_type || !*face_type) return NULL;

	/* If it's a valid path, use it directly */
	if (face_type[0] == '/' ||
	    strncmp(face_type, "./", 2) == 0 ||
	    strncmp(face_type, "../", 3) == 0) {
		if (access(face_type, X_OK) == 0)
			return strdup(face_type);
	}

	/* Try DB lookup (face registered by name) */
	char path[1024] = {0};
	if (m->store && store_face_get(m->store, face_type, path, sizeof(path)) == 0) {
		if (path[0] && access(path, X_OK) == 0)
			return strdup(path);
	}

	/* Not found — error */
	log_error("SPAWN: face '%s' not found (not a path, not in DB)", face_type);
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

	/* Find or create face entry */
	facade_face_t *f = face_find(m, face_type);
	if (!f) {
		f = face_alloc(m);
		f->face_type = strdup(face_type);
	}

	log_info("SPAWN: launching FACE '%s' for session %u surface %u", argv[0], session->id, surf->id);

	/* posix_spawn */
	pid_t pid;
	int rc = posix_spawn(&pid, argv[0], NULL, NULL, argv, environ);
	free_argv(argv);

	if (rc != 0) {
		log_error("SPAWN: posix_spawn failed: %s", strerror(rc));
		return -1;
	}

	f->face_pid = pid;
	surf->face_idx = (uint32_t)(f - m->faces);

	log_info("SPAWN: FACE pid=%d for session %u surface %u", pid, session->id, surf->id);
	return 0;
}

/* --- Kill --- */

void facade_kill_face(facade_face_t *f) {
	if (!f || f->face_pid <= 0) return;

	log_info("KILL: FACE pid=%d type='%s'", f->face_pid, f->face_type);
	kill(f->face_pid, SIGTERM);

	/* Reap zombie (non-blocking) */
	int status;
	waitpid(f->face_pid, &status, WNOHANG);

	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));
}
