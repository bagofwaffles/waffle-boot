/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The package reader (src/core/install/package.c, crypto.c, zip.c,
 * staging.c): checks 1 to 18 on an untrusted package, the staging area in
 * memory. The input is
 *     a byte of switches (below), and a byte of the unit's
 *     32 bytes, the unit's K0 and K1, when the unit can read them
 *     the package, or the zip alone
 * A fuzzer does not find a CRC or a digest, so the package's length, SHA-256
 * and CRC-16 fields are made right where the switches say so. P-224 has a
 * fuzzer of its own (fuzz_p224) and is stood in for here.
 *
 * Besides memory errors it checks that a check in place leaves the bytes
 * around the zip alone, that a refused package stages nothing more, that
 * only canonical paths are staged, one file at a time and no more than the
 * volume's room, and that an accepted one's components are whole and within
 * their limits.
 */
#include <stdbool.h>

#include "fuzz.h"
#include "memfs.h"

#include "waffle/boot/device.h"
#include "waffle/install/crypto.h"
#include "waffle/install/package.h"
#include "waffle/install/staging.h"
#include "waffle/install/zip.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_PKG 65536u
#define FREE_BYTES (0x400000u + 0x100000u)	/* S-11.033's reserve, and 1 MiB */

enum {
	SW_FILE = 0x01,		/* with its preamble */
	SW_ZIP = 0x02,		/* the input is the zip alone */
	SW_IN_PLACE = 0x04,	/* the zip recovered in the package's bytes */
	SW_LENGTH = 0x08, SW_HASH = 0x10, SW_CRC = 0x20,	/* fields made right */
	SW_OPTION = 0x40, SW_COMMAND = 0x80,
};
enum {
	UN_OP1F = 0x01, UN_KEYS = 0x02, UN_Q0 = 0x04, UN_SIG = 0x08, UN_NAME = 0x10,
	UN_NO_RESET = 0x20, UN_NO_SPACE = 0x40, UN_FULL = 0x80,
};

static uint8_t pkg[MAX_PKG], before[MAX_PKG], ram[MAX_PKG];
static size_t pkg_len;

static struct {
	uint8_t unit, keys[32];
	bool open;
	unsigned resets;
	uint64_t written, file;		/* bytes staged, and in the open file */
	char path[S11_PATH_MAX];
	uint64_t image[S11_COMPONENTS];	/* a component's bytes as staged last */
} S;

/* ---- the unit ---- */

static bool u_q0(void *c, uint8_t q[56])
{
	(void)c;
	memset(q, 0x11, 56);
	return (S.unit & UN_Q0) != 0u;
}

static bool u_key(void *c, uint8_t k[32])
{
	(void)c;
	memcpy(k, S.keys, 32);
	return (S.unit & UN_KEYS) != 0u;
}

static const struct s11_unit_ops unit = { u_q0, u_key, u_key };

static bool verify(void *c, const uint8_t q[56], const uint8_t digest[32], const uint8_t r[28],
		   const uint8_t s[28])
{
	(void)c;
	(void)q;
	(void)digest;
	(void)r;
	(void)s;
	return (S.unit & UN_SIG) != 0u;
}

/* ---- the package's bytes ---- */

static bool rw_read(void *c, uint32_t off, uint8_t *buf, size_t n)
{
	(void)c;
	if (off > pkg_len || n > pkg_len - off)
		return false;
	memcpy(buf, pkg + off, n);
	return true;
}

static bool rw_write(void *c, uint32_t off, const uint8_t *buf, size_t n)
{
	(void)c;
	FZ_CHECK(off <= pkg_len && n <= pkg_len - off, "a write in place is in the package");
	memcpy(pkg + off, buf, n);
	return true;
}

/* ---- the staging area, in place of fs/yaffs.c ---- */

bool wire_yaffs_free_space(struct wire_yaffs *y, uint64_t *bytes)
{
	(void)y;
	*bytes = FREE_BYTES;
	return (S.unit & UN_NO_SPACE) == 0u;
}

static void path_ok(const char *path)
{
	char whole[S11_PATH_MAX + 1u] = "/";

	FZ_CHECK(strlen(path) < S11_PATH_MAX && strchr(path, '\\') == NULL, "a path that fits");
	strcpy(whole + 1, path);
	mf_path_ok(whole);
	FZ_CHECK(S.resets == 1u, "nothing is staged before the area is empty");
	FZ_CHECK(!S.open, "one file at a time");
}

bool wire_yaffs_staging_reset(struct wire_yaffs *y)
{
	(void)y;
	S.resets++;
	return (S.unit & UN_NO_RESET) == 0u;
}

bool wire_yaffs_staging_mkdir(struct wire_yaffs *y, const char *path)
{
	(void)y;
	path_ok(path);
	return true;
}

bool wire_yaffs_staging_open(struct wire_yaffs *y, const char *path)
{
	(void)y;
	path_ok(path);
	strcpy(S.path, path);
	S.open = true;
	S.file = 0;
	return true;
}

bool wire_yaffs_staging_write(struct wire_yaffs *y, const uint8_t *p, size_t n)
{
	(void)y;
	FZ_CHECK(S.open && n != 0u && p != NULL, "a write has its file open");
	S.file += n;
	S.written += n;
	FZ_CHECK(S.written <= FREE_BYTES, "no more is staged than there is room for");
	return (S.unit & UN_FULL) == 0u || S.written < 3000u;
}

bool wire_yaffs_staging_close(struct wire_yaffs *y)
{
	(void)y;
	FZ_CHECK(S.open, "a close has its file open");
	S.open = false;
	for (unsigned c = 0; c < S11_COMPONENTS; c++)
		if (strcmp(S.path, s11_components[c].image) == 0)
			S.image[c] = S.file;
	return true;
}

/* ---- the input ---- */

/* The fields a mutation breaks, right again: the payload's length and
 * digest in a manifest that has them, then the CRC-16 over all after the
 * header. */
static void mend(uint8_t sw)
{
	const size_t o = (sw & SW_FILE) != 0u ? S11_PREAMBLE_LEN : 0u;
	const size_t m = o + S11_HEADER_LEN, payload = m + S11_MANIFEST_LEN;

	if (pkg_len < payload)
		return;
	if ((sw & SW_LENGTH) != 0u)
		fz_put32(pkg + m + 0x98u, (uint32_t)(pkg_len - payload));
	if ((sw & SW_HASH) != 0u) {
		struct wire_crypto c;

		wire_crypto_ops.sha256_init(&c);
		wire_crypto_ops.sha256_update(&c, pkg + payload, pkg_len - payload);
		wire_crypto_ops.sha256_final(&c, pkg + m + 0x9Cu);
	}
	if ((sw & SW_CRC) != 0u) {
		const uint16_t crc = wire_crypto_ops.crc16(NULL, 0, pkg + m, pkg_len - m);

		pkg[o + 9u] = (uint8_t)(crc >> 8);
		pkg[o + 10u] = (uint8_t)crc;
	}
}

static void check_zip(const struct wire_package *p, const uint8_t *zip, size_t len)
{
	static struct wire_zip z;
	struct s11_zip_ops ops;
	struct s11_staged_sizes staged;
	enum s11_reason r;

	wire_zip_init(&z, &ops, p, zip, len, NULL);
	r = s11_check_zip(&ops, &staged);
	wire_zip_close(&z);
	FZ_CHECK(!S.open && S.resets == 1u, "the staging area is closed");
	FZ_CHECK(s11_reason_name(r) != NULL, "a verdict");
	if (r != S11_REASON_NONE)
		return;
	for (unsigned c = 0; c < S11_COMPONENTS; c++)
		FZ_CHECK(staged.size[c] <= s11_components[c].limit && staged.size[c] == S.image[c],
			 "an accepted component is whole and within its limit");
}

static void check_package(uint8_t sw)
{
	struct wire_package p;
	struct s11_package_ops ops;
	struct s11_crypto_ops crypto = wire_crypto_ops;
	const struct wire_source src = { rw_read, NULL, rw_write };
	struct s11_check_out out;
	const struct s11_check_in in = {
		.form = (sw & SW_FILE) != 0u ? S11_FORM_FILE : S11_FORM_BODY,
		.size = (uint32_t)pkg_len, .option = (sw & SW_OPTION) != 0u,
		.file_name = (S.unit & UN_NAME) != 0u ? "force.tfw" : "op-xy.tfw",
		.fw_command = (sw & SW_COMMAND) != 0u,
		.dev = (S.unit & UN_OP1F) != 0u ? &wb_device_op1f : &wb_device_opxy,
	};
	enum s11_reason r;

	mend(sw);
	memcpy(before, pkg, pkg_len);
	wire_package_init(&p, &ops, &src, &unit, NULL, (sw & SW_IN_PLACE) != 0u ? NULL : ram,
			  sizeof ram);
	crypto.p224_verify = verify;
	ops.crypto = &crypto;
	memset(&out, 0, sizeof out);
	r = s11_check_package(&ops, &in, &out);
	FZ_CHECK(s11_reason_name(r) != NULL, "a verdict");
	FZ_CHECK(out.name_len <= S11_NAME_MAX, "the name's length");
	if ((sw & SW_IN_PLACE) == 0u || p.zip_len == 0u) {
		FZ_CHECK(memcmp(pkg, before, pkg_len) == 0, "the package is left as it was");
	} else {
		FZ_CHECK(p.zip_at <= pkg_len && p.zip_len <= pkg_len - p.zip_at &&
			 memcmp(pkg, before, p.zip_at) == 0 &&
			 memcmp(pkg + p.zip_at + p.zip_len, before + p.zip_at + p.zip_len,
				pkg_len - p.zip_at - p.zip_len) == 0,
			 "only the zip's bytes are replaced");
	}
	if (r != S11_REASON_NONE)
		return;
	FZ_CHECK(out.zip_len == p.zip_len && p.zip_len != 0u, "the zip recovered is whole");
	check_zip(&p, NULL, 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fz f = { data, size };
	const uint8_t sw = fz_u8(&f);
	const uint8_t *p;
	size_t n;

	memset(&S, 0, sizeof S);
	S.unit = fz_u8(&f);
	if ((S.unit & UN_KEYS) != 0u) {
		p = fz_take(&f, sizeof S.keys, &n);
		memcpy(S.keys, p, n);
	}
	p = fz_take(&f, sizeof pkg, &pkg_len);
	memcpy(pkg, p, pkg_len);
	if ((sw & SW_ZIP) != 0u) {
		uint8_t *zip = fz_exact(pkg, pkg_len);

		check_zip(NULL, zip, pkg_len);
		free(zip);
	} else {
		check_package(sw);
	}
	return 0;
}
