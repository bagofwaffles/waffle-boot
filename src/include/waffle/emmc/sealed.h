/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-03.076: an OS image stored encrypted, made plain where it lies. Only
 * part of the stored region is ciphertext, and the header's format says
 * which: of format 3 every other 32-bit word from the first, of format 2
 * the first 128 bytes of every 64 KiB. Those bytes, joined in order, are
 * AES-256-CBC under the unit's key.
 *
 * The chain's first vector is not known here. Without it the first 16 of
 * the joined bytes alone come out wrong, and they lie in the image's first
 * two block headers, which the rest of the image gives back. The caller
 * checks each way to fill them in by the image's CRC-32.
 */
#ifndef WAFFLE_EMMC_SEALED_H
#define WAFFLE_EMMC_SEALED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "waffle/emmc/emmc.h"

#define S03_SEALED_PIECE 0x10000u
#define S03_SEALED_PIECES (S03_OS_MAX / S03_SEALED_PIECE)
#define S03_SEALED_TRIES 16u	/* places for the third header, at most */

struct s03_sealed {
	/* The board's. The unit's key; false when it does not read. */
	bool (*key)(void *ctx, uint8_t key[32]);
	/* AES-256-CBC decryption of n bytes, a multiple of 16; iv is left
	 * holding the last ciphertext block, and in and out may be the same. */
	void (*decrypt)(void *ctx, const uint8_t key[32], uint8_t iv[16], const uint8_t *in,
			uint8_t *out, size_t n);
	/* After an image's last decryption; NULL: nothing to do. */
	void (*done)(void *ctx);
	void *ctx;
	uint8_t *buf;		/* room for joined bytes, 4-aligned */
	uint32_t buf_len;	/* a multiple of 16 */

	/* One image's state. */
	uint32_t format, n, length;
	uint32_t from;		/* where the search for the third header goes on */
	unsigned tried;
	enum s03_opened way;	/* the chain's reading the image shows now */
	uint8_t first[16];	/* the first block, decrypted with a vector of zeros */
	uint8_t last[S03_SEALED_PIECES][16];	/* each piece's last ciphertext block */
};

/* Whether an image of this format can be opened on this unit: format 2 or
 * 3, and the key reads. */
bool s03_sealed_can(const struct s03_sealed *s, uint32_t format);
/* The region's n bytes at p (whole sectors, at most S03_OS_MAX) decrypted,
 * all but the first 16 joined bytes right; length is the image's. False,
 * with p as it was, when it cannot be opened. */
bool s03_sealed_decrypt(struct s03_sealed *s, uint32_t format, uint8_t *p, uint32_t n,
			uint32_t length);
/* The image at p completed in the next way there is, s->way its reading of
 * the chain: for each place the third header may have, one chain over the
 * region, then one started again at every piece. The places are looked for
 * in the first reading: in the second, an image of format 3 with a header in
 * the first 32 bytes of a later piece is not found. False when none is left. */
bool s03_sealed_next(struct s03_sealed *s, uint8_t *p);
/* The image is done with, right or not: what the state could tell of the
 * vector is wiped. */
void s03_sealed_end(struct s03_sealed *s);

#endif /* WAFFLE_EMMC_SEALED_H */
