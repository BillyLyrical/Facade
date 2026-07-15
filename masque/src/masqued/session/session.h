#ifndef MASQUE_SESSION_H
#define MASQUE_SESSION_H

#include "../masqued.h"

/* Session management */
masque_session_t *session_alloc(masqued_t *m);
masque_session_t *session_find(masqued_t *m, uint32_t id);
masque_session_t *session_find_by_handle(masqued_t *m, int handle);
void              session_free(masque_session_t *s);

/* Surface management */
masque_surface_t *surface_alloc(masque_session_t *s);
masque_surface_t *surface_find_by_id(masqued_t *m, uint32_t surface_id);
masque_surface_t *surface_find_by_session(masque_session_t *s, uint32_t surface_id);
void              surface_free(masque_surface_t *surf);

/* FACE management */
masque_face_t *face_find(masqued_t *m, const char *face_type);
masque_face_t *face_alloc(masqued_t *m);

/* Blueprint pipeline (surface.c) */
int resolve_and_send_surface(masqued_t *m, masque_surface_t *surf,
                             masque_face_t *f);

/* BIND protocol handlers (session.c) */
int masqued_handle_hello(masqued_t *m, int handle,
                         const uint8_t *payload, uint16_t len);
int masqued_handle_register(masqued_t *m, int handle,
                             const uint8_t *payload, uint16_t len);
int masqued_handle_quit(masqued_t *m, int handle);
int masqued_handle_close_surface(masqued_t *m, int handle,
                                  uint16_t surface_id);
int masqued_handle_disconnect(masqued_t *m, int handle);
int masqued_handle_send_blueprint(masqued_t *m, int handle,
                                   const uint8_t *payload, uint16_t len);
int masqued_handle_use_blueprint(masqued_t *m, int handle,
                                  const uint8_t *payload, uint16_t len);

/* FACE protocol handlers (face_handlers.c) */
int masqued_handle_face_hello(masqued_t *m, int handle,
                              const uint8_t *payload, uint16_t len);
int masqued_handle_face_ready(masqued_t *m, int handle,
                              uint32_t surface_id);
int masqued_handle_face_disconnect(masqued_t *m, int handle);
int masqued_handle_face_close(masqued_t *m, int handle,
                               uint16_t surface_id);

/* Facade swap (face_swap.c) */
int session_switch_facade(masqued_t *m, const char *new_face_type);

/* Cross-app communication (crossapp.c) */
int masqued_handle_crossapp(masqued_t *m, int handle, uint8_t sub,
                            int32_t target_session, int16_t target_surface,
                            const uint8_t *payload, uint16_t len);
int masqued_handle_declare_vars(masqued_t *m, int handle,
                                 const uint8_t *payload, uint16_t len,
                                 uint8_t is_exposed);
int masqued_handle_query_targets(masqued_t *m, int handle);

#endif /* MASQUE_SESSION_H */
