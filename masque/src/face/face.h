#ifndef MASQUE_FACE_H
#define MASQUE_FACE_H

#include <stdint.h>

typedef struct masque_face_client masque_face_conn_t;

/* --- Connection --- */
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
void                masque_face_disconnect(masque_face_conn_t *f);
int                 masque_face_fd(const masque_face_conn_t *f);

/* --- Lifecycle --- */
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_close(masque_face_conn_t *f, uint16_t surface_id);

/* --- Send to app --- */
int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                            const char *name, uint8_t val_type, const void *val);
int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                         const char *name, uint8_t val_type, const void *val);
int masque_face_send_log(masque_face_conn_t *f, int level, const char *msg);

/* --- Receive from MASQUED --- */
int masque_face_recv(masque_face_conn_t *f, uint8_t *out_type,
                     uint16_t *out_surface_id,
                     uint8_t **out_payload, uint16_t *out_payload_len);

/* --- App connections (after handoff) --- */
int masque_face_accept_app(masque_face_conn_t *f);
int masque_face_app_fd(masque_face_conn_t *f, int idx);

/* --- Event loop --- */
int masque_face_poll(masque_face_conn_t *f, int timeout_ms);

#endif /* MASQUE_FACE_H */
