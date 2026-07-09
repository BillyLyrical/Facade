#ifndef MASQUE_BIND_H
#define MASQUE_BIND_H

#include <stdint.h>

typedef struct masque_bind masque_bind_t;

/* --- Connection --- */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);
int            masque_bind_fd(const masque_bind_t *b);

/* --- Session setup --- */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text,
                         const char *facade_pref);

/* --- After handoff — direct to FACE --- */
int masque_bind_send_signal(masque_bind_t *b, const char *name,
                            uint8_t val_type, const void *val);
int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t val_type, const void *val);

/* --- Receive --- */
int masque_bind_recv(masque_bind_t *b, uint8_t *out_type,
                     uint16_t *out_surface_id,
                     uint8_t **out_payload, uint16_t *out_payload_len);

/* --- Event loop --- */
int masque_bind_poll(masque_bind_t *b, int timeout_ms);

/* --- Error --- */
const char *masque_bind_error_string(int err);

#endif /* MASQUE_BIND_H */
