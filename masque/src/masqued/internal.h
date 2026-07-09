#ifndef MASQUED_INTERNAL_H
#define MASQUED_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include "masqued.h"

/* Pack/unpack */
void    pack_u16(uint8_t *buf, uint16_t val);
void    pack_u32(uint8_t *buf, uint32_t val);
uint16_t unpack_u16(const uint8_t *buf);
uint32_t unpack_u32(const uint8_t *buf);

/* Message builder */
typedef struct {
	uint8_t *data;
	uint32_t len;
} msg_buf_t;

msg_buf_t msg_begin(uint8_t msg_type, uint16_t surface_id);
int       msg_append_u8(msg_buf_t *m, uint8_t val);
int       msg_append_u16(msg_buf_t *m, uint16_t val);
int       msg_append_u32(msg_buf_t *m, uint32_t val);
int       msg_append_str(msg_buf_t *m, const char *s);
int       msg_send(ipc_server_t *srv, int handle, msg_buf_t *m);

/* String reader from payload */
const char *read_str(const uint8_t *payload, uint16_t len, uint16_t *offset);

/* Session management (session.c) */
masque_session_t *session_alloc(masqued_t *m);
masque_session_t *session_find(masqued_t *m, uint32_t id);
masque_session_t *session_find_by_handle(masqued_t *m, int handle);
void              session_free(masque_session_t *s);

/* FACE management (session.c) */
masque_face_t *face_find(masqued_t *m, const char *face_type);
masque_face_t *face_alloc(masqued_t *m);

#endif /* MASQUED_INTERNAL_H */
