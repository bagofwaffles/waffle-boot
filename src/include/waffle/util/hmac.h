/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WAFFLE_UTIL_HMAC_H
#define WAFFLE_UTIL_HMAC_H

/*
 * HMAC-SHA256 (RFC 2104 with SHA-256) over BearSSL's SHA-256
 * (src/third_party/README.md), for the host link's trusted key
 * (S-10c.139), and the compare its answers need. wb_wipe() is
 * waffle/util/bytes.h's.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WB_HMAC_LEN 32u

/* out = HMAC-SHA256(key, msg). A key longer than 64 bytes is hashed first. */
void wb_hmac_sha256(const uint8_t *key, size_t kn, const uint8_t *msg, size_t mn,
		    uint8_t out[WB_HMAC_LEN]);
/* Whether a and b hold the same n bytes, in a time that does not depend on
 * where they differ. */
bool wb_equal_ct(const uint8_t *a, const uint8_t *b, size_t n);

#endif /* WAFFLE_UTIL_HMAC_H */
