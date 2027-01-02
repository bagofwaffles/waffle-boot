/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-03.076's stored form with a stand-in for the cipher, whose encryption
 * the library has no use for: a block's bytes reversed under the key. The
 * chaining, the parts that are ciphertext and the image's headers are the
 * real form's. The chain's first vector is the test's own choice, which the
 * reader is not told.
 */
#ifndef S03_TOY_SEAL_H
#define S03_TOY_SEAL_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "waffle/emmc/sealed.h"
#include "waffle/util/bytes.h"

struct toy {
	bool has_key;
	uint8_t key[32];
	unsigned keys, decrypts, dones;
	_Alignas(4) uint8_t buf[4096];
};

static const uint8_t toy_iv[16] = {
	0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE, 1, 2, 3, 4, 5, 6, 7, 8,
};

static inline bool toy_key(void *ctx, uint8_t key[32])
{
	struct toy *t = ctx;

	t->keys++;
	memcpy(key, t->key, 32);
	return t->has_key;
}

static inline void toy_decrypt(void *ctx, const uint8_t key[32], uint8_t iv[16],
			       const uint8_t *in, uint8_t *out, size_t n)
{
	struct toy *t = ctx;

	t->decrypts++;
	for (size_t at = 0; at < n; at += 16u) {
		uint8_t c[16];

		memcpy(c, in + at, 16);
		for (unsigned i = 0; i < 16u; i++)
			out[at + i] = (uint8_t)(c[15u - i] ^ key[i] ^ iv[i]);
		memcpy(iv, c, 16);
	}
}

static inline void toy_done(void *ctx)
{
	struct toy *t = ctx;

	t->dones++;
}

static inline void toy_init(struct toy *t, struct s03_sealed *s)
{
	memset(t, 0, sizeof *t);
	memset(s, 0, sizeof *s);
	t->has_key = true;
	for (unsigned i = 0; i < 32u; i++)
		t->key[i] = (uint8_t)(i * 29u + 3u);
	s->key = toy_key;
	s->decrypt = toy_decrypt;
	s->done = toy_done;
	s->ctx = t;
	s->buf = t->buf;
	s->buf_len = sizeof t->buf;
}

/* The region's n plain bytes at p (whole sectors) as they are stored. */
static inline void toy_seal(const struct toy *t, uint32_t format, bool restart, uint8_t *p,
			    uint32_t n)
{
	uint8_t v[16], x[16];
	uint32_t at[16];
	unsigned k = 0;

	memcpy(v, toy_iv, 16);
	for (uint32_t o = 0; o < n; o++) {
		if (format == 3u ? (o & 4u) != 0u : (o & 0xFFFFu) >= 128u)
			continue;
		if (restart && (o & 0xFFFFu) == 0u)
			memcpy(v, toy_iv, 16);
		at[k] = o;
		x[k++] = p[o];
		if (k < 16u)
			continue;
		for (unsigned i = 0; i < 16u; i++)
			x[i] = (uint8_t)(x[i] ^ v[i] ^ t->key[i]);
		for (unsigned i = 0; i < 16u; i++)
			v[15u - i] = x[i];
		for (unsigned i = 0; i < 16u; i++)
			p[at[i]] = v[i];
		k = 0;
	}
}

static inline void toy_header(uint8_t h[16], uint32_t code, uint32_t target, uint32_t count,
			      uint32_t argument)
{
	uint8_t x = 0;

	wb_put_le32(h, 0xAD000000u | code);
	wb_put_le32(h + 4, target);
	wb_put_le32(h + 8, count);
	wb_put_le32(h + 12, argument);
	for (unsigned i = 0; i < 16u; i++)
		x = (uint8_t)(x ^ h[i]);
	h[2] = x;
}

/* An OS image of n bytes (a multiple of 4) as they start: the first block,
 * a second of `second` bytes, one of the rest, and the end. */
static inline void toy_stream(uint8_t *d, uint32_t n, uint32_t second, uint32_t seed)
{
	for (uint32_t i = 0; i < n; i++) {
		seed = seed * 1103515245u + 12345u;
		d[i] = (uint8_t)(seed >> 16);
		if (d[i] == 0xADu)
			d[i] = 0;	/* no header by chance */
	}
	toy_header(d, 0x5004u, 0x11A00000u, 0u, n - 16u);
	toy_header(d + 16, 0x0004u, 0x08002000u, second, 0u);
	toy_header(d + 32 + second, 0x0004u, 0x84000000u, n - 64u - second, 0u);
	toy_header(d + n - 16u, 0x8004u, 0x11A00000u, 0u, 0u);
}

#endif /* S03_TOY_SEAL_H */
