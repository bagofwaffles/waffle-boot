/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * HMAC-SHA256 (waffle/util/hmac.h) against RFC 4231's test cases 1 to 4, 6
 * and 7, and the host link's answer form (S-10c.139).
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "waffle/util/bytes.h"
#include "waffle/util/hmac.h"
#include "s14_check.h"

static bool unhex(const char *s, uint8_t *out, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		unsigned v = 0;

		for (unsigned k = 0; k < 2u; k++) {
			const char c = s[2u * i + k];

			v <<= 4;
			if (c >= '0' && c <= '9')
				v |= (unsigned)(c - '0');
			else if (c >= 'a' && c <= 'f')
				v |= (unsigned)(c - 'a' + 10);
			else
				return false;
		}
		out[i] = (uint8_t)v;
	}
	return s[2u * n] == '\0';
}

static void check_mac(const char *name, const uint8_t *key, size_t kn, const uint8_t *msg,
		      size_t mn, const char *want_hex)
{
	uint8_t want[WB_HMAC_LEN], got[WB_HMAC_LEN];

	CHECK(unhex(want_hex, want, sizeof want), "%s: expected value", name);
	wb_hmac_sha256(key, kn, msg, mn, got);
	CHECK(memcmp(got, want, sizeof got) == 0, "%s", name);
}

static void test_rfc4231(void)
{
	uint8_t k[131], d[50];
	static const char t6[] = "Test Using Larger Than Block-Size Key - Hash Key First";
	static const char t7[] = "This is a test using a larger than block-size key and a larger "
				 "than block-size data. The key needs to be hashed before being "
				 "used by the HMAC algorithm.";

	memset(k, 0x0b, 20);
	check_mac("RFC 4231 case 1", k, 20, (const uint8_t *)"Hi There", 8,
		  "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
	check_mac("RFC 4231 case 2", (const uint8_t *)"Jefe", 4,
		  (const uint8_t *)"what do ya want for nothing?", 28,
		  "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
	memset(k, 0xaa, 20);
	memset(d, 0xdd, sizeof d);
	check_mac("RFC 4231 case 3", k, 20, d, sizeof d,
		  "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe");
	for (unsigned i = 0; i < 25u; i++)
		k[i] = (uint8_t)(i + 1u);
	memset(d, 0xcd, sizeof d);
	check_mac("RFC 4231 case 4", k, 25, d, sizeof d,
		  "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b");
	memset(k, 0xaa, sizeof k);
	check_mac("RFC 4231 case 6", k, sizeof k, (const uint8_t *)t6, sizeof t6 - 1u,
		  "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
	check_mac("RFC 4231 case 7", k, sizeof k, (const uint8_t *)t7, sizeof t7 - 1u,
		  "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2");
}

/* S-10c.139: the answer is over "WBHL-KEY1" and the challenge, keyed by the
 * key's bytes as stored */
static void test_answer_form(void)
{
	uint8_t m[9 + 16];

	memcpy(m, "WBHL-KEY1", 9);
	for (unsigned i = 0; i < 16u; i++)
		m[9u + i] = (uint8_t)i;
	check_mac("S-10c.139 answer", (const uint8_t *)"bench-key-1", 11, m, sizeof m,
		  "cd68a1fc4b4053b230eff8ef67496e68c496892ec3a43903f1de902b89f63cef");
}

static void test_helpers(void)
{
	uint8_t a[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, b[8];

	memcpy(b, a, sizeof b);
	CHECK(wb_equal_ct(a, b, sizeof a), "equal");
	b[7] ^= 0x80u;
	CHECK(!wb_equal_ct(a, b, sizeof a), "last byte differs");
	b[7] = a[7];
	b[0] ^= 1u;
	CHECK(!wb_equal_ct(a, b, sizeof a), "first byte differs");
	CHECK(wb_equal_ct(a, b, 0), "nothing to compare");
	wb_wipe(a, sizeof a);
	for (unsigned i = 0; i < sizeof a; i++)
		CHECK(a[i] == 0u, "wiped byte %u", i);
}

int main(void)
{
	test_rfc4231();
	test_answer_form();
	test_helpers();
	return check_done("test_hmac");
}
