/* png.c — pewter: RGB8 → PNG (stored-deflate, no zlib dep)
 *
 * PNG requires a zlib stream inside IDAT. Stored deflate blocks are
 * valid zlib and need no compressor — size is fine for a terminal grid
 * (a 200x50 8x16 raster is a few hundred KB worst case; we stay under
 * that). Adler-32 is the zlib trailer.
 */

#include "png.h"

#include <stdlib.h>
#include <string.h>

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
	static uint32_t table[256];
	static int ready;
	if (!ready) {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++)
				c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
			table[i] = c;
		}
		ready = 1;
	}
	/* Running CRC, not inverted. Start 0xFFFFFFFF, finish with ~crc. */
	for (size_t i = 0; i < len; i++)
		crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
	return crc;
}

static uint32_t adler32(const uint8_t *data, size_t len)
{
	uint32_t a = 1, b = 0;
	for (size_t i = 0; i < len; i++) {
		a = (a + data[i]) % 65521;
		b = (b + a) % 65521;
	}
	return (b << 16) | a;
}

/* One PNG chunk: len + type + data + crc. */
static uint8_t *chunk_append(uint8_t *buf, size_t *pos, size_t *cap,
                             const char *type, const uint8_t *data, uint32_t dlen)
{
	size_t need = *pos + 12 + dlen;
	if (need > *cap) {
		size_t ncap = *cap ? *cap : 256;
		while (ncap < need)
			ncap *= 2;
		uint8_t *n = realloc(buf, ncap);
		if (!n)
			return NULL;
		buf = n;
		*cap = ncap;
	}
	uint8_t *p = buf + *pos;
	put_be32(p, dlen);
	memcpy(p + 4, type, 4);
	if (dlen && data)
		memcpy(p + 8, data, dlen);
	uint32_t crc = 0xFFFFFFFFu;
	crc = crc32_update(crc, (const uint8_t *)type, 4);
	if (dlen && data)
		crc = crc32_update(crc, data, dlen);
	put_be32(p + 8 + dlen, ~crc);
	*pos += 12 + dlen;
	return buf;
}

/* zlib stream of stored (BTYPE=00) deflate blocks over raw. */
static uint8_t *zlib_store(const uint8_t *raw, size_t raw_len, size_t *out_len)
{
	size_t nblocks = (raw_len + 65534) / 65535;
	if (nblocks == 0)
		nblocks = 1;
	size_t cap = 2 + nblocks * 5 + raw_len + 4;
	uint8_t *z = malloc(cap);
	if (!z)
		return NULL;
	size_t p = 0;
	z[p++] = 0x78; /* CMF: deflate, 32K window */
	z[p++] = 0x01; /* FLG: check bits, no dict */
	size_t off = 0;
	do {
		size_t n = raw_len - off;
		if (n > 65535)
			n = 65535;
		int final = (off + n >= raw_len);
		z[p++] = final ? 0x01 : 0x00;
		z[p++] = (uint8_t)(n & 0xFF);
		z[p++] = (uint8_t)(n >> 8);
		z[p++] = (uint8_t)(~n & 0xFF);
		z[p++] = (uint8_t)((~n >> 8) & 0xFF);
		if (n) {
			memcpy(z + p, raw + off, n);
			p += n;
		}
		off += n;
	} while (off < raw_len);
	uint32_t ad = adler32(raw, raw_len);
	put_be32(z + p, ad);
	p += 4;
	*out_len = p;
	return z;
}

uint8_t *pew_png_encode_rgb(const uint8_t *rgb, int w, int h, uint32_t *out_len)
{
	if (!rgb || w <= 0 || h <= 0 || w > 4096 || h > 4096)
		return NULL;

	/* Filtered scanlines: one filter byte (0) + 3*w RGB per row. */
	size_t stride = (size_t)w * 3 + 1;
	size_t raw_len = stride * (size_t)h;
	uint8_t *raw = malloc(raw_len);
	if (!raw)
		return NULL;
	for (int y = 0; y < h; y++) {
		uint8_t *row = raw + (size_t)y * stride;
		row[0] = 0; /* filter: None */
		memcpy(row + 1, rgb + (size_t)y * (size_t)w * 3, (size_t)w * 3);
	}

	size_t zlen = 0;
	uint8_t *z = zlib_store(raw, raw_len, &zlen);
	free(raw);
	if (!z)
		return NULL;

	size_t cap = 256, pos = 0;
	uint8_t *png = malloc(cap);
	if (!png) {
		free(z);
		return NULL;
	}

	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	memcpy(png, sig, 8);
	pos = 8;

	uint8_t ihdr[13];
	put_be32(ihdr, (uint32_t)w);
	put_be32(ihdr + 4, (uint32_t)h);
	ihdr[8] = 8;  /* bit depth */
	ihdr[9] = 2;  /* colour type: truecolour RGB */
	ihdr[10] = 0; /* compression */
	ihdr[11] = 0; /* filter */
	ihdr[12] = 0; /* interlace */
	png = chunk_append(png, &pos, &cap, "IHDR", ihdr, 13);
	if (!png) {
		free(z);
		return NULL;
	}
	png = chunk_append(png, &pos, &cap, "IDAT", z, (uint32_t)zlen);
	free(z);
	if (!png)
		return NULL;
	png = chunk_append(png, &pos, &cap, "IEND", NULL, 0);
	if (!png)
		return NULL;

	if (out_len)
		*out_len = (uint32_t)pos;
	return png;
}
