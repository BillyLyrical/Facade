#ifndef FACADE_SESSION_H
#define FACADE_SESSION_H

/* After facaded.h: _POSIX_C_SOURCE must be set before any system header
 * or features.h latches the wrong feature set (strdup vanishes). */
#include "../facaded.h"
#include "../../com/message.h"
#include <time.h>

/* Session management */
facade_session_t *session_alloc(facaded_t *m);
facade_session_t *session_find(facaded_t *m, uint32_t id);
facade_session_t *session_find_by_handle(facaded_t *m, int handle);
void              session_free(facade_session_t *s);

/* Surface management */
facade_surface_t *surface_alloc(facade_session_t *s);
/* Topology A: surface ids are session-local. Find by (session, surface). */
facade_surface_t *surface_find(facaded_t *m, uint32_t session_id, uint32_t surface_id);
facade_surface_t *surface_find_by_session(facade_session_t *s, uint32_t surface_id);
void              surface_free(facade_surface_t *surf);

/* FACE management */
facade_face_t *face_find(facaded_t *m, const char *face_type);
facade_face_t *face_alloc(facaded_t *m);

/* Blueprint pipeline (surface.c) */
int resolve_and_send_surface(facaded_t *m, facade_surface_t *surf,
                             facade_face_t *f);
/* Build NEW_SURFACE and send only to `handle` (OBSERVE snapshot). */
int surface_send_tree_to(facaded_t *m, facade_surface_t *surf,
                         facade_face_t *f, int handle);

/* Stylesheet hot-reload (surface.c) */
/* Send CMD_CONFIG with current file contents to seat + observers. */
int surface_send_style_config(facaded_t *m, facade_surface_t *surf,
                              facade_face_t *f);
/* Re-read style_path if mtime changed → CMD_CONFIG. Called from facaded_poll. */
void surface_style_watch(facaded_t *m, time_t now);
/* CMD_SET_STYLE: push new path to live surfaces matching face+identity. */
void surface_style_push_matching(facaded_t *m, const char *face_id,
                                 const char *app_identity);

/* Seat check (session.c): true if handle is the live face seat or the
 * pending external TAKE seat. Lifecycle writers (FACE_READY, FACE_CLOSE,
 * REOPEN_RESULT) must be the seat — observers get trees, never authority. */
int  surface_handle_is_seat(const facade_surface_t *surf, int handle);

/* Multi-viewer OBSERVE helpers (session.c) */
int  surface_observer_add(facade_surface_t *surf, int handle);
int  surface_observer_remove(facade_surface_t *surf, int handle);
int  surface_observer_has(const facade_surface_t *surf, int handle);
/* Clone msg to every observer on surf (msg left intact for the seat). */
void surface_observer_fanout(facaded_t *m, facade_surface_t *surf,
                             const msg_buf_t *msg);
/* Same small-header cmd+reason payload to every observer. */
void surface_observer_notify(facaded_t *m, facade_surface_t *surf,
                             uint8_t cmd, uint8_t reason);
/* Drop handle from observer lists of every surface in m. */
void surface_observers_drop_handle(facaded_t *m, int handle);
/* Surface teardown: drop all observers and stop bind's gated mirror. */
void surface_observers_clear(facade_surface_t *surf);

/* BIND protocol handlers (session.c) */
int facaded_handle_hello(facaded_t *m, int handle,
                         const uint8_t *payload, uint16_t len);
int facaded_handle_register(facaded_t *m, int handle,
                             const uint8_t *payload, uint16_t len);
int facaded_handle_quit(facaded_t *m, int handle);
int facaded_handle_close_surface(facaded_t *m, int handle,
                                  uint16_t surface_id);
int facaded_handle_reopen_request(facaded_t *m, int handle,
                                   uint16_t surface_id,
                                   const uint8_t *payload, uint16_t len);
int facaded_handle_reopen_result(facaded_t *m, int handle,
                                  uint32_t session_id, uint16_t surface_id,
                                  const uint8_t *payload, uint16_t len);
int facaded_handle_disconnect(facaded_t *m, int handle);
int facaded_handle_send_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len);
int facaded_handle_use_blueprint(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len);

/* FACE protocol handlers (face_handlers.c) */
int facaded_handle_face_hello(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len);
int facaded_handle_face_ready(facaded_t *m, int handle,
                              uint32_t session_id, uint32_t surface_id);
int facaded_handle_face_disconnect(facaded_t *m, int handle);
int facaded_handle_face_close(facaded_t *m, int handle,
                               uint32_t session_id, uint16_t surface_id,
                               uint8_t reason);
/* Attach API (option B): FACE_SESSIONS / FACE_ATTACH / FACE_RELEASE */
int facaded_handle_face_sessions(facaded_t *m, int handle);
int facaded_handle_face_attach(facaded_t *m, int handle,
                               uint16_t header_session, uint8_t header_surface,
                               const uint8_t *payload, uint16_t len);
int facaded_handle_face_release(facaded_t *m, int handle,
                                uint16_t header_session, uint8_t header_surface,
                                const uint8_t *payload, uint16_t len);
/* Split-seat write-wheel: WHEEL_TAKE / WHEEL_RELEASE (same reply shape as
 * ATTACH), plus wheel-holder writes forwarded to the bind socket. */
int facaded_handle_wheel_take(facaded_t *m, int handle,
                              uint16_t header_session, uint8_t header_surface,
                              const uint8_t *payload, uint16_t len);
int facaded_handle_wheel_release(facaded_t *m, int handle,
                                 uint16_t header_session, uint8_t header_surface,
                                 const uint8_t *payload, uint16_t len);
int facaded_handle_face_var(facaded_t *m, int handle,
                            uint16_t header_session, uint8_t header_surface,
                            const uint8_t *payload, uint16_t len);
int facaded_handle_face_signal(facaded_t *m, int handle,
                               uint16_t header_session, uint8_t header_surface,
                               const uint8_t *payload, uint16_t len);
/* Pending external-hello timeout (called from facaded_poll timers). */
void facaded_attach_timeouts(facaded_t *m, time_t now);

/* Face swap (face_swap.c)
 * app_filter: NULL/"" = every RUNNING surface; else only sessions whose
 * app_name or app_identity matches (targeted swap). */
int session_switch_face(facaded_t *m, const char *new_face_type,
                        const char *app_filter);

#endif /* FACADE_SESSION_H */
