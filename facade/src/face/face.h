#ifndef FACADE_FACE_H
#define FACADE_FACE_H

#include <stddef.h>
#include <stdint.h>

#define FACADE_API __attribute__((visibility("default")))

/*
 * All functions below are public API — they MUST be exported from the .so.
 * With -fvisibility=hidden (Makefile), only FACADE_API symbols survive.
 * Never remove FACADE_API from a public function or the linker will strip it.
 */

typedef struct facade_face_client facade_face_conn_t;

/* Topology A: a window is (session_id, surface_id). surface_id is
 * session-local (u8 on the wire). Face state MUST key this pair — a
 * shared face hosts many sessions. Never use surface_id alone. */

typedef void (*face_widget_fn)(uint16_t session_id, uint16_t surface_id, int32_t widget_type,
                               uint32_t node_id, uint8_t child_count,
                               const uint32_t *child_ids, void *ud);
typedef void (*face_prop_fn)(uint16_t session_id, uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t type,
                             const void *val, uint16_t val_len, void *ud);
typedef void (*face_bind_fn)(uint16_t session_id, uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t bind_type,
                             const char *var_name, void *ud);
typedef void (*face_done_fn)(uint16_t session_id, uint16_t surface_id, void *ud);
typedef void (*face_var_fn)(uint16_t session_id, uint16_t surface_id, uint32_t node_id,
                            int32_t prop_key, uint8_t type,
                            const void *val, uint16_t val_len, void *ud);
typedef void (*face_signal_fn)(uint16_t session_id, uint16_t surface_id, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*face_log_fn)(int level, const char *msg, void *ud);
typedef void (*face_config_fn)(uint16_t session_id, uint16_t surface_id, uint8_t dialect,
                               const char *content, uint32_t len, void *ud);
typedef void (*face_close_fn)(uint16_t session_id, uint16_t surface_id, void *ud);
/* Phase 4: Reopen Prompt — app countermanded close with Because text. */
typedef void (*face_prompt_reopen_fn)(uint16_t session_id, uint16_t surface_id, uint8_t reason,
                                      uint32_t remaining, const char *text,
                                      void *ud);
/* Phase 5: hide for replace (reload/swap) — do not destroy, do not send CLOSE. */
typedef void (*face_hide_fn)(uint16_t session_id, uint16_t surface_id, uint8_t reason, void *ud);
typedef void (*face_capture_fn)(uint16_t session_id, uint16_t surface_id, void *ud);

/* --- Connection --- */
FACADE_API facade_face_conn_t *facade_face_connect(const char *facaded_uri, uint32_t session_id);
FACADE_API void                facade_face_disconnect(facade_face_conn_t *f);
FACADE_API int                 facade_face_fd(const facade_face_conn_t *f);

/* --- Lifecycle --- */
/* Compose the policy app-channel URI: unix://$FACADE_HOME/sock/<stem>-<sid>-<nonce>.sock
 * Socket home policy (P1-P6): every Facade UDS lives under $FACADE_HOME/sock/
 * unless the caller passes a full URI to facade_face_hello. Tidy-up: the
 * face lib unlinks this file on facade_face_disconnect. */
FACADE_API int facade_face_listen_uri(char *buf, size_t cap,
                                      const char *stem, uint32_t session_id);
/* listen_uri_or_stem: a full URI ("unix://…", "peer://…") is used as-is;
 * a bare stem ("veneer") or NULL is composed under $FACADE_HOME/sock/. */
FACADE_API int facade_face_hello(facade_face_conn_t *f, const char *listen_uri_or_stem);
FACADE_API int facade_face_ready(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);
FACADE_API int facade_face_close(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);
/* H1: buffer bound vars while the face rebuilds widgets asynchronously.
 * Pair mark_unbuilt (start stashing) with mark_built (flush stash, then
 * deliver live). Default is built -- sync-build faces need no calls. */
FACADE_API void facade_face_surface_mark_unbuilt(facade_face_conn_t *f,
                                                 uint32_t session_id,
                                                 uint32_t surface_id);
FACADE_API void facade_face_surface_mark_built(facade_face_conn_t *f,
                                               uint32_t session_id,
                                               uint32_t surface_id);
/* Same as facade_face_close with an explicit REASON_* (wire: u8 reason). */
FACADE_API int facade_face_close_with_reason(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                             uint8_t reason);
/* Reopen Prompt results (Phase 4). */
FACADE_API int facade_face_reopen_ok(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);
FACADE_API int facade_face_force_close(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);

/* --- Capabilities --- */
FACADE_API int facade_face_set_capabilities(facade_face_conn_t *f,
                                   const uint32_t *widgets, uint32_t widget_count,
                                   const uint32_t *props, uint32_t prop_count);

/* --- Style dialect priorities --- */
/* Set preferred style dialects in priority order (highest first).
 * Example: facade_face_set_style_dialects(f, [STYLE_DIALECT_CSS, STYLE_DIALECT_FACADE_KV], 2)
 * means "give me CSS if available, else facade-kv". */
FACADE_API int facade_face_set_style_dialects(facade_face_conn_t *f,
                                   const uint8_t *dialects, uint8_t count);

/* --- Surface info --- */
FACADE_API void *facade_face_surface_data(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);
FACADE_API int   facade_face_surface_active(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);

/* --- Callbacks --- */
FACADE_API int facade_face_on_widget(facade_face_conn_t *f, face_widget_fn fn, void *ud);
FACADE_API int facade_face_on_prop(facade_face_conn_t *f, face_prop_fn fn, void *ud);
FACADE_API int facade_face_on_bind(facade_face_conn_t *f, face_bind_fn fn, void *ud);
FACADE_API int facade_face_on_done(facade_face_conn_t *f, face_done_fn fn, void *ud);
FACADE_API int facade_face_on_var(facade_face_conn_t *f, face_var_fn fn, void *ud);
FACADE_API int facade_face_on_signal(facade_face_conn_t *f, face_signal_fn fn, void *ud);
FACADE_API int facade_face_set_log(facade_face_conn_t *f, face_log_fn fn, void *ud);
FACADE_API int facade_face_on_config(facade_face_conn_t *f, face_config_fn fn, void *ud);
FACADE_API int facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud);
FACADE_API int facade_face_on_prompt_reopen(facade_face_conn_t *f,
                                            face_prompt_reopen_fn fn, void *ud);
FACADE_API int facade_face_on_hide(facade_face_conn_t *f, face_hide_fn fn, void *ud);
FACADE_API int facade_face_on_close_ack(facade_face_conn_t *f,
                                         void (*fn)(uint16_t session_id, uint16_t surface_id, void *ud), void *ud);
FACADE_API int facade_face_on_capture(facade_face_conn_t *f, face_capture_fn fn, void *ud);
/* Text capture — same shape as image capture. Missing handler → len=0 reply. */
FACADE_API int facade_face_on_capture_text(facade_face_conn_t *f, face_capture_fn fn, void *ud);

/* --- Stylesheet parser (default facade-kv format) --- */
typedef struct facade_stylesheet facade_stylesheet_t;
FACADE_API facade_stylesheet_t *facade_stylesheet_alloc(void);
FACADE_API void                 facade_stylesheet_free(facade_stylesheet_t *s);
FACADE_API int                  facade_parse_stylesheet(const char *text, facade_stylesheet_t *out);
FACADE_API int                  facade_stylesheet_has_font(const facade_stylesheet_t *s);
FACADE_API const char          *facade_stylesheet_font(const facade_stylesheet_t *s);
FACADE_API int                  facade_stylesheet_font_size(const facade_stylesheet_t *s);
FACADE_API uint32_t             facade_stylesheet_color(const facade_stylesheet_t *s, const char *key, uint32_t def);

/* --- Send --- */
FACADE_API int facade_face_send_var(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val);
FACADE_API int facade_face_send_signal(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

FACADE_API int facade_face_send_var_string(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                const char *name, const char *val);
FACADE_API int facade_face_send_var_int(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                             const char *name, int32_t val);
FACADE_API int facade_face_send_var_float(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                               const char *name, double val);
FACADE_API int facade_face_send_var_bool(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                              const char *name, int val);
FACADE_API int facade_face_send_signal_string(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                   const char *name, const char *val);
FACADE_API int facade_face_send_signal_int(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                const char *name, int32_t val);
FACADE_API int facade_face_send_signal_none(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                 const char *name);

/* --- Capture --- */
FACADE_API int facade_face_send_capture_image(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                   const uint8_t *png, uint32_t png_len);
/* UTF-8 grid, no ANSI. text_len=0 means unsupported/failed. */
FACADE_API int facade_face_send_capture_text(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id,
                                  const char *text, uint32_t text_len);

/* --- Attach API (option B) — face-socket discover / take / release ---
 * Works before FACE_HELLO (and without being seat). Same wire codes as
 * CMD_FACE_SESSIONS / FACE_ATTACH / FACE_RELEASE (0x28–0x2A).
 * Return: >= 0 is FACE_ATTACH_* status (0 = ok); < 0 is FACADE_FACE_ERR_*. */

#define FACADE_FACE_ATTACH_OK           0  /* wire FACE_ATTACH_OK */
#define FACADE_FACE_ATTACH_DENIED       1
#define FACADE_FACE_ATTACH_NO_SESSION   2
#define FACADE_FACE_ATTACH_BUSY         3
#define FACADE_FACE_ATTACH_UNSUPPORTED  4

#define FACADE_FACE_ATTACH_TAKE       1  /* wire FACE_ATTACH_TAKE */
#define FACADE_FACE_ATTACH_GIVEN      2
#define FACADE_FACE_ATTACH_OBSERVE    3  /* multi-viewer: read-only, no seat */

#define FACADE_FACE_SESSIONS_MAX        32
#define FACADE_FACE_SESSION_SURFACES_MAX 8
#define FACADE_FACE_NAME_MAX            64
#define FACADE_FACE_TYPE_MAX            64

typedef struct {
	uint8_t id;
	char    face_type[FACADE_FACE_TYPE_MAX]; /* "" if none */
	uint8_t sm_state;                       /* surface_state_t */
	uint8_t active;
	/* Declared Window[title(...)] + blueprint name from REGISTER.
	 * "" if none. Stable identity — runtime title changes not tracked. */
	char    title[FACADE_FACE_NAME_MAX];
	char    bp_name[FACADE_FACE_NAME_MAX];
} facade_face_surface_info_t;

typedef struct {
	uint32_t session_id;
	char     app_name[FACADE_FACE_NAME_MAX];
	char     app_identity[FACADE_FACE_NAME_MAX];
	uint8_t  surface_count;
	facade_face_surface_info_t surfaces[FACADE_FACE_SESSION_SURFACES_MAX];
} facade_face_session_info_t;

typedef struct {
	uint8_t  status;  /* FACE_ATTACH_* (0 = ok) */
	uint16_t count;
	facade_face_session_info_t sessions[FACADE_FACE_SESSIONS_MAX];
} facade_face_sessions_t;

/* Discover — any connected face client; no seat required. */
FACADE_API int facade_face_query_sessions(facade_face_conn_t *f,
                                          facade_face_sessions_t *out);

/* Attach — mode FACADE_FACE_ATTACH_*.
 * TAKE: before facade_face_hello; face_type required (caller identity).
 * OBSERVE: multi-viewer read-only; no FACE_HELLO / FACE_READY / app handoff.
 *   Broker fans out NEW_SURFACE + close/hide lifecycle to this handle.
 *   Use facade_face_wait_for_tree() after a successful OBSERVE.
 * surface_id 0 = first/only live surface of the session.
 * out_surface_id / out_session_id may be NULL. */
FACADE_API int facade_face_attach(facade_face_conn_t *f, uint8_t mode,
                                  uint32_t session_id, uint8_t surface_id,
                                  const char *face_type,
                                  uint8_t *out_surface_id,
                                  uint32_t *out_session_id);

/* Release — detach this connection from the surface.
 * Seat (external TAKE): broker REPLACEs to prev face (normal spawn).
 * Observer: drops fan-out only; drive seat unchanged. */
FACADE_API int facade_face_release(facade_face_conn_t *f,
                                   uint32_t session_id, uint8_t surface_id,
                                   uint8_t *out_surface_id,
                                   uint32_t *out_session_id);

/* Split-seat write-wheel — requires an existing OBSERVE attach on the
 * surface. Holder's facade_face_send_var()/send_signal() reach the app
 * via the broker while the seat keeps the display. Release returns the
 * wheel to the seat; this connection stays observing. */
FACADE_API int facade_face_wheel_take(facade_face_conn_t *f,
                                      uint32_t session_id, uint8_t surface_id,
                                      uint8_t *out_surface_id,
                                      uint32_t *out_session_id);
FACADE_API int facade_face_wheel_release(facade_face_conn_t *f,
                                         uint32_t session_id, uint8_t surface_id,
                                         uint8_t *out_surface_id,
                                         uint32_t *out_session_id);

/* --- App connections --- */
FACADE_API int facade_face_accept_app(facade_face_conn_t *f);
FACADE_API int facade_face_app_fd(facade_face_conn_t *f);

/* --- Event loop --- */
FACADE_API int facade_face_poll(facade_face_conn_t *f, int timeout_ms);
FACADE_API int facade_face_drain(facade_face_conn_t *f);

/* --- Startup helper --- */
/* Wait for the first tree from facaded after FACE_HELLO.
 * Calls drain_cmd internally. Returns >0 if a tree arrived,
 * 0 on timeout, <0 on error/disconnect.
 *
 * WARNING: Do NOT hand-roll the startup wait loop yourself.
 * The on_done callback fires during drain, and there are timing
 * subtleties between on_done, g_idle_add, and gtk_main that cause
 * subtle crashes. Use this helper instead. */
FACADE_API int facade_face_wait_for_tree(facade_face_conn_t *f, int timeout_ms);

/* --- Binding introspection --- */
typedef struct face_binding face_binding_t;
FACADE_API uint32_t        face_binding_count(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);
FACADE_API struct face_binding *face_binding_at(const facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id, uint32_t idx);
FACADE_API const char     *face_binding_var_name(const face_binding_t *b);
FACADE_API uint32_t        face_binding_node_id(const face_binding_t *b);
FACADE_API int32_t         face_binding_prop_key(const face_binding_t *b);
FACADE_API uint8_t         face_binding_val_type(const face_binding_t *b);
FACADE_API int             face_binding_has_default(const face_binding_t *b);
FACADE_API const void     *face_binding_default(const face_binding_t *b);

/* --- Error --- */
#define FACADE_FACE_ERR_CONN   -1
#define FACADE_FACE_ERR_SEND   -2
#define FACADE_FACE_ERR_RECV   -3
#define FACADE_FACE_ERR_PROTO  -4
#define FACADE_FACE_ERR_NOMEM  -5
#define FACADE_FACE_ERR_TREE   -6
/* Nested facade_face_poll/drain from a callback (C2 — concurrency.md) */
#define FACADE_FACE_ERR_REENTRANT -7

FACADE_API const char *facade_face_error_string(int err);

#endif /* FACADE_FACE_H */
