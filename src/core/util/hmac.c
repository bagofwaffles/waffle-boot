/* SPDX-License-Identifier: GPL-2.0-or-later */
/* HMAC-SHA256 (waffle/util/hmac.h). */
#include "waffle/util/hmac.h"

#include "bearssl_hash.h"

#include "waffle/util/bytes.h"

#define BLOCK 64u

bool wb_equal_ct(const uint8_t *a, const uint8_t *b, size_t n)
{
	uint8_t d = 0u;

	for (size_t i = 0; i < n; i++)
		d |= (uint8_t)(a[i] ^ b[i]);
	return d == 0u;
}

void wb_hmac_sha256(const uint8_t *key, size_t kn, const uint8_t *msg, size_t mn,
		    uint8_t out[WB_HMAC_LEN])
{
	br_sha256_context c;
	uint8_t k[BLOCK], pad[BLOCK], inner[WB_HMAC_LEN];

	for (size_t i = 0; i < BLOCK; i++)
		k[i] = 0u;
	if (kn > BLOCK) {
		br_sha256_init(&c);
		br_sha256_update(&c, key, kn);
		br_sha256_out(&c, k);
	} else {
		for (size_t i = 0; i < kn; i++)
			k[i] = key[i];
	}
	for (size_t i = 0; i < BLOCK; i++)
		pad[i] = (uint8_t)(k[i] ^ 0x36u);
	br_sha256_init(&c);
	br_sha256_update(&c, pad, BLOCK);
	br_sha256_update(&c, msg, mn);
	br_sha256_out(&c, inner);
	for (size_t i = 0; i < BLOCK; i++)
		pad[i] = (uint8_t)(k[i] ^ 0x5Cu);
	br_sha256_init(&c);
	br_sha256_update(&c, pad, BLOCK);
	br_sha256_update(&c, inner, WB_HMAC_LEN);
	br_sha256_out(&c, out);
	wb_wipe(k, sizeof k);
	wb_wipe(pad, sizeof pad);
	wb_wipe(inner, sizeof inner);
	wb_wipe(&c, sizeof c);
}
