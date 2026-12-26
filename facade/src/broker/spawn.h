#ifndef FACADED_SPAWN_H
#define FACADED_SPAWN_H

#include "facaded.h"

/* Spawn a FACE process for the given surface.
 * FACE binary path comes from face_pref → store lookup, or config default.
 * Returns 0 on success, -1 on error (pid stored in face->face_pid). */
int facade_spawn_face(facaded_t *m, facade_session_t *session,
                      facade_surface_t *surf);

/* Kill a FACE process */
void facade_kill_face(facade_face_t *f);
/* Unlink a local app-channel sock from FACE_HELLO uri (tidy-up). */
void facade_sock_unlink(const char *face_uri);

#endif /* FACADED_SPAWN_H */
