#ifndef FACADE_BIND_H
#define FACADE_BIND_H

#include <stdint.h>
#include <facade/opcodes.h>
#include <facade/wire.h>   /* REASON_*, reason_name() */

#define FACADE_API __attribute__((visibility("default")))

/* Origin of a value in the bind var cache (facade_bind_get_var). */
#define FACADE_BIND_ORIGIN_UNSET   0
#define FACADE_BIND_ORIGIN_DEFAULT 1  /* Var default, not a change */
#define FACADE_BIND_ORIGIN_LIVE    2  /* pushed by app, user edit, or face */

/*
 * All functions below are public API — they MUST be exported from the .so.
 * With -fvisibility=hidden (Makefile), only FACADE_API symbols survive.
 * Never remove FACADE_API from a public function or the linker will strip it.
 */

typedef struct facade_bind facade_bind_t;

/* Callback types — surface_id identifies which surface the event is from */
typedef void (*facade_signal_fn)(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, uint8_t type,
                                 const void *val, uint16_t val_len, void *ud);
typedef void (*facade_var_fn)(facade_bind_t *b, uint16_t surface_id,
                              const char *name, uint8_t type,
                              const void *val, uint16_t val_len, void *ud);
typedef void (*facade_face_crashed_fn)(facade_bind_t *b, void *ud);
typedef void (*facade_disconnected_fn)(facade_bind_t *b, void *ud);
typedef void (*facade_ack_fn)(facade_bind_t *b, int ok,
                               const char *msg, void *ud);
typedef void (*facade_state_fn)(facade_bind_t *b, uint8_t cmd,
                                const uint8_t *payload, uint16_t len, void *ud);
/* CMD_SURFACE_CLOSED — reason + siblings still open + Because text (V4).
 * Fired only when the sid was in bind's live list (no ghost closes).
 * Never fired while facade_bind_reload() is in progress. */
typedef void (*facade_surface_closed_fn)(facade_bind_t *b, uint16_t surface_id,
                                         uint8_t reason, uint32_t remaining,
                                         const char *text, void *ud);
/* Surface is live and auto-connected: first OK_SURFACE after register,
 * or after reload/swap/crash respawn. reason is REASON_* from OK_SURFACE
 * payload (REASON_NONE if absent). Fire order: list add → reloading clear
 * → this callback → existing var replay. App should re-push vars here. */
typedef void (*facade_surface_ready_fn)(facade_bind_t *b, uint16_t surface_id,
                                        uint8_t reason, void *ud);
typedef void (*facade_capture_fn)(facade_bind_t *b, uint16_t surface_id,
                                  const uint8_t *png, uint32_t png_len, void *ud);
/* Text capture: UTF-8 grid, no ANSI. text_len=0 means unsupported/failed. */
typedef void (*facade_capture_text_fn)(facade_bind_t *b, uint16_t surface_id,
                                       const char *text, uint32_t text_len, void *ud);

/* --- Connection --- */
FACADE_API facade_bind_t *facade_bind_connect(const char *facaded_uri);
FACADE_API void           facade_bind_disconnect(facade_bind_t *b);
FACADE_API int            facade_bind_fd(const facade_bind_t *b);

/* --- Session setup --- */
FACADE_API int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
FACADE_API int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text);
FACADE_API int facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id);
/* Countermand a close: show "Because..." on the viewer (Phase 4). */
FACADE_API int facade_bind_reopen_surface(facade_bind_t *b, uint16_t surface_id,
                                          const char *because_text);
FACADE_API int facade_bind_quit(facade_bind_t *b);
FACADE_API int facade_bind_reload(facade_bind_t *b, const char *bp_text);

/* --- Surface management --- */
FACADE_API uint16_t       facade_bind_surface_id(const facade_bind_t *b);
FACADE_API int            facade_bind_set_surface(facade_bind_t *b, uint16_t surface_id);
FACADE_API uint32_t       facade_bind_surface_count(const facade_bind_t *b);
FACADE_API uint16_t       facade_bind_surface_at(const facade_bind_t *b, int index);

/* --- Callbacks (global, shared across surfaces) --- */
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
/* Notify only for sids that were in the live list; muted while reloading. */
FACADE_API int facade_bind_on_surface_closed(facade_bind_t *b, facade_surface_closed_fn fn, void *ud);
/* Fires after the surface is in the list and reloading is clear. */
FACADE_API int facade_bind_on_surface_ready(facade_bind_t *b, facade_surface_ready_fn fn, void *ud);
FACADE_API int facade_bind_on_capture(facade_bind_t *b, facade_capture_fn fn, void *ud);
FACADE_API int facade_bind_on_capture_text(facade_bind_t *b, facade_capture_text_fn fn, void *ud);

/* --- Capture --- */
FACADE_API int facade_bind_capture_surface(facade_bind_t *b, uint16_t surface_id);
FACADE_API int facade_bind_capture_text(facade_bind_t *b, uint16_t surface_id);

/* --- Send to specific surface --- */
FACADE_API int facade_bind_send_signal_to(facade_bind_t *b, uint16_t surface_id,
                               const char *name, uint8_t type, const void *val);
FACADE_API int facade_bind_send_var_to(facade_bind_t *b, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

/* Read the surface's current value (live if any, else Var default).
 * Returns 0 if present, -1 if unset. *origin is BIND_ORIGIN_* from
 * bind_internal (0=unset, 1=default, 2=live) when non-NULL.
 * Pointers are owned by the cache. */
FACADE_API int facade_bind_get_var(facade_bind_t *b, uint16_t surface_id,
                       const char *name, uint8_t *type,
                       const void **val, uint16_t *val_len, int *origin);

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
/* User language pack chain (e.g. "en-GB, en, fr"). Broker stores under
 * user_prefs face_id='*'; re-emits every live surface. Max 6 packs. */
FACADE_API int facade_bind_cmd_set_language(facade_bind_t *b, const char *chain);
FACADE_API int facade_bind_cmd_import_i18n(facade_bind_t *b, const char *identity);
FACADE_API int facade_bind_cmd_clear_cache(facade_bind_t *b, const char *identity);
FACADE_API int facade_bind_cmd_set_font(facade_bind_t *b, const char *type,
                                         const char *font_path, const char *font_name);
/* net.* policy (net.share / net.peers / net.quic_listen).
 * value "" = clear the DB row (fall back to file). Admin only. */
FACADE_API int facade_bind_cmd_set_network(facade_bind_t *b, const char *key,
                                           const char *value);
/* face_id + path required; app_identity "" = global style for face. */
FACADE_API int facade_bind_cmd_set_style(facade_bind_t *b, const char *face_id,
                                         const char *app_identity, const char *path);
/* Layer 4 personal i18n override (level 3). app_identity "" = global;
 * value "" = clear override. Triggers surface re-emit on facaded. */
FACADE_API int facade_bind_cmd_set_i18n(facade_bind_t *b, const char *app_identity,
                                        const char *lang, const char *key,
                                        const char *value);
/* app_filter: NULL/"" = all surfaces; else app_name or app_identity. */
FACADE_API int facade_bind_cmd_switch_face(facade_bind_t *b, const char *face_type,
                                           const char *app_filter);
FACADE_API int facade_bind_cmd_reload_blueprint(facade_bind_t *b, const char *app_filter);
FACADE_API int facade_bind_cmd_query_fonts(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_network(facade_bind_t *b);
/* Log policy (log_policy). target ""=global, "app:<id>", "face:<type>";
 * level 0-5, or 0xFF to clear the override row. Admin only. */
FACADE_API int facade_bind_cmd_set_log(facade_bind_t *b, const char *target,
                                       int level, int rollover, int retention);
FACADE_API int facade_bind_cmd_query_log(facade_bind_t *b);
FACADE_API int facade_bind_cmd_close_surface(facade_bind_t *b, uint16_t surface_id);

/* --- Admin state queries --- */
FACADE_API int facade_bind_cmd_query_blueprints(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_faces(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_logics(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_prefs(facade_bind_t *b, const char *face);
FACADE_API int facade_bind_cmd_query_languages(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_translations(facade_bind_t *b);
FACADE_API int facade_bind_cmd_query_sessions(facade_bind_t *b);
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
/* Nested facade_bind_poll/drain from a callback (C2 — concurrency.md) */
#define FACADE_BIND_ERR_REENTRANT -6

FACADE_API const char *facade_bind_error_string(int err);

#endif /* FACADE_BIND_H */
