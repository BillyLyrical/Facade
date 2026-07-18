#ifndef FACADE_BIND_H
#define FACADE_BIND_H

#include <stdint.h>

#define FACADE_API __attribute__((visibility("default")))

/*
 * All functions below are public API — they MUST be exported from the .so.
 * With -fvisibility=hidden (Makefile), only FACADE_API symbols survive.
 * Never remove FACADE_API from a public function or the linker will strip it.
 */

typedef struct facade_bind facade_bind_t;

/* Callback types */
typedef void (*facade_signal_fn)(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, uint8_t type, const void *val,
                                 uint16_t val_len, void *ud);
typedef void (*facade_var_fn)(facade_bind_t *b, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*facade_face_crashed_fn)(facade_bind_t *b, void *ud);
typedef void (*facade_disconnected_fn)(facade_bind_t *b, void *ud);
typedef void (*facade_ack_fn)(facade_bind_t *b, int ok,
                               const char *msg, void *ud);
typedef void (*facade_state_fn)(facade_bind_t *b, uint8_t msg_type,
                                 const uint8_t *payload, uint16_t len, void *ud);
typedef void (*facade_last_surface_fn)(facade_bind_t *b, uint16_t surface_id,
                                       uint32_t running, void *ud);
typedef void (*facade_capture_fn)(facade_bind_t *b, uint16_t surface_id,
                                  const uint8_t *png, uint32_t png_len, void *ud);

/* --- Connection --- */
FACADE_API facade_bind_t *facade_bind_connect(const char *facaded_uri);
FACADE_API void           facade_bind_disconnect(facade_bind_t *b);
FACADE_API int            facade_bind_fd(const facade_bind_t *b);
FACADE_API uint16_t       facade_bind_surface_id(const facade_bind_t *b);

/* --- Session setup --- */
FACADE_API int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
FACADE_API int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text);
FACADE_API int facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id);
FACADE_API int facade_bind_quit(facade_bind_t *b);
FACADE_API int facade_bind_reload(facade_bind_t *b, const char *bp_text);

/* --- Callbacks --- */
FACADE_API int facade_bind_on_signal(facade_bind_t *b, const char *name,
                          facade_signal_fn fn, void *ud);
FACADE_API int facade_bind_on_var(facade_bind_t *b, const char *name,
                       facade_var_fn fn, void *ud);
FACADE_API int facade_bind_on_var_all(facade_bind_t *b, facade_var_fn fn, void *ud);
FACADE_API int facade_bind_on_face_crashed(facade_bind_t *b,
                                facade_face_crashed_fn fn, void *ud);
FACADE_API int facade_bind_on_disconnected(facade_bind_t *b,
                                facade_disconnected_fn fn, void *ud);

/* --- Admin callbacks --- */
FACADE_API int facade_bind_on_ack(facade_bind_t *b, facade_ack_fn fn, void *ud);
FACADE_API int facade_bind_on_state(facade_bind_t *b, facade_state_fn fn, void *ud);
FACADE_API int facade_bind_on_last_surface(facade_bind_t *b, facade_last_surface_fn fn, void *ud);
FACADE_API int facade_bind_on_capture(facade_bind_t *b, facade_capture_fn fn, void *ud);

/* --- Capture --- */
FACADE_API int facade_bind_capture_surface(facade_bind_t *b, uint16_t surface_id);

/* --- Send to specific surface (after handoff, direct to FACE) --- */
FACADE_API int facade_bind_send_signal_to(facade_bind_t *b, uint16_t surface_id,
                               const char *name, uint8_t type, const void *val);
FACADE_API int facade_bind_send_var_to(facade_bind_t *b, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

/* Typed convenience wrappers — specific surface */
FACADE_API int facade_bind_send_signal_string_to(facade_bind_t *b, uint16_t surface_id,
                                      const char *name, const char *val);
FACADE_API int facade_bind_send_signal_int_to(facade_bind_t *b, uint16_t surface_id,
                                    const char *name, int32_t val);
FACADE_API int facade_bind_send_signal_float_to(facade_bind_t *b, uint16_t surface_id,
                                      const char *name, double val);
FACADE_API int facade_bind_send_signal_none_to(facade_bind_t *b, uint16_t surface_id,
                                    const char *name);
FACADE_API int facade_bind_send_var_string_to(facade_bind_t *b, uint16_t surface_id,
                                   const char *name, const char *val);
FACADE_API int facade_bind_send_var_int_to(facade_bind_t *b, uint16_t surface_id,
                               const char *name, int32_t val);
FACADE_API int facade_bind_send_var_float_to(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, double val);
FACADE_API int facade_bind_send_var_bool_to(facade_bind_t *b, uint16_t surface_id,
                                const char *name, int val);

/* --- Admin commands (via BIND socket) --- */
FACADE_API int facade_bind_cmd_add_blueprint(facade_bind_t *b, const char *logic,
                                   const char *name, const char *path);
FACADE_API int facade_bind_cmd_remove_blueprint(facade_bind_t *b, const char *logic,
                                      const char *name);
FACADE_API int facade_bind_cmd_save_blueprint(facade_bind_t *b, const char *logic,
                                    const char *name, const char *text);
FACADE_API int facade_bind_cmd_add_face(facade_bind_t *b, const char *id,
                                const char *path, const char *name);
FACADE_API int facade_bind_cmd_remove_face(facade_bind_t *b, const char *id);
FACADE_API int facade_bind_cmd_set_default_face(facade_bind_t *b, const char *id);
FACADE_API int facade_bind_cmd_set_pref(facade_bind_t *b, const char *face,
                              const char *key, const char *val);
FACADE_API int facade_bind_cmd_register_logic(facade_bind_t *b, const char *logic,
                                    const char *bp, const char *face,
                                    int auto_launch);
FACADE_API int facade_bind_cmd_remove_logic(facade_bind_t *b, const char *logic);
FACADE_API int facade_bind_cmd_add_translation(facade_bind_t *b, const char *src_lang,
                                     const char *dst_lang, const char *src,
                                     const char *dst);
FACADE_API int facade_bind_cmd_set_language(facade_bind_t *b, const char *face,
                                  const char *lang);

/* --- Admin state queries (via BIND socket) --- */
FACADE_API int facade_bind_cmd_query_blueprints(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_faces(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_logics(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_prefs(facade_bind_t *b, const char *face);
FACADE_API int facade_bind_cmd_refresh(facade_bind_t *b);

/* --- Shutdown request (for testing harness) --- */
FACADE_API int facade_bind_send_shutdown(facade_bind_t *b);

/* --- Event loop --- */
FACADE_API int facade_bind_poll(facade_bind_t *b, int timeout_ms);
FACADE_API int facade_bind_drain(facade_bind_t *b);

/* --- Error --- */
#define FACADE_BIND_ERR_CONN   -1
#define FACADE_BIND_ERR_SEND   -2
#define FACADE_BIND_ERR_RECV   -3
#define FACADE_BIND_ERR_PROTO  -4
#define FACADE_BIND_ERR_NOMEM  -5

FACADE_API const char *facade_bind_error_string(int err);

#endif /* FACADE_BIND_H */
