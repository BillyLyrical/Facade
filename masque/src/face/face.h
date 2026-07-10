#ifndef MASQUE_FACE_H
#define MASQUE_FACE_H

#include <stdint.h>

typedef struct masque_face_client masque_face_conn_t;

typedef void (*face_widget_fn)(uint16_t surface_id, int32_t widget_type,
                               uint32_t node_id, uint8_t child_count,
                               const uint32_t *child_ids, void *ud);
typedef void (*face_prop_fn)(uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t type,
                             const void *val, uint16_t val_len, void *ud);
typedef void (*face_bind_fn)(uint16_t surface_id, uint32_t node_id,
                             int32_t prop_key, uint8_t bind_type,
                             const char *var_name, void *ud);
typedef void (*face_done_fn)(uint16_t surface_id, void *ud);
typedef void (*face_var_fn)(uint16_t surface_id, uint32_t node_id,
                            int32_t prop_key, uint8_t type,
                            const void *val, uint16_t val_len, void *ud);
typedef void (*face_signal_fn)(uint16_t surface_id, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*face_log_fn)(int level, const char *msg, void *ud);
typedef void (*face_config_fn)(uint16_t surface_id, uint8_t dialect,
                               const char *content, uint32_t len, void *ud);

/* --- Connection --- */
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void                masque_face_disconnect(masque_face_conn_t *f);
int                 masque_face_fd(const masque_face_conn_t *f);

/* --- Lifecycle --- */
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_close(masque_face_conn_t *f, uint16_t surface_id);

/* --- Capabilities --- */
int masque_face_set_capabilities(masque_face_conn_t *f,
                                  const uint32_t *widgets, uint32_t widget_count,
                                  const uint32_t *props, uint32_t prop_count);

/* --- Surface info --- */
void *masque_face_surface_data(const masque_face_conn_t *f, uint16_t surface_id);
int   masque_face_surface_active(const masque_face_conn_t *f, uint16_t surface_id);

/* --- Callbacks --- */
int masque_face_on_widget(masque_face_conn_t *f, face_widget_fn fn, void *ud);
int masque_face_on_prop(masque_face_conn_t *f, face_prop_fn fn, void *ud);
int masque_face_on_bind(masque_face_conn_t *f, face_bind_fn fn, void *ud);
int masque_face_on_done(masque_face_conn_t *f, face_done_fn fn, void *ud);
int masque_face_on_var(masque_face_conn_t *f, face_var_fn fn, void *ud);
int masque_face_on_signal(masque_face_conn_t *f, face_signal_fn fn, void *ud);
int masque_face_set_log(masque_face_conn_t *f, face_log_fn fn, void *ud);
int masque_face_on_config(masque_face_conn_t *f, face_config_fn fn, void *ud);

/* --- Stylesheet parser (default masque-kv format) --- */
typedef struct masque_stylesheet masque_stylesheet_t;
masque_stylesheet_t *masque_stylesheet_alloc(void);
void                 masque_stylesheet_free(masque_stylesheet_t *s);
int                  masque_parse_stylesheet(const char *text, masque_stylesheet_t *out);
int                  masque_stylesheet_has_font(const masque_stylesheet_t *s);
const char          *masque_stylesheet_font(const masque_stylesheet_t *s);
int                  masque_stylesheet_font_size(const masque_stylesheet_t *s);
uint32_t             masque_stylesheet_color(const masque_stylesheet_t *s, const char *key, uint32_t def);

/* --- Send --- */
int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val);
int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                            const char *name, uint8_t type, const void *val);

int masque_face_send_var_string(masque_face_conn_t *f, uint16_t surface_id,
                                const char *name, const char *val);
int masque_face_send_var_int(masque_face_conn_t *f, uint16_t surface_id,
                             const char *name, int32_t val);
int masque_face_send_var_float(masque_face_conn_t *f, uint16_t surface_id,
                               const char *name, double val);
int masque_face_send_var_bool(masque_face_conn_t *f, uint16_t surface_id,
                              const char *name, int val);
int masque_face_send_signal_string(masque_face_conn_t *f, uint16_t surface_id,
                                   const char *name, const char *val);
int masque_face_send_signal_int(masque_face_conn_t *f, uint16_t surface_id,
                                const char *name, int32_t val);
int masque_face_send_signal_none(masque_face_conn_t *f, uint16_t surface_id,
                                 const char *name);

/* --- App connections --- */
int masque_face_accept_app(masque_face_conn_t *f);
int masque_face_app_fd(masque_face_conn_t *f);

/* --- Event loop --- */
int masque_face_poll(masque_face_conn_t *f, int timeout_ms);
int masque_face_drain(masque_face_conn_t *f);

/* --- Binding introspection --- */
typedef struct face_binding face_binding_t;
uint32_t        face_binding_count(const masque_face_conn_t *f, uint16_t surface_id);
struct face_binding *face_binding_at(const masque_face_conn_t *f, uint16_t surface_id, uint32_t idx);
const char     *face_binding_var_name(const face_binding_t *b);
uint32_t        face_binding_node_id(const face_binding_t *b);
int32_t         face_binding_prop_key(const face_binding_t *b);
uint8_t         face_binding_val_type(const face_binding_t *b);
int             face_binding_has_default(const face_binding_t *b);
const void     *face_binding_default(const face_binding_t *b);

/* --- Error --- */
#define MASQUE_FACE_ERR_CONN   -1
#define MASQUE_FACE_ERR_SEND   -2
#define MASQUE_FACE_ERR_RECV   -3
#define MASQUE_FACE_ERR_PROTO  -4
#define MASQUE_FACE_ERR_NOMEM  -5
#define MASQUE_FACE_ERR_TREE   -6

const char *masque_face_error_string(int err);

#endif /* MASQUE_FACE_H */
