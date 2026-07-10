#ifndef MASQUE_BIND_H
#define MASQUE_BIND_H

#include <stdint.h>

typedef struct masque_bind masque_bind_t;

/* Callback types */
typedef void (*masque_signal_fn)(masque_bind_t *b, const char *name,
                                 uint8_t type, const void *val,
                                 uint16_t val_len, void *ud);
typedef void (*masque_var_fn)(masque_bind_t *b, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud);
typedef void (*masque_face_crashed_fn)(masque_bind_t *b, void *ud);
typedef void (*masque_disconnected_fn)(masque_bind_t *b, void *ud);

/* --- Connection --- */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);
int            masque_bind_fd(const masque_bind_t *b);

/* --- Session setup --- */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text,
                         const char *facade_pref);

/* --- Callbacks --- */
int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud);
int masque_bind_on_var(masque_bind_t *b, const char *name,
                       masque_var_fn fn, void *ud);
int masque_bind_on_var_all(masque_bind_t *b, masque_var_fn fn, void *ud);
int masque_bind_on_face_crashed(masque_bind_t *b,
                                masque_face_crashed_fn fn, void *ud);
int masque_bind_on_disconnected(masque_bind_t *b,
                                masque_disconnected_fn fn, void *ud);

/* --- Send (after handoff, direct to FACE) --- */
int masque_bind_send_signal(masque_bind_t *b, const char *name,
                            uint8_t type, const void *val);
int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val);

/* Typed convenience wrappers */
int masque_bind_send_signal_string(masque_bind_t *b, const char *name, const char *val);
int masque_bind_send_signal_int(masque_bind_t *b, const char *name, int32_t val);
int masque_bind_send_signal_float(masque_bind_t *b, const char *name, double val);
int masque_bind_send_signal_none(masque_bind_t *b, const char *name);

int masque_bind_send_var_string(masque_bind_t *b, const char *name, const char *val);
int masque_bind_send_var_int(masque_bind_t *b, const char *name, int32_t val);
int masque_bind_send_var_float(masque_bind_t *b, const char *name, double val);
int masque_bind_send_var_bool(masque_bind_t *b, const char *name, int val);

/* --- Shutdown request (for testing harness) --- */
int masque_bind_send_shutdown(masque_bind_t *b);

/* --- Event loop --- */
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
int masque_bind_drain(masque_bind_t *b);

/* --- Error --- */
#define MASQUE_BIND_ERR_CONN   -1
#define MASQUE_BIND_ERR_SEND   -2
#define MASQUE_BIND_ERR_RECV   -3
#define MASQUE_BIND_ERR_PROTO  -4
#define MASQUE_BIND_ERR_NOMEM  -5

const char *masque_bind_error_string(int err);

#endif /* MASQUE_BIND_H */
