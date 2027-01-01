/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-03.076: an OS image stored encrypted (src/core/emmc/sealed.c), through
 * the whole load (src/core/emmc/emmc.c): the model's vectors with the real
 * cipher, then images of both formats and both readings of the chain with
 * s03_toy_seal.h's, and those that must not open. No reader is given the
 * chain's first vector.
 */
#include <string.h>

#include "s02_check.h"
#include "s03_fake_emmc.h"
#include "s03_toy_seal.h"
#include "vectors/s03_vectors.h"
#include "waffle/boot/handoff.h"
#include "waffle/install/crypto.h"

#define N(a) (sizeof(a) / sizeof((a)[0]))

static struct fake_emmc g_e;
static struct s03_emmc_ops g_ops;
static uint8_t g_staging[S03_OS_MAX];
static uint8_t g_img[FE_B_MAX];
static struct s03_sealed g_s;
static struct toy g_t;

static struct s03_load load(struct s03_sealed *s)
{
	struct s03_env env;
	struct s03_load ld;

	fe_reset(&g_e);
	env = fe_env(&g_e, &g_ops);
	env.sealed = s;
	memset(&ld, 0xA5, sizeof ld);
	s03_load_os(&env, g_staging, sizeof g_staging, &ld);
	return ld;
}

static unsigned image_reads(void)
{
	unsigned k = 0;

	for (unsigned i = 0; i < g_e.nlog; i++)
		k += g_e.log[i].kind == 'r' && g_e.log[i].a != 0u;	/* past the header */
	return k;
}

/* --- the model's vectors, the real cipher --- */

static const uint8_t *g_real_key;

/* cppcheck-suppress constParameterCallback ; s03_sealed.key fixes the type */
static bool real_key(void *ctx, uint8_t key[32])
{
	(void)ctx;
	memcpy(key, g_real_key, 32);
	return true;
}

static void test_vectors(void)
{
	static struct wire_crypto soft;
	uint8_t other[32];

	CHECK_EQ(N(v_sealed), 2);
	memcpy(other, v_sealed_key, 32);
	other[31] ^= 1u;
	for (unsigned i = 0; i < N(v_sealed); i++) {
		const struct v_seal *v = &v_sealed[i];
		struct s03_load ld;

		fe_init(&g_e, FE_B_MAX);
		memcpy(g_fe_bp1, v->header, sizeof v->header);
		memcpy(g_fe_bp1 + S03_SECTOR, v->region, sizeof v->region);
		toy_init(&g_t, &g_s);
		g_s.key = real_key;
		g_s.decrypt = wire_crypto_ops.aes256_cbc_decrypt;
		g_s.done = NULL;
		g_s.ctx = &soft;
		g_real_key = v_sealed_key;
		ld = load(&g_s);
		CHECK_EQ(ld.result, S03_LOAD_OK);
		CHECK_EQ(ld.opened, S03_ONE_CHAIN);
		CHECK_EQ(ld.length, sizeof v->plain);
		CHECK(memcmp(g_staging, v->plain, sizeof v->plain) == 0);
		g_real_key = other;
		ld = load(&g_s);
		CHECK(ld.result == S03_LOAD_CRC && ld.length == 0u);
	}
}

/* --- the stand-in --- */

/* g_img's n bytes stored in BP1. */
static void store(uint32_t n, uint32_t format, bool restart)
{
	toy_init(&g_t, &g_s);
	fe_init(&g_e, FE_B_MAX);
	fe_install(&g_e, S03_PART_BP1, g_img, n, format, 1, 1, 0xA5, 0);
	toy_seal(&g_t, format, restart, g_fe_bp1 + S03_SECTOR, s03_sectors(n) * S03_SECTOR);
}

static bool opens(uint32_t n, enum s03_opened how)
{
	static const uint8_t zero[16];
	const struct s03_load ld = load(&g_s);

	CHECK(memcmp(g_s.first, zero, sizeof zero) == 0);	/* wiped either way */
	CHECK_EQ(g_t.dones, 1);
	return ld.result == S03_LOAD_OK && ld.opened == how && ld.length == n &&
	       memcmp(g_staging, g_img, n) == 0;
}

static bool refused(void)
{
	const struct s03_load ld = load(&g_s);

	return ld.result == S03_LOAD_CRC && ld.opened == S03_NOT_SEALED && ld.length == 0u;
}

static void test_images(void)
{
	static const uint32_t sizes[] = {
		600u, 1024u, 0xFE00u, 0x10000u, 0x10004u, 0x10200u, 742764u, 5u * 0x10000u + 8u,
	};
	static const uint32_t bufs[] = { 16u, 1040u, 4096u };

	for (unsigned i = 0; i < N(sizes); i++)
		for (uint32_t format = 2; format <= 3u; format++)
			for (unsigned r = 0; r < 2u; r++) {
				const uint32_t n = sizes[i];
				const bool one = n <= S03_SEALED_PIECE;
				/* the last header lies over a piece's start, where
				 * the search does not see it in the second reading */
				const bool hidden = format == 3u && r != 0u && !one &&
						    (n & 0xFFFFu) < 48u;

				toy_stream(g_img, n, 100u + 4u * i, n + r);
				CHECK_EQ(s05_check_image(g_img, n), S05_ACCEPT);
				store(n, format, r != 0u);
				g_s.buf_len = bufs[i % N(bufs)];
				CHECK(hidden ? refused() :
				      opens(n, r != 0u && !one ? S03_CHAIN_RESTARTED :
								 S03_ONE_CHAIN));
				CHECK_EQ(image_reads(), 1);	/* never read again */
			}
}

/* What stands where a third header may: each is tried, and the CRC takes
 * the right one, 16 at most. */
static void test_decoys(void)
{
	const uint32_t n = 80000u, second = 2000u;

	for (unsigned decoys = 1; decoys <= S03_SEALED_TRIES; decoys++)
		for (unsigned r = 0; r < 2u; r++) {
			toy_stream(g_img, n, second, decoys);
			for (unsigned k = 0; k < decoys; k++)
				toy_header(g_img + 40u + 20u * k, 0x8004u, k, 0u, 7u);
			store(n, 3u, r != 0u);
			CHECK(decoys < S03_SEALED_TRIES ?
			      opens(n, r != 0u ? S03_CHAIN_RESTARTED : S03_ONE_CHAIN) :
			      refused());
		}
	/* headers that lead nowhere, and one with another boot code */
	toy_stream(g_img, n, second, 99u);
	toy_header(g_img + 40, 0x0004u, 0u, 24u, 0u);
	toy_header(g_img + 80, 0x0004u, 0u, 0xFFFFFFF0u, 0u);
	toy_header(g_img + 120, 0x8001u, 0u, 0u, 0u);
	store(n, 3u, false);
	CHECK(opens(n, S03_ONE_CHAIN));
	CHECK_EQ(g_s.tried, 1);
	/* a third block that fills: it has no payload to step over */
	toy_stream(g_img, n, second, 5u);
	toy_header(g_img + 32 + second, 0x0104u, 0x84000000u, 0x1000u, 0u);
	toy_header(g_img + 48 + second, 0x0004u, 0x84000000u, n - 80u - second, 0u);
	store(n, 3u, false);
	CHECK(opens(n, S03_ONE_CHAIN));
	/* a second block with no payload, and no third header at all */
	toy_stream(g_img, n, 0u, 6u);
	store(n, 3u, false);
	CHECK(opens(n, S03_ONE_CHAIN));
}

static void test_refused(void)
{
	const uint32_t n = 70000u;
	struct s03_load ld;

	for (uint32_t format = 2; format <= 3u; format++) {
		/* nothing to open it with, or no key: none of it is read */
		toy_stream(g_img, n, 400u, 1u);
		store(n, format, false);
		ld = load(NULL);
		CHECK(ld.result == S03_LOAD_ENCRYPTED && image_reads() == 0u && ld.length == 0u);
		g_t.has_key = false;
		ld = load(&g_s);
		CHECK(ld.result == S03_LOAD_ENCRYPTED && image_reads() == 0u);
		CHECK(g_t.keys == 1u && g_t.decrypts == 0u && ld.opened == S03_NOT_SEALED);
		/* another unit's key */
		g_t.has_key = true;
		g_t.key[5] ^= 0x10u;
		CHECK(refused());
		/* a byte of the plain part, of the ciphertext, of the header's CRC */
		store(n, format, false);
		g_fe_bp1[S03_SECTOR + 5000u + 4u] ^= 1u;
		CHECK(refused());
		store(n, format, false);
		g_fe_bp1[S03_SECTOR + 64u] ^= 1u;
		CHECK(refused());
		store(n, format, false);
		g_fe_bp1[8] ^= 1u;
		CHECK(refused());
		/* an image that starts another way */
		toy_header(g_img, 0x5006u, 0x11A00000u, 0u, n - 16u);
		store(n, format, false);
		CHECK(refused());
	}
	toy_stream(g_img, n, 400u, 1u);
	toy_header(g_img + 16, 0x0104u, 0x08002000u, 400u, 0u);
	store(n, 3u, false);
	CHECK(refused());
	/* too short for what the rule needs */
	for (uint32_t k = 1; k < 48u; k += 5u) {
		store(k, 2u, false);
		ld = load(&g_s);
		CHECK(k >= 16u || ld.result == S03_LOAD_CRC);
		store(k, 3u, false);
		CHECK(refused());
	}
	CHECK(!s03_sealed_can(&g_s, 0u) && !s03_sealed_can(&g_s, 1u) && s03_sealed_can(&g_s, 2u) &&
	      s03_sealed_can(&g_s, 3u) && !s03_sealed_can(&g_s, 4u));
	CHECK(!s03_sealed_decrypt(&g_s, 1u, g_staging, S03_SECTOR, 100u));
	CHECK(!s03_sealed_decrypt(&g_s, 3u, g_staging, S03_SECTOR, S03_SECTOR + 1u));
	/* a plain image never asks for the key */
	toy_stream(g_img, n, 400u, 1u);
	toy_init(&g_t, &g_s);
	fe_init(&g_e, FE_B_MAX);
	fe_install(&g_e, S03_PART_BP1, g_img, n, 3, 1, 0, 0, 0);
	ld = load(&g_s);
	CHECK(ld.result == S03_LOAD_OK && ld.opened == S03_NOT_SEALED && g_t.keys == 0u);
}

/* The longest image, straight through the reader. */
static void test_longest(void)
{
	static uint8_t want[S03_OS_MAX];

	for (uint32_t format = 2; format <= 3u; format++) {
		toy_init(&g_t, &g_s);
		toy_stream(want, S03_OS_MAX, 1000u, format);
		memcpy(g_staging, want, S03_OS_MAX);
		toy_seal(&g_t, format, true, g_staging, S03_OS_MAX);
		CHECK(s03_sealed_decrypt(&g_s, format, g_staging, S03_OS_MAX, S03_OS_MAX));
		CHECK(s03_sealed_next(&g_s, g_staging) && g_s.way == S03_ONE_CHAIN);
		CHECK(memcmp(g_staging, want, S03_OS_MAX) != 0);
		CHECK(s03_sealed_next(&g_s, g_staging) && g_s.way == S03_CHAIN_RESTARTED);
		CHECK(memcmp(g_staging, want, S03_OS_MAX) == 0);
		/* format 2 has one way to fill it in; of format 3 the last
		 * header leads to the end too, and is tried */
		CHECK(s03_sealed_next(&g_s, g_staging) == (format == 3u));
	}
}

int main(void)
{
	test_vectors();
	test_images();
	test_decoys();
	test_refused();
	test_longest();
	return finish("test_s03_sealed");
}
