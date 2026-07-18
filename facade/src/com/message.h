#ifndef FACADE_MESSAGE_H
#define FACADE_MESSAGE_H

#include <stdint.h>
#include <stddef.h>
#include "wire.h"
#include "ipc_server.h"

/* --- Pack/unpack (little-endian) --- */

void     pack_u16(uint8_t *buf, uint16_t val);
void     pack_u32(uint8_t *buf, uint32_t val);
uint16_t unpack_u16(const uint8_t *buf);
uint32_t unpack_u32(const uint8_t *buf);
void     pack_i16(uint8_t *buf, int16_t val);
void     pack_i32(uint8_t *buf, int32_t val);
int16_t  unpack_i16(const uint8_t *buf);
int32_t  unpack_i32(const uint8_t *buf);

/* --- Message buffer --- */

typedef struct {
	uint8_t *data;
	uint32_t len;
} msg_buf_t;

/* --- Message builder (small header: 4 bytes) --- */

msg_buf_t msg_begin(uint8_t cmd, uint16_t session, uint8_t surface);
int       msg_append_u8(msg_buf_t *m, uint8_t val);
int       msg_append_u16(msg_buf_t *m, uint16_t val);
int       msg_append_u32(msg_buf_t *m, uint32_t val);
int       msg_append_str(msg_buf_t *m, const char *s);
int       msg_send(ipc_server_t *srv, int handle, msg_buf_t *m);

/* --- String reader from payload --- */

const char *read_str(const uint8_t *payload, uint16_t len, uint16_t *offset);

#endif /* FACADE_MESSAGE_H */
