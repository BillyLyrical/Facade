#ifndef MASQUE_SESSION_H
#define MASQUE_SESSION_H

#include "../masqued.h"

/* Session management */
masque_session_t *session_alloc(masqued_t *m);
masque_session_t *session_find(masqued_t *m, uint32_t id);
masque_session_t *session_find_by_handle(masqued_t *m, int handle);
void              session_free(masque_session_t *s);

/* FACE management */
masque_face_t *face_find(masqued_t *m, const char *face_type);
masque_face_t *face_alloc(masqued_t *m);

/* Facade swap (hot reload) */
int            session_switch_facade(masqued_t *m, const char *new_face_type);

#endif /* MASQUE_SESSION_H */
