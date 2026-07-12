#ifndef MASQUE_SHA256_H
#define MASQUE_SHA256_H

/* Minimal self-contained SHA256 — no dependencies beyond libc.
 * Usage:
 *   struct sha256 s;
 *   sha256_init(&s);
 *   sha256_update(&s, data, len);
 *   uint8_t hash[32];
 *   sha256_final(&s, hash);
 */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct sha256 { uint32_t h[8]; uint64_t total; uint8_t buf[64]; size_t len; };

static const uint32_t _sha256_K[64] = {
	0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
	0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
	0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
	0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
	0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
	0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
	0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
	0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static inline uint32_t _sha256_rotr(uint32_t x, int n) {
	return (x >> n) | (x << (32 - n));
}

static inline void sha256_transform(struct sha256 *s, const uint8_t *blk) {
	uint32_t w[64], a, b, c, d, e, f, g, h;
	for (int i = 0; i < 16; i++)
		w[i] = ((uint32_t)blk[i*4] << 24) | ((uint32_t)blk[i*4+1] << 16) |
		       ((uint32_t)blk[i*4+2] << 8) | (uint32_t)blk[i*4+3];
	for (int i = 16; i < 64; i++) {
		uint32_t s0 = _sha256_rotr(w[i-15],7) ^ _sha256_rotr(w[i-15],18) ^ (w[i-15]>>3);
		uint32_t s1 = _sha256_rotr(w[i-2],17) ^ _sha256_rotr(w[i-2],19) ^ (w[i-2]>>10);
		w[i] = w[i-16] + s0 + w[i-7] + s1;
	}
	a=s->h[0]; b=s->h[1]; c=s->h[2]; d=s->h[3];
	e=s->h[4]; f=s->h[5]; g=s->h[6]; h=s->h[7];
	for (int i = 0; i < 64; i++) {
		uint32_t S1 = _sha256_rotr(e,6) ^ _sha256_rotr(e,11) ^ _sha256_rotr(e,25);
		uint32_t ch = (e & f) ^ (~e & g);
		uint32_t t1 = h + S1 + ch + _sha256_K[i] + w[i];
		uint32_t S0 = _sha256_rotr(a,2) ^ _sha256_rotr(a,13) ^ _sha256_rotr(a,22);
		uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
		uint32_t t2 = S0 + mj;
		h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
	}
	s->h[0]+=a; s->h[1]+=b; s->h[2]+=c; s->h[3]+=d;
	s->h[4]+=e; s->h[5]+=f; s->h[6]+=g; s->h[7]+=h;
}

static inline void sha256_init(struct sha256 *s) {
	s->h[0]=0x6a09e667; s->h[1]=0xbb67ae85; s->h[2]=0x3c6ef372; s->h[3]=0xa54ff53a;
	s->h[4]=0x510e527f; s->h[5]=0x9b05688c; s->h[6]=0x1f83d9ab; s->h[7]=0x5be0cd19;
	s->total=0; s->len=0;
}

static inline void sha256_update(struct sha256 *s, const uint8_t *data, size_t len) {
	for (size_t i = 0; i < len; i++) {
		s->buf[s->len++] = data[i];
		if (s->len == 64) { sha256_transform(s, s->buf); s->total += 64; s->len = 0; }
	}
}

static inline void sha256_final(struct sha256 *s, uint8_t out[32]) {
	uint64_t bits = (s->total + s->len) * 8;
	s->buf[s->len++] = 0x80;
	if (s->len > 56) { while (s->len < 64) s->buf[s->len++] = 0; sha256_transform(s, s->buf); s->len = 0; }
	while (s->len < 56) s->buf[s->len++] = 0;
	for (int i = 7; i >= 0; i--) s->buf[s->len++] = (bits >> (i * 8)) & 0xff;
	sha256_transform(s, s->buf);
	for (int i = 0; i < 8; i++) {
		out[i*4]   = (s->h[i] >> 24) & 0xff;
		out[i*4+1] = (s->h[i] >> 16) & 0xff;
		out[i*4+2] = (s->h[i] >> 8) & 0xff;
		out[i*4+3] = s->h[i] & 0xff;
	}
}

/* Compute SHA256 hex string of data. Returns malloc'd 64-char hex string (caller frees). */
static inline char *sha256_hex(const void *data, size_t len) {
	struct sha256 s;
	sha256_init(&s);
	sha256_update(&s, (const uint8_t *)data, len);
	uint8_t hash[32];
	sha256_final(&s, hash);
	static const char hex[] = "0123456789abcdef";
	char *out = malloc(65);
	if (!out) return NULL;
	for (int i = 0; i < 32; i++) {
		out[i*2]   = hex[hash[i] >> 4];
		out[i*2+1] = hex[hash[i] & 0xf];
	}
	out[64] = '\0';
	return out;
}

/* Compute SHA256 of a file. Returns malloc'd hex string, or NULL on error. */
static inline char *sha256_file(const char *path) {
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	struct sha256 s;
	sha256_init(&s);
	uint8_t buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
		sha256_update(&s, buf, n);
	fclose(f);
	uint8_t hash[32];
	sha256_final(&s, hash);
	static const char hex[] = "0123456789abcdef";
	char *out = malloc(65);
	if (!out) return NULL;
	for (int i = 0; i < 32; i++) {
		out[i*2]   = hex[hash[i] >> 4];
		out[i*2+1] = hex[hash[i] & 0xf];
	}
	out[64] = '\0';
	return out;
}

#endif /* MASQUE_SHA256_H */
