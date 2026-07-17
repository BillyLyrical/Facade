#ifndef MASQUE_BIND_H
#define MASQUE_BIND_H

#include <stdint.h>

#define MASQUE_API __attribute__((visibility("default")))

/*
 * All functions below are public API — they MUST be exported from the .so.
 * With -fvisibility=hidden (Makefile), only MASQUE_API symbols survive.
 * Never remove MASQUE_API from a public function or the linker will strip it.
 */

typedef struct masque_bind masque_bind_t;

/* Callback types */
typedef void (*masque_signal_fn)(masque_bind_t *b, uint16_t surface_id,
                                 const char *name, uint8_t type, const void *val,
                                 uint16_t val_len, void *ud);
typedef void (*masque_var_fn)(masque_bind_t *b, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*masque_face_crashed_fn)(masque_bind_t *b, void *ud);
typedef void (*masque_disconnected_fn)(masque_bind_t *b, void *ud);
typedef void (*masque_ack_fn)(masque_bind_t *b, int ok,
                               const char *msg, void *ud);
typedef void (*masque_state_fn)(masque_bind_t *b, uint8_t msg_type,
                                 const uint8_t *payload, uint16_t len, void *ud);
typedef void (*masque_last_surface_fn)(masque_bind_t *b, uint16_t surface_id,
                                       uint32_t running, void *ud);
typedef void (*masque_capture_fn)(masque_bind_t *b, uint16_t surface_id,
                                  const uint8_t *png, uint32_t png_len, void *ud);

/* --- Connection --- */
MASQUE_API masque_bind_t *masque_bind_connect(const char *masqued_uri);
MASQUE_API void           masque_bind_disconnect(masque_bind_t *b);
MASQUE_API int            masque_bind_fd(const masque_bind_t *b);
MASQUE_API uint16_t       masque_bind_surface_id(const masque_bind_t *b);

/* --- Session setup --- */
MASQUE_API int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
MASQUE_API int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text);
MASQUE_API int masque_bind_close_surface(masque_bind_t *b, uint16_t surface_id);
MASQUE_API int masque_bind_quit(masque_bind_t *b);
MASQUE_API int masque_bind_reload(masque_bind_t *b, const char *bp_text);

/* --- Callbacks --- */
MASQUE_API int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud);
MASQUE_API int masque_bind_on_var(masque_bind_t *b, const char *name,
                       masque_var_fn fn, void *ud);
MASQUE_API int masque_bind_on_var_all(masque_bind_t *b, masque_var_fn fn, void *ud);
MASQUE_API int masque_bind_on_face_crashed(masque_bind_t *b,
                                masque_face_crashed_fn fn, void *ud);
MASQUE_API int masque_bind_on_disconnected(masque_bind_t *b,
                                masque_disconnected_fn fn, void *ud);

/* --- Admin callbacks --- */
MASQUE_API int masque_bind_on_ack(masque_bind_t *b, masque_ack_fn fn, void *ud);
MASQUE_API int masque_bind_on_state(masque_bind_t *b, masque_state_fn fn, void *ud);
MASQUE_API int masque_bind_on_last_surface(masque_bind_t *b, masque_last_surface_fn fn, void *ud);
MASQUE_API int masque_bind_on_capture(masque_bind_t *b, masque_capture_fn fn, void *ud);

/* --- Capture --- */
MASQUE_API int masque_bind_capture_surface(masque_bind_t *b, uint16_t surface_id);

/* --- Send to specific surface (after handoff, direct to FACE) --- */
MASQUE_API int masque_bind_send_signal_to(masque_bind_t *b, uint16_t surface_id,
                               const char *name, uint8_t type, const void *val);
MASQUE_API int masque_bind_send_var_to(masque_bind_t *b, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

/* Typed convenience wrappers — specific surface */
MASQUE_API int masque_bind_send_signal_string_to(masque_bind_t *b, uint16_t surface_id,
                                      const char *name, const char *val);
MASQUE_API int masque_bind_send_signal_int_to(masque_bind_t *b, uint16_t surface_id,
                                    const char *name, int32_t val);
MASQUE_API int masque_bind_send_signal_float_to(masque_bind_t *b, uint16_t surface_id,
                                      const char *name, double val);
MASQUE_API int masque_bind_send_signal_none_to(masque_bind_t *b, uint16_t surface_id,
                                    const char *name);
MASQUE_API int masque_bind_send_var_string_to(masque_bind_t *b, uint16_t surface_id,
                                   const char *name, const char *val);
MASQUE_API int masque_bind_send_var_int_to(masque_bind_t *b, uint16_t surface_id,
                               const char *name, int32_t val);
MASQUE_API int masque_bind_send_var_float_to(masque_bind_t *b, uint16_t surface_id,
                                 const char *name, double val);
MASQUE_API int masque_bind_send_var_bool_to(masque_bind_t *b, uint16_t surface_id,
                                const char *name, int val);

/* --- Admin commands (via BIND socket) --- */
MASQUE_API int masque_bind_cmd_add_blueprint(masque_bind_t *b, const char *logic,
                                   const char *name, const char *path);
MASQUE_API int masque_bind_cmd_remove_blueprint(masque_bind_t *b, const char *logic,
                                      const char *name);
MASQUE_API int masque_bind_cmd_save_blueprint(masque_bind_t *b, const char *logic,
                                    const char *name, const char *text);
MASQUE_API int masque_bind_cmd_add_facade(masque_bind_t *b, const char *id,
                                const char *path, const char *name);
MASQUE_API int masque_bind_cmd_remove_facade(masque_bind_t *b, const char *id);
MASQUE_API int masque_bind_cmd_set_default_facade(masque_bind_t *b, const char *id);
MASQUE_API int masque_bind_cmd_set_pref(masque_bind_t *b, const char *facade,
                              const char *key, const char *val);
MASQUE_API int masque_bind_cmd_register_logic(masque_bind_t *b, const char *logic,
                                    const char *bp, const char *facade,
                                    int auto_launch);
MASQUE_API int masque_bind_cmd_remove_logic(masque_bind_t *b, const char *logic);
MASQUE_API int masque_bind_cmd_add_translation(masque_bind_t *b, const char *src_lang,
                                     const char *dst_lang, const char *src,
                                     const char *dst);
MASQUE_API int masque_bind_cmd_set_language(masque_bind_t *b, const char *facade,
                                  const char *lang);

/* --- Admin state queries (via BIND socket) --- */
MASQUE_API int masque_bind_cmd_query_blueprints(masque_bind_t *b);
MASQUE_API int masque_bind_cmd_query_facades(masque_bind_t *b);
MASQUE_API int masque_bind_cmd_query_logics(masque_bind_t *b);
MASQUE_API int masque_bind_cmd_query_prefs(masque_bind_t *b, const char *facade);
MASQUE_API int masque_bind_cmd_refresh(masque_bind_t *b);

/* --- Shutdown request (for testing harness) --- */
MASQUE_API int masque_bind_send_shutdown(masque_bind_t *b);

/* --- Event loop --- */
MASQUE_API int masque_bind_poll(masque_bind_t *b, int timeout_ms);
MASQUE_API int masque_bind_drain(masque_bind_t *b);

/* --- Error --- */
#define MASQUE_BIND_ERR_CONN   -1
#define MASQUE_BIND_ERR_SEND   -2
#define MASQUE_BIND_ERR_RECV   -3
#define MASQUE_BIND_ERR_PROTO  -4
#define MASQUE_BIND_ERR_NOMEM  -5

MASQUE_API const char *masque_bind_error_string(int err);

#endif /* MASQUE_BIND_H */
