/* SPDX-License-Identifier: GPL-2.0-or-later */
/* S-03.076: see waffle/emmc/sealed.h. */
#include "waffle/emmc/sealed.h"

#include "waffle/boot/handoff.h"
#include "waffle/util/bytes.h"

#define BLOCK 16u
/* The first two headers of an OS image: the flags and boot code of each,
 * and the first's target, which format 2 does not leave in the clear. */
#define FIRST_CODE 0x5004u
#define SECOND_CODE 0x0004u
#define FIRST_TARGET 0x11A00000u
#define BCODE 4u		/* the boot code, bits 3-0, of every header */

/* The ciphertext: `run` bytes at every multiple of `step`. */
struct cover {
	uint32_t run, step;
};

static struct cover cover_of(uint32_t format)
{
	return format == 3u ? (struct cover){ 4u, 8u } :
			      (struct cover){ 128u, S03_SEALED_PIECE };
}

static void copy(uint8_t *to, const uint8_t *from, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++)
		to[i] = from[i];
}

/* The joined bytes [at, at + n) of the piece at p, to b or back from it. */
static void joined(struct cover c, uint8_t *p, uint32_t at, uint8_t *b, uint32_t n, bool back)
{
	while (n != 0u) {
		const uint32_t in = at % c.run;
		const uint32_t k = c.run - in < n ? c.run - in : n;
		uint8_t *q = p + at / c.run * c.step + in;

		if (back)
			copy(q, b, k);
		else
			copy(b, q, k);
		at += k;
		b += k;
		n -= k;
	}
}

bool s03_sealed_can(const struct s03_sealed *s, uint32_t format)
{
	uint8_t key[32];
	const bool can = (format == 2u || format == 3u) && s->key(s->ctx, key);

	wb_wipe(key, sizeof key);
	return can;
}

bool s03_sealed_decrypt(struct s03_sealed *s, uint32_t format, uint8_t *p, uint32_t n,
			uint32_t length)
{
	const struct cover c = cover_of(format);
	uint8_t key[32], iv[BLOCK] = { 0 };

	if (format < 2u || format > 3u || n > S03_OS_MAX || length > n || !s->key(s->ctx, key)) {
		wb_wipe(key, sizeof key);
		return false;
	}
	for (uint32_t i = 0; i * S03_SEALED_PIECE < n; i++) {
		uint8_t *piece = p + i * S03_SEALED_PIECE;
		const uint32_t left = n - i * S03_SEALED_PIECE;
		const uint32_t len = left < S03_SEALED_PIECE ? left : S03_SEALED_PIECE;
		const uint32_t total = len / c.step * c.run + (len % c.step != 0u ? c.run : 0u);
		uint32_t k;

		for (uint32_t at = 0; at < total; at += k) {
			k = total - at < s->buf_len ? total - at : s->buf_len;
			joined(c, piece, at, s->buf, k, false);
			s->decrypt(s->ctx, key, iv, s->buf, s->buf, k);
			joined(c, piece, at, s->buf, k, true);
		}
		copy(s->last[i], iv, BLOCK);
	}
	wb_wipe(key, sizeof key);
	if (s->done != NULL)
		s->done(s->ctx);
	s->format = format;
	s->n = n;
	s->length = length;
	s->from = 2u * S05_LDR_HEADER;
	s->tried = 0;
	s->way = S03_NOT_SEALED;
	joined(c, p, 0u, s->first, BLOCK, false);
	return true;
}

/* A header at h with this code and count, its checksum made right over its
 * target and argument as they stand. */
static void put_header(uint8_t h[S05_LDR_HEADER], uint32_t code, uint32_t count)
{
	uint8_t x = 0;

	wb_put_le32(h, (uint32_t)S05_LDR_SIGNATURE << 24 | code);
	wb_put_le32(h + 8, count);
	for (unsigned i = 0; i < S05_LDR_HEADER; i++)
		x = (uint8_t)(x ^ h[i]);
	h[2] = x;
}

/* Whether the headers from off on lead from one to the next to the end of
 * the stream. */
static bool leads_to_end(const uint8_t *img, uint32_t len, uint32_t off)
{
	struct s05_block b;

	do {
		if (s05_ldr_next(img, len, &off, &b) != 0 || (b.code & 15u) != BCODE)
			return false;
	} while (!s05_ends_stream(b.flags));
	return true;
}

/* Format 2: the 16 bytes are the first header whole. */
static bool fill_2(struct s03_sealed *s, uint8_t *p)
{
	if (s->tried != 0u || s->length < S05_LDR_HEADER)
		return false;
	s->tried = 1;
	wb_put_le32(p + 4, FIRST_TARGET);
	wb_put_le32(p + 12, s->length - S05_LDR_HEADER);
	put_header(p, FIRST_CODE, 0u);
	return true;
}

/* Format 3: they are the codes and counts of the first two headers, and
 * the second's count is where the third header says. */
static bool fill_3(struct s03_sealed *s, uint8_t *p)
{
	for (uint32_t o = s->from; s->tried < S03_SEALED_TRIES &&
				   (uint64_t)o + S05_LDR_HEADER <= s->length; o += 4u) {
		if (p[o + 3u] != S05_LDR_SIGNATURE || !leads_to_end(p, s->length, o))
			continue;
		put_header(p, FIRST_CODE, 0u);
		put_header(p + S05_LDR_HEADER, SECOND_CODE, o - 2u * S05_LDR_HEADER);
		s->from = o + 4u;
		s->tried++;
		return true;
	}
	return false;
}

/* One reading of the chain turned into the other. They differ in the first
 * block of each piece but the first: what went in there is the block before
 * in the one, and the first vector in the other, which is what the first
 * block as decrypted and as filled in give. */
static void other_reading(const struct s03_sealed *s, uint8_t *p)
{
	const struct cover c = cover_of(s->format);
	uint8_t right[BLOCK], b[BLOCK];

	joined(c, p, 0u, right, BLOCK, false);
	for (uint32_t i = 1; i * S03_SEALED_PIECE < s->n; i++) {
		joined(c, p + i * S03_SEALED_PIECE, 0u, b, BLOCK, false);
		for (unsigned k = 0; k < BLOCK; k++)
			b[k] = (uint8_t)(b[k] ^ s->last[i - 1u][k] ^ s->first[k] ^ right[k]);
		joined(c, p + i * S03_SEALED_PIECE, 0u, b, BLOCK, true);
	}
}

bool s03_sealed_next(struct s03_sealed *s, uint8_t *p)
{
	if (s->way == S03_ONE_CHAIN && s->n > S03_SEALED_PIECE) {
		other_reading(s, p);
		s->way = S03_CHAIN_RESTARTED;
		return true;
	}
	if (s->way == S03_CHAIN_RESTARTED)
		other_reading(s, p);		/* back to the one chain */
	s->way = S03_ONE_CHAIN;
	if (s->format == 3u ? fill_3(s, p) : fill_2(s, p))
		return true;
	s->way = S03_NOT_SEALED;
	return false;
}

void s03_sealed_end(struct s03_sealed *s)
{
	wb_wipe(s->first, sizeof s->first);
}
