/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Recovery's protocol and writer (src/front/recovery/proto.c, src/front/slots/)
 * as a computer drives them, over a SPI flash in memory. The input chooses the
 * running slot and what the other one holds, then is a list of steps: bytes
 * on the port as sent, a request with its CRC-32 right, an image sent whole
 * and written, an action, the host leaving, a key that stops a countdown,
 * flash operations that fail.
 *
 * Besides memory errors it checks, after every pass of recovery's loop, that
 * only the selector, the records and the slots are written, and that the unit
 * still starts: the first stage reaches a good slot, or recovery holds the
 * power-off. A request with the force flag, whose point is to lift that, ends
 * the second check.
 */
#include <stdbool.h>

#include "fuzz.h"

#include "front/front.h"
#include "front/handoff.h"
#include "front/recovery/proto.h"
#include "front/slots/slots.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_STEPS 40
#define FLASH_SIZE 0x100000u
#define SECTORS (FLASH_SIZE / FR_SECTOR)
#define WRITE_PASSES 400u	/* a small image's whole write, its countdown too */

/* ---- the flash: an erase gives FF, a program clears bits ---- */

static uint8_t flash[FLASH_SIZE];
static bool dirty[SECTORS];
static unsigned fail_in;	/* the operation that fails, 0: none */
static bool fail_reads;		/* reads count, too */

static bool fails(bool read)
{
	return fail_in != 0u && (!read || fail_reads) && --fail_in == 0u;
}

static int f_read(void *c, uint32_t off, uint8_t *buf, uint32_t len)
{
	(void)c;
	FZ_CHECK(off <= FLASH_SIZE && len <= FLASH_SIZE - off, "a read is inside the flash");
	if (fails(true))
		return FR_FLASH_IO;
	memcpy(buf, flash + off, len);
	return FR_FLASH_OK;
}

static int f_erase(void *c, uint32_t off)
{
	(void)c;
	FZ_CHECK(off % FR_SECTOR == 0u && off >= FR_SELECTOR_OFF && off < FLASH_SIZE,
		 "an erase is of the selector, a record or a slot");
	if (fails(false))
		return FR_FLASH_IO;
	memset(flash + off, 0xFF, FR_SECTOR);
	dirty[off / FR_SECTOR] = true;
	return FR_FLASH_OK;
}

static int f_program(void *c, uint32_t off, const uint8_t *buf, uint32_t len)
{
	(void)c;
	FZ_CHECK(off >= FR_SELECTOR_OFF && off < FLASH_SIZE && len != 0u &&
		 off / FR_PAGE == (off + len - 1u) / FR_PAGE, "a program is inside one page");
	if (fails(false))
		return FR_FLASH_IO;
	for (uint32_t i = 0; i < len; i++)
		flash[off + i] &= buf[i];
	dirty[off / FR_SECTOR] = true;
	return FR_FLASH_OK;
}

static const struct fr_flash fl = { f_read, f_erase, f_program, NULL };

/* ---- a slot image, as the image tools make one ---- */

#define FRONT_ENTRY 0x08002000u
#define FRONT_INIT  0x11A04000u
#define MAIN_ADDR   0x08031000u
#define IMAGES 4u
#define IMAGE_MAX 2048u

static uint8_t image[IMAGES][IMAGE_MAX];
static size_t image_n[IMAGES];

static size_t block(uint8_t *o, uint16_t flags, uint32_t target, const uint8_t *p, uint32_t n,
		    uint32_t arg)
{
	uint8_t x = 0;

	fz_put32(o, 0xAD000000u | flags | 4u);
	fz_put32(o + 4, target);
	fz_put32(o + 8, n);
	fz_put32(o + 12, arg);
	for (unsigned i = 0; i < 16u; i++)
		x ^= o[i];
	o[2] = x;
	if (p != NULL)
		memcpy(o + 16, p, n);
	return 16u + (p != NULL ? n : 0u);
}

/* fseed varies the front's bytes, mseed the main part's and the version. */
static size_t make_image(uint8_t *img, uint8_t fseed, uint8_t mseed)
{
	uint8_t init[32], entry[64], main_part[512], ad[8], desc[FR_DESC_MAX] = { 0 };
	const uint32_t dsize = FR_DESC_HEAD + 8u + 4u;
	struct fr_sha256 s;
	size_t n = 16;

	for (unsigned i = 0; i < sizeof main_part; i++) {
		init[i % sizeof init] = (uint8_t)(fseed + i);
		entry[i % sizeof entry] = (uint8_t)(fseed * 3u + i);
		main_part[i] = (uint8_t)(mseed * 5u + i);
	}
	fz_put32(desc + FR_DESC_O_MAGIC, FR_DESC_MAGIC);
	fz_put16(desc + FR_DESC_O_VERSION, FR_DESC_VERSION);
	fz_put16(desc + FR_DESC_O_SIZE, dsize);
	fz_put32(desc + FR_DESC_O_MAIN_ENTRY, MAIN_ADDR);
	fz_put32(desc + FR_DESC_O_NREGIONS, 1);
	fz_put32(desc + FR_DESC_O_MAIN_CRC, fr_crc32(0, main_part, sizeof main_part));
	fz_put32(desc + FR_DESC_O_FRONT_CRC,
		 fr_crc32(fr_crc32(0, init, sizeof init), entry, sizeof entry));
	fz_put16(desc + FR_DESC_O_BL_VERSION, mseed);
	fr_sha256_init(&s);
	fz_put32(ad, FRONT_INIT);
	fz_put32(ad + 4, sizeof init);
	fr_sha256_add(&s, ad, 8);
	fr_sha256_add(&s, init, sizeof init);
	fz_put32(ad, FRONT_ENTRY);
	fz_put32(ad + 4, sizeof entry);
	fr_sha256_add(&s, ad, 8);
	fr_sha256_add(&s, entry, sizeof entry);
	fr_sha256_end(&s, desc + FR_DESC_O_FRONT_PIN);
	fz_put32(desc + FR_DESC_O_REGIONS, MAIN_ADDR);
	fz_put32(desc + FR_DESC_O_REGIONS + 4, sizeof main_part);
	fz_put32(desc + dsize - 4u, fr_crc32(0, desc, dsize - 4u));

	n += block(img + n, 0, FRONT_INIT, init, sizeof init, 0);
	n += block(img + n, 0x0800u, FRONT_INIT, NULL, 0, 0);
	n += block(img + n, 0, FRONT_ENTRY, entry, sizeof entry, 0);
	n += block(img + n, 0, FR_DESC_ADDR, desc, dsize, 0);
	n += block(img + n, 0, MAIN_ADDR, main_part, sizeof main_part, 0);
	n += block(img + n, 0x8000u, FRONT_ENTRY, NULL, 0, 0);
	(void)block(img, 0x5000u, FRONT_ENTRY, NULL, 0, (uint32_t)(n - 16u));
	return n;
}

/* ---- the port ---- */

static uint8_t h2d[4096];
static size_t h2d_at, h2d_n, room;
static uint8_t last_type, last_seq;
static uint8_t answer[FR_PROTO_HEAD + 256u + 4u];
static size_t answer_n;
static uint8_t answer_status;

static size_t p_read(void *c, uint8_t *buf, size_t max)
{
	const size_t k = h2d_n - h2d_at < max ? h2d_n - h2d_at : max;

	(void)c;
	memcpy(buf, h2d + h2d_at, k);
	h2d_at += k;
	if (h2d_at == h2d_n)
		h2d_at = h2d_n = 0;
	return k;
}

/* The answers, whole frames one after another. */
static size_t p_write(void *c, const uint8_t *buf, size_t n)
{
	const size_t k = n < room ? n : room;

	(void)c;
	for (size_t i = 0; i < k; i++) {
		size_t want;

		FZ_CHECK(answer_n < sizeof answer, "an answer's length");
		answer[answer_n++] = buf[i];
		if (answer_n < FR_PROTO_HEAD)
			continue;
		want = FR_PROTO_HEAD + fz_get16(answer + 4) + 4u;
		FZ_CHECK(want <= sizeof answer, "an answer's length");
		if (answer_n < want)
			continue;
		FZ_CHECK(answer[0] == 'W' && answer[1] == 'R' && (answer[2] & FR_T_REPLY) != 0u &&
			 fr_crc32(0, answer + 2, want - 6u) == fz_get32(answer + want - 4u),
			 "an answer is a frame");
		answer_status = want > FR_PROTO_HEAD + 4u ? answer[FR_PROTO_HEAD] : 0u;
		if (answer[2] == (last_type | FR_T_REPLY) && answer[3] == last_seq)
			last_type = 0;
		answer_n = 0;
	}
	return k;
}

static bool p_idle(void *c)
{
	(void)c;
	return true;
}

static const struct fr_bytes port = { p_read, p_write, p_idle, NULL };

/* ---- recovery ---- */

static struct fr_rec_status st;
static struct fr_proto P;
static uint8_t staging[FR_SLOT_CAP];
static uint64_t now;
static bool forced;		/* the user has asked for what may not start */

static bool good(unsigned k)
{
	const uint8_t *r = flash + FR_RECORD_OFF(k);
	const uint32_t n = fz_get32(r + 4);

	return fz_get32(r + 8) == FR_TAG && n != 0u && n <= FR_SLOT_CAP &&
	       fr_crc32(0, flash + FR_SLOT_BASE(k), n) == fz_get32(r);
}

/*
 * What the first stage does with the flash as it is (S-02.020 to S-02.026):
 * verified 01 starts the slot the selector names unchecked; else that slot
 * is checked, and one that is sure to fail gives way to the other.
 */
static bool starts(void)
{
	const unsigned named = flash[FR_SELECTOR_OFF] != 0u ? 1u : 0u;
	const uint8_t *r = flash + FR_RECORD_OFF(named);
	const uint32_t n = fz_get32(r + 4);

	if (good(named))
		return true;
	if (flash[FR_SELECTOR_OFF + 1u] == 1u)
		return false;
	return (fz_get32(r + 8) != FR_TAG || (n != 0u && n <= FR_SLOT_CAP)) && good(1u - named);
}

static void pass(void)
{
	fr_proto_poll(&P);
	now += 1000000u;
	fr_proto_clock(&P, now);
	FZ_CHECK(P.rx_n <= sizeof P.rx && P.tx_n <= sizeof P.tx && P.got <= P.len,
		 "what is received has its room");
	if (!forced && (starts() || fr_proto_hold(&P)) == false)
		FZ_CHECK(false, "the unit starts, or its power-off is held");
}

static void send(const uint8_t *p, size_t n)
{
	if (n > sizeof h2d - h2d_n)
		n = sizeof h2d - h2d_n;
	memcpy(h2d + h2d_n, p, n);
	h2d_n += n;
}

static uint8_t request(uint8_t type, const uint8_t *pl, size_t n)
{
	static uint8_t f[FR_PROTO_HEAD + FR_PROTO_MAX + 4u];
	static uint8_t seq;

	f[0] = 'W';
	f[1] = 'R';
	f[2] = type;
	f[3] = ++seq;
	fz_put16(f + 4, (uint32_t)n);
	if (n != 0u)
		memcpy(f + FR_PROTO_HEAD, pl, n);
	fz_put32(f + FR_PROTO_HEAD + n, fr_crc32(0, f + 2, (uint32_t)n + 4u));
	/* the force flag, in the requests that have one */
	if (((type == FR_T_BEGIN && n == 5u + FR_SHA256_LEN) || (type == FR_T_ACT && n == 2u) ||
	     (type == FR_T_RESTART && n == 1u)) && (pl[n - 1u] & FR_BEGIN_F_FORCE) != 0u)
		forced = true;
	last_type = type;
	last_seq = seq;
	answer_status = 0xFFu;
	send(f, FR_PROTO_HEAD + n + 4u);
	for (unsigned i = 0; i < 40u && last_type != 0u; i++)
		pass();
	return answer_status;
}

static void restarted(void)
{
	P.restart = false;
}

/* An image sent whole: BEGIN, its bytes, END, and its write for `passes`. */
static void write_image(struct fz *f)
{
	const uint8_t shape = fz_u8(f), flags = fz_u8(f);
	const unsigned k = shape % IMAGES;
	const uint8_t *img = image[k];
	const size_t n = image_n[k];
	const unsigned passes = (shape & 0x80u) != 0u ? fz_u8(f) : WRITE_PASSES;
	uint8_t pl[5u + FR_SHA256_LEN], d[4u + FR_PROTO_MAX_DATA];
	struct fr_sha256 s;
	uint8_t phase;

	fz_put32(pl, (uint32_t)n);
	fr_sha256_init(&s);
	fr_sha256_add(&s, img, (uint32_t)n);
	fr_sha256_end(&s, pl + 4);
	pl[4u + FR_SHA256_LEN] = flags;
	if (request(FR_T_BEGIN, pl, sizeof pl) != FR_WR_OK)
		return;
	for (size_t at = 0; at < n; at += FR_PROTO_MAX_DATA) {
		const size_t m = n - at < FR_PROTO_MAX_DATA ? n - at : FR_PROTO_MAX_DATA;

		fz_put32(d, (uint32_t)at);
		memcpy(d + 4, img + at, m);
		if (request(FR_T_DATA, d, 4u + m) != FR_WR_OK)
			return;
	}
	if (request(FR_T_END, NULL, 0) != FR_WR_OK)
		return;
	for (unsigned i = 0; i < passes; i++) {
		phase = P.phase;
		pass();
		if (phase != FR_PH_WRITING || P.phase != FR_PH_DONE)
			continue;
		FZ_CHECK(P.result == FR_WR_OK && P.w.target < 2u &&
			 memcmp(flash + FR_SLOT_BASE(P.w.target), img, n) == 0,
			 "a write done has put the image in its slot");
		break;
	}
}

static void step(struct fz *f)
{
	uint8_t pl[2], b;
	const uint8_t *p;
	size_t n;

	switch (fz_u8(f) % 12u) {
	case 0:			/* bytes as sent */
		p = fz_take(f, fz_u16(f) % 600u, &n);
		forced = true;		/* they may hold any request */
		send(p, n);
		break;
	case 1:
		b = fz_u8(f);
		p = fz_take(f, fz_u8(f), &n);
		(void)request(b % 10u, p, n);
		break;
	case 2:
	case 3:
	case 4:
		write_image(f);
		break;
	case 5:
	case 6:			/* an action on a slot's image */
		pl[0] = fz_u8(f) % 6u;
		pl[1] = fz_u8(f) & FR_BEGIN_F_FORCE;
		if (request(FR_T_ACT, pl, 2) == FR_WR_OK)
			for (n = fz_u8(f); n != 0u; n--)
				pass();
		break;
	case 7:
		for (n = fz_u8(f); n != 0u; n--)
			pass();
		break;
	case 8:
		if ((fz_u8(f) & 1u) != 0u)
			fr_proto_drop(&P);
		else
			fr_proto_cancel(&P);
		break;
	case 9:
		b = fz_u8(f);
		fail_reads = (b & 1u) != 0u;
		fail_in = 1u + (b >> 1);
		break;
	case 10:		/* a confirmed action on the unit goes as with force */
		forced = true;
		(void)fr_proto_local(&P, fz_u8(f) % 6u);
		break;
	default:
		b = fz_u8(f);
		room = (b & 1u) != 0u ? 1u + b : sizeof answer;
		fr_proto_tick(&P);
		break;
	}
	pass();
	if (P.restart)
		restarted();
}

static void put_slot(unsigned k, const uint8_t *img, size_t n, bool tried)
{
	uint8_t *r = flash + FR_RECORD_OFF(k);
	const uint32_t crc = fr_crc32(0, img, (uint32_t)n);

	memcpy(flash + FR_SLOT_BASE(k), img, n);
	fz_put32(r, tried ? ~crc : crc);
	fz_put32(r + 4, (uint32_t)n);
	fz_put32(r + 8, FR_TAG);
	dirty[FR_SLOT_BASE(k) / FR_SECTOR] = dirty[FR_RECORD_OFF(k) / FR_SECTOR] = true;
}

/* The running slot good and selected, the other one as the input says. */
static void unit(uint8_t shape)
{
	const unsigned r = shape & 1u, o = 1u - r;

	for (uint32_t i = 0; i < SECTORS; i++)
		if (dirty[i]) {
			memset(flash + (size_t)i * FR_SECTOR, 0xFF, FR_SECTOR);
			dirty[i] = false;
		}
	put_slot(r, image[0], image_n[0], false);
	switch (shape >> 1 & 7u) {
	case 0:
		break;
	case 1:
	case 2:
		put_slot(o, image[1], image_n[1], false);
		break;
	case 3:
		put_slot(o, image[2], image_n[2], false);	/* another front */
		break;
	case 4:
	case 5:
		put_slot(o, image[1], image_n[1], true);
		/* its log: pending, or marked by a trial start */
		flash[FR_SLOT_BASE(o) + FR_SLOT_CAP - FR_SECTOR] =
			(shape & 0x10u) != 0u ? FR_LOG0_MARKED : FR_LOG0_PENDING;
		dirty[(FR_SLOT_BASE(o) + FR_SLOT_CAP) / FR_SECTOR - 1u] = true;
		break;
	case 6:
		put_slot(o, image[1], image_n[1], false);
		flash[FR_SLOT_BASE(o) + 100u] ^= 1u;
		break;
	default:
		put_slot(o, image[3], image_n[3], false);	/* no image at all */
		break;
	}
	flash[FR_SELECTOR_OFF] = (uint8_t)r;
	flash[FR_SELECTOR_OFF + 1u] = 1;
	dirty[FR_SELECTOR_OFF / FR_SECTOR] = true;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fz f = { data, size };
	const uint8_t shape = fz_u8(&f);

	if (image_n[0] == 0u) {
		memset(flash, 0xFF, sizeof flash);
		image_n[0] = make_image(image[0], 1, 1);
		image_n[1] = make_image(image[1], 1, 9);
		image_n[2] = make_image(image[2], 2, 7);
		image_n[3] = 600;
		memset(image[3], 0x5A, image_n[3]);
	}
	fail_in = 0;
	unit(shape);
	h2d_at = h2d_n = answer_n = 0;
	room = sizeof answer;
	now = 1000;
	forced = false;
	memset(&st, 0, sizeof st);
	st.why = (shape & 0x20u) != 0u ? FR_WHY_CHECK : FR_WHY_KEYS;
	st.running.established = (shape & 0xC0u) != 0xC0u;
	st.running.slot = (uint8_t)(shape & 1u);
	fr_rec_survey(&st, &fl);
	st.own_desc = st.slot[shape & 1u].has_desc;
	st.desc = st.slot[shape & 1u].desc;
	fr_proto_init(&P, &port, &st, &fl, staging);
	fr_proto_clock(&P, now);
	FZ_CHECK(starts(), "the unit starts before recovery does anything");

	for (int k = 0; k < MAX_STEPS && f.n != 0; k++)
		step(&f);
	return 0;
}
