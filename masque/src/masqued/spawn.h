#ifndef MASQUED_SPAWN_H
#define MASQUED_SPAWN_H

#include "masqued.h"

/* Spawn a FACE process for the given surface.
 * FACE binary path comes from facade_pref → store lookup, or config default.
 * Returns 0 on success, -1 on error (pid stored in face->face_pid). */
int masque_spawn_face(masqued_t *m, masque_session_t *session,
                      masque_surface_t *surf);

/* Kill a FACE process */
void masque_kill_face(masque_face_t *f);

#endif /* MASQUED_SPAWN_H */
