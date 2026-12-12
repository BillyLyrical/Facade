/* message.c */
/* Message building, packing, and reading utilities */

#include "message.h"
#include <stdlib.h>
#include <string.h>

/* --- Pack/unpack (little-endian) --- */

void pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)(val >> 8);
}

void pack_u32(uint8_t *buf, uint32_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
	buf[2] = (uint8_t)((val >> 16) & 0xFF);
	buf[3] = (uint8_t)(val >> 24);
}

uint16_t unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

uint32_t unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

void pack_i16(uint8_t *buf, int16_t val) {
	pack_u16(buf, (uint16_t)val);
}

void pack_i32(uint8_t *buf, int32_t val) {
	pack_u32(buf, (uint32_t)val);
}

int16_t unpack_i16(const uint8_t *buf) {
	return (int16_t)unpack_u16(buf);
}

int32_t unpack_i32(const uint8_t *buf) {
	return (int32_t)unpack_u32(buf);
}

/* --- Message builder --- */

msg_buf_t msg_begin(uint8_t cmd, uint16_t session, uint8_t surface) {
	msg_buf_t m = {0};
	m.len = WIRE_HEADER_SMALL;
	m.data = malloc(m.len);
	if (m.data) {
		m.data[0] = cmd;
		pack_u16(m.data + 1, session);
		m.data[3] = surface;
	}
	return m;
}

int msg_append_u8(msg_buf_t *m, uint8_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 1);
	if (!tmp) return -1;
	tmp[m->len] = val;
	m->data = tmp;
	m->len++;
	return 0;
}

int msg_append_u16(msg_buf_t *m, uint16_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 2);
	if (!tmp) return -1;
	pack_u16(tmp + m->len, val);
	m->data = tmp;
	m->len += 2;
	return 0;
}

int msg_append_u32(msg_buf_t *m, uint32_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 4);
	if (!tmp) return -1;
	pack_u32(tmp + m->len, val);
	m->data = tmp;
	m->len += 4;
	return 0;
}

int msg_append_str(msg_buf_t *m, const char *s) {
	uint16_t len = s ? (uint16_t)strlen(s) : 0;
	if (msg_append_u16(m, len) < 0) return -1;
	if (len > 0) {
		uint8_t *tmp = realloc(m->data, m->len + len);
		if (!tmp) return -1;
		memcpy(tmp + m->len, s, len);
		m->data = tmp;
		m->len += len;
	}
	return 0;
}

#ifndef FACADE_MESSAGE_NO_SEND
int msg_send(ipc_server_t *srv, int handle, msg_buf_t *m) {
	int rc = ipc_server_send(srv, handle, m->data, m->len);
	free(m->data);
	m->data = NULL;
	m->len = 0;
	return rc;
}
#endif

/* --- String reader from payload --- */

const char *read_str(const uint8_t *payload, uint16_t len, uint16_t *offset) {
	if (*offset + 2 > len) return NULL;
	uint16_t slen = unpack_u16(payload + *offset);
	*offset += 2;
	if (*offset + slen > len) return NULL;
	char *s = malloc(slen + 1);
	if (!s) return NULL;
	memcpy(s, payload + *offset, slen);
	s[slen] = '\0';
	*offset += slen;
	return s;
}
