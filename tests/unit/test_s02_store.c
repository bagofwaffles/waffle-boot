/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The settings sector (src/core/flash/settings.c) on the flash fake: its record's
 * bytes and stamp, what a reader accepts, the guards that decide whether
 * the running slot keeps settings at all, the save's page append and its
 * erase when the sector is full or not valid, the factory reset's clear,
 * the footprint (the running slot's settings sector and nothing else), and
 * a power cut or a torn operation at every point of a save and a clear.
 * Requirements: S-02.096 - S-02.099, S-02.105, S-02.114 - S-02.116, S-15.172.
 */
#include <string.h>

#include "support/check.h"
#include "s02_fake_flash.h"

#include "waffle/flash/settings.h"

static struct fake_flash g_f;
static struct s02_flash_ops g_ops;
static struct s02_env g_env;
static uint8_t g_before[S02_FLASH_SIZE];
static struct s02_store_slot g_run;

/* Slot s's record: tag and length, its CRC complemented for a trial mark;
 * the slot's bytes up to the length filled. */
static uint32_t slot_image(unsigned s, uint32_t len, uint32_t tag, bool trial)
{
	const uint32_t base = s02_slot_base(s), rec = s02_record_off(s);
	const uint32_t n = len < S02_SLOT_CAPACITY ? len : S02_SLOT_CAPACITY;
	uint32_t crc;

	memset(g_f.mem + base, 0xFF, S02_SLOT_CAPACITY);
	memset(g_f.mem + rec, 0xFF, S02_SECTOR_SIZE);
	ff_fill_image(g_f.mem + base, n, 7u + s);
	crc = ref_crc32(0, g_f.mem + base, n);
	ff_put32(g_f.mem + rec, trial ? ~crc : crc);
	ff_put32(g_f.mem + rec + 4u, len);
	ff_put32(g_f.mem + rec + 8u, tag);
	return trial ? ~crc : crc;
}

/* What a start found for slot s: the record as it reads, good unless told. */
static void running(unsigned s, bool good)
{
	g_run.established = true;
	g_run.slot = s;
	g_run.good = good;
	(void)s02_read_record(&g_env, s, &g_run.rec);
}

/* A unit running slot s, both slots holding images that leave their
 * settings sectors alone, something in every other area to see it
 * untouched, and both settings sectors erased. */
static void setup(unsigned s)
{
	ff_init(&g_f);
	g_env = ff_env(&g_f, &g_ops);
	ff_set_selector(&g_f, (uint8_t)s, 0x01u);
	(void)slot_image(0, 0x30000u, S02_RECORD_TAG, false);
	(void)slot_image(1, 0x40000u, S02_RECORD_TAG, false);
	ff_fill_image(g_f.mem + S02_META_OFF, S02_SECTOR_SIZE, 4u);
	for (unsigned k = 0; k < 2u; k++) {
		/* the start logs */
		ff_fill_image(g_f.mem + s02_store_off(k) + S02_STORE_SIZE, S02_SECTOR_SIZE, 5u + k);
	}
	running(s, true);
	ff_reset(&g_f);
}

static void snapshot(void)
{
	memcpy(g_before, g_f.mem, sizeof(g_before));
}

/* Everything outside slot s's settings sector is as snapshot() saw it. */
static bool outside_same(unsigned s)
{
	const uint32_t off = s02_store_off(s);

	return memcmp(g_before, g_f.mem, off) == 0 &&
	       memcmp(g_before + off + S02_STORE_SIZE, g_f.mem + off + S02_STORE_SIZE,
		      S02_FLASH_SIZE - off - S02_STORE_SIZE) == 0;
}

/* Every erase and program in the log lies inside slot s's settings sector. */
static bool only_store_written(unsigned s)
{
	const uint32_t off = s02_store_off(s);

	for (unsigned i = 0; i < g_f.nlog && i < FF_LOG_MAX; i++) {
		const struct ff_op *o = &g_f.log[i];

		if (o->kind != FF_READ &&
		    (o->off < off || o->off + o->len > off + S02_STORE_SIZE))
			return false;
	}
	return !g_f.bad_call;
}

/* Nothing in the log reads, erases or programs either settings sector. */
static bool sectors_untouched(void)
{
	for (unsigned i = 0; i < g_f.nlog && i < FF_LOG_MAX; i++) {
		const struct ff_op *o = &g_f.log[i];

		for (unsigned k = 0; k < 2u; k++) {
			const uint32_t off = s02_store_off(k);

			if (o->off < off + S02_STORE_SIZE && o->off + o->len > off)
				return false;
		}
	}
	return true;
}

static unsigned count(char kind)
{
	unsigned n = 0;

	for (unsigned i = 0; i < g_f.nlog && i < FF_LOG_MAX; i++)
		n += g_f.log[i].kind == kind;
	return n;
}

static struct s02_store st(bool dev, bool color, bool mtp, bool menu)
{
	const struct s02_store s = { dev, color, mtp, menu, true, 0u, { 0 }, false, 0u, 0u, 0u, 0u, false, 0u };

	return s;
}

static bool eq(const struct s02_store *a, const struct s02_store *b)
{
	return a->dev_mode == b->dev_mode && a->color == b->color &&
	       a->mtp_macos == b->mtp_macos && a->start_menu == b->start_menu &&
	       a->host_link == b->host_link && a->key_len == b->key_len &&
	       memcmp(a->key, b->key, a->key_len) == 0 &&
	       a->power_confirm == b->power_confirm && a->auto_off == b->auto_off &&
	       a->scheme == b->scheme && a->scheme2 == b->scheme2 && a->size == b->size &&
	       a->compact == b->compact && a->nav == b->nav;
}

/* No record: Large and Compact (S-02.118, S-02.119) */
static bool is_default(const struct s02_store *a)
{
	struct s02_store d = st(false, false, true, false);

	d.size = S02_STORE_SIZE_LARGE;
	d.compact = true;
	return eq(a, &d);
}

/* A record with the given fields, its CRC computed (crc_xor 0) or spoiled. */
static size_t build(uint8_t *b, uint32_t magic, uint16_t version, uint16_t len,
		    uint32_t stamp, const uint8_t *payload, uint32_t crc_xor)
{
	ff_put32(b, magic);
	b[4] = (uint8_t)version;
	b[5] = (uint8_t)(version >> 8);
	b[6] = (uint8_t)len;
	b[7] = (uint8_t)(len >> 8);
	ff_put32(b + 8, stamp);
	memcpy(b + 12, payload, len);
	ff_put32(b + 12u + len, ref_crc32(0, b, 12u + len) ^ crc_xor);
	return 16u + len;
}

static void test_place(void)
{
	CHECK(s02_store_off(0) == 0x86000u && s02_store_off(1) == 0xFE000u);
	CHECK(S02_STORE_SIZE == 0x1000u && S02_STORE_PAGES == 16u);
	CHECK(S02_STORE_SLOT_MAX == 0x76000u);
	CHECK(S02_STORE_PAYLOAD_MAX == 240u && S02_STORE_WRITTEN == 17u);
	/* inside each slot, just below its last sector, the start log */
	for (unsigned k = 0; k < 2u; k++)
		CHECK(s02_store_off(k) == s02_slot_base(k) + S02_STORE_SLOT_MAX &&
		      s02_store_off(k) + S02_STORE_SIZE ==
			      s02_slot_base(k) + S02_SLOT_CAPACITY - S02_SECTOR_SIZE);
}

static void test_encode(void)
{
	const struct s02_store all = st(true, true, true, true), none = st(false, false, false, false);
	uint8_t b[32], want[32];
	struct s02_store out;
	size_t n;

	n = s02_store_encode(&all, 0x12345678u, b, sizeof(b));
	CHECK(n == 17u);
	CHECK(b[0] == 0x57u && b[1] == 0x42u && b[2] == 0x53u && b[3] == 0x53u);
	CHECK(b[4] == 1u && b[5] == 0u && b[6] == 1u && b[7] == 0u);
	CHECK(b[8] == 0x78u && b[9] == 0x56u && b[10] == 0x34u && b[11] == 0x12u);
	CHECK(b[12] == 0x0Fu);
	(void)build(want, S02_STORE_MAGIC, 1u, 1u, 0x12345678u, (const uint8_t[]){ 0x0Fu }, 0u);
	CHECK(memcmp(b, want, 17u) == 0);
	CHECK(s02_store_decode(b, n, 0x12345678u, &out) && eq(&out, &all));
	n = s02_store_encode(&none, 0u, b, sizeof(b));
	CHECK(n == 17u && b[12] == 0x00u);
	CHECK(s02_store_decode(b, n, 0u, &out) && eq(&out, &none));
	/* each flag alone */
	for (unsigned bit = 0; bit < 4u; bit++) {
		const struct s02_store one = st(bit == 0u, bit == 1u, bit == 2u, bit == 3u);

		(void)s02_store_encode(&one, 5u, b, sizeof(b));
		CHECK(b[12] == (uint8_t)(1u << bit));
	}
	CHECK(s02_store_encode(&all, 0u, b, 16u) == 0u);
}

static void test_decode(void)
{
	uint8_t b[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX + 1u];
	struct s02_store s;
	size_t n;

	memset(p, 0, sizeof(p));
	p[0] = 0x08u;
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &s) && eq(&s, &(struct s02_store){ false, false, false, true, true, 0u, { 0 }, false, 0u, 0u, 0u, 0u, false, 0u }));
	/* the stamp: another image's record, so the defaults */
	s.start_menu = true;
	CHECK(!s02_store_decode(b, n, 10u, &s) && is_default(&s));
	/* the bytes it does not know: flag bits 6 and 7, the scheme's field 3
	 * (read as 0, S-02.116), byte 1's bits 1 to 4 past 12 (read as 0,
	 * S-02.117), and a longer payload; byte 1's bit 0 turns the host link
	 * off, its bits 1 to 4 name a scheme past Night, its bits 5 and 6 the
	 * text size (S-02.118), its bit 7 the row spacing (S-02.119) */
	p[0] = 0xF1u;
	p[1] = 0x55u;	/* host link off, scheme 10, Large */
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &s) && eq(&s, &(struct s02_store){ true, false, false, false, false, 0u, { 0 }, false, 0u, 0u, 10u, 2u, false, 0u }));
	p[1] = 0xFEu;	/* scheme 15, Compact */
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &s) && s.host_link && s.scheme2 == 0u && s.compact);
	p[1] = 0x55u;
	n = build(b, S02_STORE_MAGIC, 1u, (uint16_t)S02_STORE_PAYLOAD_MAX, 9u, p, 0u);
	CHECK(n == S02_PAGE_SIZE && s02_store_decode(b, n, 9u, &s));
	/* not valid: the defaults */
	p[0] = 0x0Fu;
	n = build(b, S02_STORE_MAGIC, 2u, 1u, 9u, p, 0u);
	CHECK(!s02_store_decode(b, n, 9u, &s) && is_default(&s));
	n = build(b, S02_STORE_MAGIC, 0u, 1u, 9u, p, 0u);
	CHECK(!s02_store_decode(b, n, 9u, &s) && is_default(&s));
	n = build(b, 0x54534257u, 1u, 1u, 9u, p, 0u);		/* the old boot store's magic */
	CHECK(!s02_store_decode(b, n, 9u, &s) && is_default(&s));
	n = build(b, S02_STORE_MAGIC, 1u, 0u, 9u, p, 0u);	/* length 0 */
	CHECK(!s02_store_decode(b, n, 9u, &s));
	(void)build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	b[6] = (uint8_t)(S02_STORE_PAYLOAD_MAX + 1u);		/* too long for a page */
	CHECK(!s02_store_decode(b, sizeof(b), 9u, &s));
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0x00010000u);	/* CRC */
	CHECK(!s02_store_decode(b, n, 9u, &s) && is_default(&s));
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	CHECK(!s02_store_decode(b, n - 1u, 9u, &s));		/* cut short */
	memset(b, 0xFF, sizeof(b));				/* erased */
	CHECK(!s02_store_decode(b, sizeof(b), 0xFFFFFFFFu, &s) && is_default(&s));
	memset(b, 0x00, sizeof(b));
	CHECK(!s02_store_decode(b, sizeof(b), 0u, &s) && is_default(&s));
}

/* Every truncation point of the program: the bytes before it written, the
 * rest still erased. Only the whole record reads. */
static void test_torn_prefix(void)
{
	const struct s02_store s = st(true, false, false, true);
	uint8_t rec[S02_STORE_WRITTEN], b[S02_PAGE_SIZE];
	struct s02_store out;

	(void)s02_store_encode(&s, 77u, rec, sizeof(rec));
	for (size_t k = 0; k <= sizeof(rec); k++) {
		memset(b, 0xFF, sizeof(b));
		memcpy(b, rec, k);
		CHECK(s02_store_decode(b, sizeof(b), 77u, &out) == (k == sizeof(rec)));
		CHECK(k == sizeof(rec) ? eq(&out, &s) : is_default(&out));
	}
}

/* The highest valid page with the stamp wins; others are passed over. */
static void test_pick(void)
{
	static uint8_t sec[S02_STORE_SIZE];
	const struct s02_store a = st(true, true, true, false), b = st(false, false, true, true);
	struct s02_store out;

	memset(sec, 0xFF, sizeof(sec));
	CHECK(!s02_store_pick(sec, 1u, &out) && is_default(&out));
	(void)s02_store_encode(&a, 1u, sec, S02_PAGE_SIZE);
	(void)s02_store_encode(&b, 1u, sec + 3u * S02_PAGE_SIZE, S02_PAGE_SIZE);
	CHECK(s02_store_pick(sec, 1u, &out) && eq(&out, &b));
	/* a newer page of another image: not this one's */
	(void)s02_store_encode(&a, 2u, sec + 5u * S02_PAGE_SIZE, S02_PAGE_SIZE);
	CHECK(s02_store_pick(sec, 1u, &out) && eq(&out, &b));
	CHECK(s02_store_pick(sec, 2u, &out) && eq(&out, &a));
	CHECK(!s02_store_pick(sec, 3u, &out) && is_default(&out));
	/* a torn newest page: the one before it */
	(void)s02_store_encode(&a, 1u, sec + 6u * S02_PAGE_SIZE, 10u + 7u);
	sec[6u * S02_PAGE_SIZE + 16u] = 0xFFu;
	CHECK(s02_store_pick(sec, 1u, &out) && eq(&out, &b));
	/* the last page */
	(void)s02_store_encode(&a, 1u, sec + 15u * S02_PAGE_SIZE, S02_PAGE_SIZE);
	CHECK(s02_store_pick(sec, 1u, &out) && eq(&out, &a));
}

/* A save, the reads and their operations, in both slots. */
static void test_save_ops(void)
{
	for (unsigned k = 0; k < 2u; k++) {
		const uint32_t off = s02_store_off(k);
		const struct s02_store on = st(true, false, false, true), off_s = st(false, true, true, false);
		struct s02_store out;

		setup(k);
		/* an erased sector: the defaults */
		CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
		/* the record, then one plain read of the sector; nothing written */
		CHECK(g_f.nlog == 2u && g_f.log[0].off == s02_record_off(k) &&
		      g_f.log[1].off == off && g_f.log[1].len == S02_STORE_SIZE && g_f.nmut == 0u);
		snapshot();
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_OK);
		/* the record, the sector, one program at page 0, its read-back */
		CHECK(g_f.nlog == 4u && count(FF_ERASE) == 0u && count(FF_PROGRAM) == 1u);
		CHECK(g_f.log[2].kind == FF_PROGRAM && g_f.log[2].off == off &&
		      g_f.log[2].len == S02_STORE_WRITTEN);
		CHECK(g_f.log[3].kind == FF_READ && g_f.log[3].off == off && g_f.log[3].len == 17u);
		CHECK(outside_same(k) && only_store_written(k));
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &on));
		/* the stamp is the record's CRC */
		CHECK(g_f.mem[off + 8] == (uint8_t)g_run.rec.crc32);
		/* the same value again: nothing written */
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_OK && g_f.nmut == 0u);
		/* the next one, page 1 */
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &off_s) == S02_STORE_OK);
		CHECK(g_f.nmut == 1u && g_f.log[2].off == off + S02_PAGE_SIZE);
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &off_s));
		CHECK(outside_same(k) && only_store_written(k));
		/* the other slot's sector is not this one's */
		CHECK(memcmp(g_before + s02_store_off(1u - k), g_f.mem + s02_store_off(1u - k),
			     S02_STORE_SIZE) == 0);
	}
}

/* Pages appended one per save; the 17th erases and takes page 0. */
static void test_append_and_wrap(void)
{
	const uint32_t off = s02_store_off(1);
	struct s02_store out;

	setup(1);
	snapshot();
	for (unsigned i = 0; i < 40u; i++) {
		const struct s02_store s = st((i & 1u) != 0u, (i & 2u) != 0u, (i & 4u) == 0u, (i & 8u) != 0u);
		const unsigned page = i % 16u;

		/* each value differs from the one before */
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
		CHECK(count(FF_ERASE) == (i != 0u && page == 0u ? 1u : 0u));
		CHECK(count(FF_PROGRAM) == 1u);
		for (unsigned j = 0; j < g_f.nlog; j++)
			if (g_f.log[j].kind == FF_PROGRAM)
				CHECK(g_f.log[j].off == off + page * S02_PAGE_SIZE);
		CHECK(only_store_written(1) && outside_same(1));
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s));
	}
}

/* A sector that does not read valid is erased before the program: an
 * erased page before a used one, or image bytes from a longer image. */
static void test_not_valid(void)
{
	const uint32_t off = s02_store_off(0);
	const struct s02_store s = st(true, true, false, false);
	struct s02_store out;

	setup(0);
	(void)s02_store_encode(&s, g_run.rec.crc32, g_f.mem + off + 2u * S02_PAGE_SIZE, S02_PAGE_SIZE);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s));
	snapshot();
	ff_reset(&g_f);
	{
		const struct s02_store t = st(false, true, false, true);

		CHECK(s02_store_write(&g_env, &g_run, &t) == S02_STORE_OK);
		CHECK(count(FF_ERASE) == 1u && g_f.log[2].kind == FF_ERASE && g_f.log[2].off == off);
		CHECK(only_store_written(0) && outside_same(0));
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &t));
		CHECK(g_f.mem[off + S02_PAGE_SIZE] == 0xFFu && g_f.mem[off + 2u * S02_PAGE_SIZE] == 0xFFu);
	}
	for (uint32_t seed = 0; seed < 8u; seed++) {
		setup(0);
		ff_fill_image(g_f.mem + off, S02_STORE_SIZE, seed + 30u);
		CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
		snapshot();
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
		CHECK(only_store_written(0) && outside_same(0));
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s));
	}
	/* an old boot store record at page 0: a used page, appended after */
	setup(1);
	{
		static const uint8_t old[] = { 0x57, 0x42, 0x53, 0x54, 0x01, 0x00, 0x01, 0x00,
					       0x01, 0x5b, 0x37, 0x05, 0x55 };

		memcpy(g_f.mem + s02_store_off(1), old, sizeof(old));
		CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_ERASE) == 0u);
		CHECK(memcmp(g_f.mem + s02_store_off(1), old, sizeof(old)) == 0);
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s));
	}
}

/* Another image's records give the defaults; the save appends after them. */
static void test_stamp(void)
{
	const uint32_t off = s02_store_off(1);
	const struct s02_store a = st(true, false, false, true), b = st(false, false, true, false);
	struct s02_store out;

	setup(1);
	CHECK(s02_store_write(&g_env, &g_run, &a) == S02_STORE_OK);
	/* the slot written again with another image, its sector left as it was */
	memcpy(g_before, g_f.mem + off, S02_STORE_SIZE);
	(void)slot_image(1, 0x41000u, S02_RECORD_TAG, false);
	memcpy(g_f.mem + off, g_before, S02_STORE_SIZE);
	running(1, true);
	CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &b) == S02_STORE_OK);
	CHECK(count(FF_ERASE) == 0u && g_f.log[2].off == off + S02_PAGE_SIZE);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &b));
	/* and the first image back: its own record again */
	memcpy(g_before, g_f.mem + off, S02_STORE_SIZE);
	(void)slot_image(1, 0x40000u, S02_RECORD_TAG, false);
	memcpy(g_f.mem + off, g_before, S02_STORE_SIZE);
	running(1, true);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &a));
}

/* When the running slot keeps no settings: no read of the sector, and a
 * save or a clear erases and programs nothing. */
static void test_guards(void)
{
	static const struct {
		uint32_t len, tag;
		bool trial, usable;
	} cases[] = {
		{ 1u, S02_RECORD_TAG, false, true },
		{ 0x76000u, S02_RECORD_TAG, false, true },
		{ 0x76001u, S02_RECORD_TAG, false, false },
		{ 0x77000u, S02_RECORD_TAG, false, false },
		{ 0x78000u, S02_RECORD_TAG, false, false },
		{ 0u, S02_RECORD_TAG, false, false },
		{ 0x40000u, 0x0000B005u, false, false },
		{ 0x40000u, 0xFFFFFFFFu, false, false },
	};
	const struct s02_store on = st(true, false, false, true);
	struct s02_store out;

	for (unsigned k = 0; k < 2u; k++) {
		for (size_t i = 0; i < ARRAY_LEN(cases); i++) {
			setup(k);
			(void)slot_image(k, cases[i].len, cases[i].tag, cases[i].trial);
			running(k, true);
			/* a valid record in the sector's place */
			(void)s02_store_encode(&on, g_run.rec.crc32, g_f.mem + s02_store_off(k), 64u);
			snapshot();
			ff_reset(&g_f);
			if (!cases[i].usable) {
				CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
				CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_UNUSABLE);
				CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_UNUSABLE);
				CHECK(g_f.nmut == 0u && sectors_untouched());
				CHECK(memcmp(g_before, g_f.mem, sizeof(g_before)) == 0);
			} else {
				CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &on));
			}
		}
		/* not established, not found good (a trial mark among them), a
		 * slot index out of range */
		for (unsigned why = 0; why < 4u; why++) {
			setup(k);
			if (why == 2u) {
				(void)slot_image(k, 0x30000u, S02_RECORD_TAG, true);
				running(k, false);
			}
			(void)s02_store_encode(&on, g_run.rec.crc32, g_f.mem + s02_store_off(k), 64u);
			if (why == 0u)
				g_run.established = false;
			else if (why == 1u)
				g_run.good = false;
			else if (why == 3u)
				g_run.slot = 2u;
			snapshot();
			ff_reset(&g_f);
			CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
			CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_UNUSABLE);
			CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_UNUSABLE);
			CHECK(g_f.nmut == 0u && sectors_untouched());
		}
		/* the record changed since the start, or cannot be read */
		setup(k);
		(void)s02_store_encode(&on, g_run.rec.crc32, g_f.mem + s02_store_off(k), 64u);
		g_f.mem[s02_record_off(k)] ^= 0x01u;
		snapshot();
		ff_reset(&g_f);
		CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
		CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_UNUSABLE);
		CHECK(g_f.nmut == 0u && sectors_untouched());
		setup(k);
		snapshot();
		g_f.fail_regions = k == 0u ? FF_R_RECORD0 : FF_R_RECORD1;
		CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
		CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_UNUSABLE);
		CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_UNUSABLE);
		CHECK(g_f.nmut == 0u && memcmp(g_before, g_f.mem, sizeof(g_before)) == 0);
	}
}

static void test_failures(void)
{
	const struct s02_store on = st(true, false, false, true);
	struct s02_store out;

	setup(1);
	g_f.fail = 1u;					/* the program */
	CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_IO);
	ff_reset(&g_f);
	g_f.corrupt = 1u;
	g_f.corrupt_mask = 0xFEu;
	CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_VERIFY);
	setup(1);
	g_f.fail_read = 3u;				/* the read-back */
	CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_IO);
	setup(1);
	g_f.fail_read = 2u;				/* the sector's read */
	CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_IO && g_f.nmut == 0u);
	ff_reset(&g_f);
	g_f.fail_read = 2u;
	CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
	/* a full sector whose erase fails, or reads back not erased */
	setup(1);
	for (unsigned i = 0; i < 16u; i++) {
		const struct s02_store s = st((i & 1u) != 0u, true, true, false);

		CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
	}
	ff_reset(&g_f);
	g_f.fail = 1u;
	CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_IO && count(FF_PROGRAM) == 0u);
	ff_reset(&g_f);
	g_f.ignore = 1u;
	CHECK(s02_store_write(&g_env, &g_run, &on) == S02_STORE_VERIFY && count(FF_PROGRAM) == 0u);
	ff_reset(&g_f);
	g_f.ignore = 1u;
	CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_VERIFY);
}

/* The value the next start reads after a cut: the old one or the new
 * one for a program; for an erase, a value saved before or the defaults.
 * Nothing outside the sector changed. */
static void after_cut(unsigned k, const struct s02_store *allowed, unsigned n, bool dflt)
{
	struct s02_store out;
	bool valid, ok = false;

	ff_reset(&g_f);
	valid = s02_store_read(&g_env, &g_run, &out);
	if (!valid)
		ok = dflt && is_default(&out);
	for (unsigned i = 0; valid && i < n; i++)
		ok = ok || eq(&out, &allowed[i]);
	CHECK(ok);
	CHECK(outside_same(k));
}

static void test_cuts(void)
{
	const struct s02_store old = st(true, false, false, true), now = st(false, true, true, true);
	struct s02_store hist[17];

	for (int from = 0; from < 2; from++) {
		/* from: an old value saved, or an erased sector */
		const struct s02_store allowed[2] = { now, old };

		/* a cut after each operation, the reads counted too */
		for (unsigned cut = 1; cut <= 4u; cut++) {
			setup(1);
			if (from == 0)
				(void)s02_store_write(&g_env, &g_run, &old);
			snapshot();
			ff_reset(&g_f);
			g_f.count_reads = true;
			g_f.cut_after = cut;
			(void)s02_store_write(&g_env, &g_run, &now);
			CHECK(only_store_written(1));
			after_cut(1, allowed, from == 0 ? 2u : 1u, true);
		}
		/* the program torn, many ways: the old value, or the new */
		for (uint32_t seed = 0; seed < 64u; seed++) {
			setup(1);
			if (from == 0)
				(void)s02_store_write(&g_env, &g_run, &old);
			snapshot();
			ff_reset(&g_f);
			g_f.tear = 1u;
			g_f.tear_kind = FF_TEAR_SEED;
			g_f.tear_a = seed;
			CHECK(s02_store_write(&g_env, &g_run, &now) == S02_STORE_IO);
			CHECK(only_store_written(1));
			after_cut(1, allowed, from == 0 ? 2u : 1u, from != 0);
		}
		for (uint32_t byte = 0; byte < S02_STORE_WRITTEN; byte++) {
			for (uint32_t bitn = 0; bitn < 8u; bitn++) {
				setup(1);
				if (from == 0)
					(void)s02_store_write(&g_env, &g_run, &old);
				snapshot();
				ff_reset(&g_f);
				g_f.tear = 1u;
				g_f.tear_kind = FF_TEAR_BIT;
				g_f.tear_a = byte;
				g_f.tear_b = bitn;
				(void)s02_store_write(&g_env, &g_run, &now);
				after_cut(1, allowed, from == 0 ? 2u : 1u, from != 0);
			}
		}
	}
	/* a full sector: the save's erase torn, or cut after it; then any value
	 * saved before, or the defaults */
	for (uint32_t seed = 0; seed < 48u; seed++) {
		for (unsigned kind = 0; kind < 3u; kind++) {
			setup(1);
			for (unsigned i = 0; i < 16u; i++) {
				hist[i] = st((i & 1u) != 0u, (i & 2u) != 0u, (i & 4u) != 0u, (i & 8u) != 0u);
				(void)s02_store_write(&g_env, &g_run, &hist[i]);
			}
			hist[16] = st(true, true, true, true);
			snapshot();
			ff_reset(&g_f);
			if (kind == 0u) {
				g_f.tear = 1u;
				g_f.tear_kind = FF_TEAR_SEED;
				g_f.tear_a = seed;
			} else if (kind == 1u) {
				g_f.tear = 1u;
				g_f.tear_kind = FF_TEAR_ZEROS;
				g_f.tear_a = (seed % 16u) * S02_PAGE_SIZE;
				g_f.tear_b = S02_STORE_SIZE;
			} else {
				g_f.cut_after = 1u + seed % 2u;	/* after the erase, after the program */
			}
			(void)s02_store_write(&g_env, &g_run, &hist[16]);
			CHECK(only_store_written(1));
			after_cut(1, hist, 17u, true);
		}
	}
}

/* The factory reset's clear: an erased sector left alone, a used one
 * erased and read back; cut or torn, a value saved before or the
 * defaults. */
static void test_clear(void)
{
	const struct s02_store a = st(true, false, false, true), b = st(false, false, true, true);
	const struct s02_store hist[2] = { a, b };
	struct s02_store out;

	for (unsigned k = 0; k < 2u; k++) {
		setup(k);
		snapshot();
		CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_OK && g_f.nmut == 0u);
		(void)s02_store_write(&g_env, &g_run, &a);
		(void)s02_store_write(&g_env, &g_run, &b);
		snapshot();
		ff_reset(&g_f);
		CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_OK);
		CHECK(count(FF_ERASE) == 1u && count(FF_PROGRAM) == 0u && only_store_written(k));
		CHECK(outside_same(k));
		CHECK(!s02_store_read(&g_env, &g_run, &out) && is_default(&out));
		/* image bytes there: erased too */
		ff_fill_image(g_f.mem + s02_store_off(k), S02_STORE_SIZE, 3u);
		ff_reset(&g_f);
		CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_OK && count(FF_ERASE) == 1u);
	}
	for (uint32_t seed = 0; seed < 64u; seed++) {
		setup(1);
		(void)s02_store_write(&g_env, &g_run, &a);
		(void)s02_store_write(&g_env, &g_run, &b);
		snapshot();
		ff_reset(&g_f);
		g_f.tear = 1u;
		g_f.tear_kind = seed < 48u ? FF_TEAR_SEED : FF_TEAR_ZEROS;
		g_f.tear_a = seed < 48u ? seed : (seed - 48u) * S02_PAGE_SIZE;
		g_f.tear_b = S02_STORE_SIZE;
		CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_IO);
		CHECK(only_store_written(1));
		after_cut(1, hist, 2u, true);
	}
}

/*
 * The Host link setting: on by default, and while on a writer writes the
 * one payload byte as before; off, a second byte with bit 0 set. Each reads
 * back as written, and an old one-byte record reads with it on.
 */
static void test_host_link(void)
{
	uint8_t b[S02_PAGE_SIZE];
	struct s02_store s = st(true, false, true, false), out;
	size_t n;

	s02_store_defaults(&out);
	CHECK(out.host_link);
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_HEADER + 1u + S02_STORE_CRC && b[6] == 1u);
	CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &s));
	s.host_link = false;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN + 1u && b[6] == 2u && b[13] == S02_STORE_FLAG2_HOST_OFF);
	CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &s) && !out.host_link);
	CHECK(s02_store_encode(&s, 7u, b, S02_STORE_WRITTEN) == 0u);
}

/* S-02.114: the trusted key in bytes 2 on: written with its length after
 * byte 1, read only when its length and bytes are in range and the record
 * holds it; the other settings read either way; any other save keeps it;
 * no copy of it stays in the scratch. */
static void test_key(void)
{
	static const char key[] = "waffle bench key";
	uint8_t b[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, false, true, false), out;
	size_t n;

	CHECK(s02_store_key_ok((const uint8_t *)key, 16u));
	CHECK(!s02_store_key_ok((const uint8_t *)key, 7u) && !s02_store_key_ok((const uint8_t *)key, 33u));
	CHECK(!s02_store_key_ok((const uint8_t *)"bench\x1fkey", 9u));
	CHECK(!s02_store_key_ok((const uint8_t *)"bench\x7fkey", 9u));
	s.key_len = 16u;
	memcpy(s.key, key, 16u);
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_HEADER + 3u + 16u + S02_STORE_CRC && b[6] == 19u &&
	      b[13] == 0u && b[14] == 16u && memcmp(b + 15, key, 16u) == 0);
	CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &s) && out.host_link);
	/* with the host link off, byte 1 says so */
	s.host_link = false;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(b[13] == S02_STORE_FLAG2_HOST_OFF && s02_store_decode(b, n, 7u, &out) &&
	      eq(&out, &s) && !out.host_link);
	s.host_link = true;
	/* the longest record */
	s.key_len = S02_STORE_KEY_MAX;
	memset(s.key, '~', S02_STORE_KEY_MAX);
	CHECK(s02_store_encode(&s, 7u, b, sizeof(b)) == S02_STORE_WRITTEN_MAX - 3u);
	s.auto_off = 60u;	/* S-02.115: the power bytes after it */
	CHECK(s02_store_encode(&s, 7u, b, sizeof(b)) == S02_STORE_WRITTEN_MAX - 1u);
	s.nav = 1u;		/* S-02.120: and the navigation style */
	CHECK(s02_store_encode(&s, 7u, b, sizeof(b)) == S02_STORE_WRITTEN_MAX);
	CHECK(s02_store_encode(&s, 7u, b, S02_STORE_WRITTEN_MAX - 1u) == 0u);
	s.nav = 0u;
	s.auto_off = 0u;
	/* a key out of range reads as none, the rest as written */
	memset(p, 0, sizeof(p));
	p[0] = 0x05u;
	p[2] = 7u;
	memcpy(p + 3, key, 7u);
	n = build(b, S02_STORE_MAGIC, 1u, 10u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.key_len == 0u && out.dev_mode && out.mtp_macos);
	p[2] = 16u;
	memcpy(p + 3, key, 16u);
	n = build(b, S02_STORE_MAGIC, 1u, 18u, 9u, p, 0u);	/* N short of 3 + L */
	CHECK(s02_store_decode(b, n, 9u, &out) && out.key_len == 0u && out.dev_mode);
	p[3 + 4] = 0x09u;
	n = build(b, S02_STORE_MAGIC, 1u, 19u, 9u, p, 0u);	/* a byte below 0x20 */
	CHECK(s02_store_decode(b, n, 9u, &out) && out.key_len == 0u && out.dev_mode);
	p[3 + 4] = (uint8_t)key[4];
	n = build(b, S02_STORE_MAGIC, 1u, 25u, 9u, p, 0u);	/* bytes after it ignored */
	CHECK(s02_store_decode(b, n, 9u, &out) && out.key_len == 16u && memcmp(out.key, key, 16u) == 0);
	/* the sector: saved, read back, kept by another save, then forgotten */
	for (unsigned k = 0; k < 2u; k++) {
		struct s02_store with = st(false, false, true, false);

		setup(k);
		with.key_len = 16u;
		memcpy(with.key, key, 16u);
		CHECK(s02_store_write(&g_env, &g_run, &with) == S02_STORE_OK && only_store_written(k));
		for (size_t i = 0; i < S02_STORE_SIZE; i++)
			if (g_env.scratch[i] != 0u) {
				CHECK(false);	/* the scratch wiped */
				break;
			}
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &with));
		CHECK(g_env.scratch[0] == 0u && g_env.scratch[S02_PAGE_SIZE - 1u] == 0u);
		with.dev_mode = true;
		CHECK(s02_store_write(&g_env, &g_run, &with) == S02_STORE_OK);
		CHECK(s02_store_read(&g_env, &g_run, &out) && out.dev_mode && out.key_len == 16u);
		/* the same key again writes nothing; another key is a new record */
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &with) == S02_STORE_OK && g_f.nmut == 0u);
		with.key[0] = 'W';
		CHECK(s02_store_write(&g_env, &g_run, &with) == S02_STORE_OK && g_f.nmut == 1u);
		with.key_len = 0u;
		CHECK(s02_store_write(&g_env, &g_run, &with) == S02_STORE_OK);
		CHECK(s02_store_read(&g_env, &g_run, &out) && out.key_len == 0u && out.dev_mode);
		/* the factory reset's clear takes it with the rest */
		with.key_len = 16u;
		CHECK(s02_store_write(&g_env, &g_run, &with) == S02_STORE_OK);
		CHECK(s02_store_clear(&g_env, &g_run) == S02_STORE_OK);
		CHECK(!s02_store_read(&g_env, &g_run, &out) && out.key_len == 0u);
	}
}

/* S-02.115: Confirm power-on and Auto-off in bytes 3 + L and 4 + L: with
 * both off a record is written as before; with either on byte 2 is
 * written, 0 with no key; a value out of range, a record too short for
 * them or a byte 2 that is no key's length reads off; the rest reads
 * either way; a save of the same values writes nothing. */
static void test_power(void)
{
	static const char key[] = "waffle bench key";
	static const uint32_t ok[] = { 0u, 15u, 30u, 60u };
	uint8_t b[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, false, true, false), out;
	size_t n;

	s02_store_defaults(&out);
	CHECK(!out.power_confirm && out.auto_off == 0u);
	for (uint32_t m = 0; m < 256u; m++) {
		bool want = false;

		for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++)
			want = want || m == ok[i];
		CHECK(s02_store_auto_off_ok(m) == want);
	}
	CHECK(!s02_store_auto_off_ok(300u));
	/* both off: one byte, as before */
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN && b[6] == 1u);
	/* Confirm power-on alone: bytes 1 to 4 */
	s.power_confirm = true;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_HEADER + 5u + S02_STORE_CRC && b[6] == 5u && b[12] == 0x05u &&
	      b[13] == 0u && b[14] == 0u && b[15] == 1u && b[16] == 0u);
	CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &s));
	/* Auto-off alone, with the host link off */
	s.power_confirm = false;
	s.auto_off = 30u;
	s.host_link = false;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(b[6] == 5u && b[13] == S02_STORE_FLAG2_HOST_OFF && b[15] == 0u && b[16] == 30u);
	CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &s));
	s.host_link = true;
	/* with the key: after it */
	s.power_confirm = true;
	s.key_len = 16u;
	memcpy(s.key, key, 16u);
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(b[6] == 21u && b[14] == 16u && memcmp(b + 15, key, 16u) == 0 &&
	      b[31] == 1u && b[32] == 30u);
	CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &s));
	/* minutes a writer does not keep are written off */
	s.key_len = 0u;
	s.power_confirm = false;
	s.auto_off = 7u;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN);
	s.power_confirm = true;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(b[16] == 0u && s02_store_decode(b, n, 7u, &out) && out.auto_off == 0u);
	/* the reader: out of range, short, or after no key's length */
	memset(p, 0, sizeof(p));
	p[0] = 0x05u;
	p[3] = 2u;
	p[4] = 15u;
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && !out.power_confirm && out.auto_off == 15u &&
	      out.dev_mode && out.mtp_macos);
	/* 5 and 10, an earlier writer's choices, read off */
	p[4] = 5u;
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.auto_off == 0u);
	p[4] = 10u;
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.auto_off == 0u);
	p[3] = 1u;
	p[4] = 0xFFu;
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.power_confirm && out.auto_off == 0u);
	n = build(b, S02_STORE_MAGIC, 1u, 4u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && !out.power_confirm && out.auto_off == 0u);
	p[2] = 7u;
	memcpy(p + 3, key, 7u);
	p[10] = 1u;
	p[11] = 15u;
	n = build(b, S02_STORE_MAGIC, 1u, 12u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && !out.power_confirm && out.auto_off == 0u &&
	      out.key_len == 0u);
	/* the sector: saved, the same again, then off */
	for (unsigned k = 0; k < 2u; k++) {
		struct s02_store w = st(false, false, true, false);

		setup(k);
		w.power_confirm = true;
		w.auto_off = 15u;
		CHECK(s02_store_write(&g_env, &g_run, &w) == S02_STORE_OK && only_store_written(k));
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &w));
		ff_reset(&g_f);
		CHECK(s02_store_write(&g_env, &g_run, &w) == S02_STORE_OK && g_f.nmut == 0u);
		w.auto_off = 60u;
		CHECK(s02_store_write(&g_env, &g_run, &w) == S02_STORE_OK && g_f.nmut == 1u);
		w.power_confirm = false;
		w.auto_off = 0u;
		CHECK(s02_store_write(&g_env, &g_run, &w) == S02_STORE_OK);
		CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &w));
	}
}

/*
 * S-02.116: the look in byte 0's bits 4 and 5. Every scheme field
 * round-trips at every record length; a record with the field 0, the
 * defaults, is byte for byte an earlier writer's; the field 3 reads as 0
 * and a field out of range is written as 0; bits 6 and 7 are written 0 and
 * ignored; a save of a new look
 * writes, the same look again writes nothing.
 */
static void test_look(void)
{
	static const char key[] = "waffle bench key";
	uint8_t b[S02_PAGE_SIZE], old[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, true, true, false), out;
	size_t n, n0;

	s02_store_defaults(&out);
	CHECK(out.scheme == S02_STORE_SCHEME_BY_COLOR);
	n0 = s02_store_encode(&s, 7u, old, sizeof(old));
	CHECK(n0 == S02_STORE_WRITTEN && old[12] == (S02_STORE_FLAG_DEV | S02_STORE_FLAG_COLOR |
						      S02_STORE_FLAG_MTP_MACOS));
	for (unsigned f = 0; f < 3u; f++)
		for (unsigned shape = 0; shape < 3u; shape++) {
			struct s02_store w = s;

			w.scheme = (uint8_t)f;
			w.host_link = shape != 1u;
			if (shape == 2u) {
				w.key_len = 16u;
				memcpy(w.key, key, 16u);
				w.auto_off = 30u;
			}
			n = s02_store_encode(&w, 7u, b, sizeof(b));
			CHECK(n != 0u && (b[12] & 0xC0u) == 0u &&
			      (b[12] & S02_STORE_SCHEME_MASK) >> S02_STORE_SCHEME_SHIFT == f);
			CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &w));
			if (f == 0u && shape == 0u)
				CHECK(n == n0 && memcmp(b, old, n) == 0);
		}
	/* a field out of range is written as 0 */
	s.scheme = 3u;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n != 0u && (b[12] & S02_STORE_SCHEME_MASK) == 0u);
	s.scheme = 200u;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n != 0u && (b[12] & S02_STORE_SCHEME_MASK) == 0u);
	/* read: the field 3 as 0, bits 6 and 7 ignored */
	memset(p, 0, sizeof(p));
	p[0] = 0xB2u;	/* bit 7, field 3, color */
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.color && out.scheme == 0u);
	p[0] = 0x60u;	/* field 2 (Night), bit 6, color off */
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && !out.color &&
	      out.scheme == S02_STORE_SCHEME_NIGHT);

	/* saved: a new look writes a page, the same look nothing */
	setup(0);
	s = st(false, true, true, false);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
	s.scheme = S02_STORE_SCHEME_PAPER;
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_PROGRAM) == 1u);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s));
	s.scheme = S02_STORE_SCHEME_NIGHT;
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_PROGRAM) == 1u);
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && g_f.nmut == 0u);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s) && only_store_written(0));
}

/*
 * S-02.117: a scheme past Night in byte 1's bits 1 to 4. Each of 1 to 12
 * round-trips at every record length, written with byte 1 (N 2 where it
 * would be 1) and kept apart from byte 0's field and the host link's bit;
 * 13 to 15 read as none and a value past 12 is written as none, N 1 again;
 * a save of another writes a page, the same one nothing.
 */
static void test_look2(void)
{
	static const char key[] = "waffle bench key";
	uint8_t b[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, true, true, false), out;
	size_t n;

	s02_store_defaults(&out);
	CHECK(out.scheme2 == 0u);
	for (unsigned v = 1; v <= S02_STORE_SCHEME2_MAX; v++)
		for (unsigned shape = 0; shape < 3u; shape++) {
			struct s02_store w = s;

			w.scheme2 = (uint8_t)v;
			w.host_link = shape != 1u;
			if (shape == 2u) {
				w.key_len = 16u;
				memcpy(w.key, key, 16u);
				w.power_confirm = true;
			}
			n = s02_store_encode(&w, 7u, b, sizeof(b));
			CHECK(n >= S02_STORE_WRITTEN + 1u && b[6] >= 2u &&
			      (b[13] & S02_STORE_SCHEME2_MASK) >> S02_STORE_SCHEME2_SHIFT == v &&
			      ((b[13] & S02_STORE_FLAG2_HOST_OFF) != 0u) == (shape == 1u) &&
			      (b[13] & 0xE0u) == 0u &&
			      (b[12] & S02_STORE_SCHEME_MASK) == 0u);
			CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &w));
		}
	s.scheme2 = 13u;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN && s02_store_decode(b, n, 7u, &out) && out.scheme2 == 0u);
	s.scheme2 = 200u;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN);
	memset(p, 0, sizeof(p));
	for (unsigned v = 13; v <= 15u; v++) {
		p[0] = 0x12u;	/* Paper, color */
		p[1] = (uint8_t)(v << 1);
		n = build(b, S02_STORE_MAGIC, 1u, 2u, 9u, p, 0u);
		CHECK(s02_store_decode(b, n, 9u, &out) && out.scheme2 == 0u &&
		      out.scheme == S02_STORE_SCHEME_PAPER && out.host_link);
	}

	setup(0);
	s = st(false, true, true, false);
	s.scheme2 = 1u;
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
	s.scheme2 = 12u;
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_PROGRAM) == 1u);
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && g_f.nmut == 0u);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s) && only_store_written(0));
}

/*
 * S-02.118: the text size in payload byte 1's bits 5 and 6: Small or Large
 * writes byte 1 (N 2 where it would be 1) beside the host link and a scheme
 * past Night, and every longer form keeps its length; Normal writes the
 * record as before; 3, or no byte 1, reads as Normal, no record as Large
 * with Compact, which a save then writes in byte 1; a save of another
 * writes a page, the same one nothing.
 */
static void test_size(void)
{
	static const char key[] = "waffle bench key";
	uint8_t b[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, true, true, false), out;
	size_t n;

	s02_store_defaults(&out);
	CHECK(out.size == S02_STORE_SIZE_LARGE && is_default(&out));
	/* the defaults saved keep Large and Compact in byte 1 */
	n = s02_store_encode(&out, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN + 1u && b[6] == 2u && b[13] == 0xC0u);
	CHECK(s02_store_decode(b, n, 7u, &out) && is_default(&out));
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN);
	for (unsigned v = S02_STORE_SIZE_SMALL; v <= S02_STORE_SIZE_LARGE; v++)
		for (unsigned shape = 0; shape < 4u; shape++) {
			struct s02_store w = s;

			w.size = (uint8_t)v;
			w.host_link = shape != 1u;
			w.scheme2 = shape == 3u ? 12u : 0u;
			if (shape == 2u) {
				w.key_len = 16u;
				memcpy(w.key, key, 16u);
				w.power_confirm = true;
			}
			n = s02_store_encode(&w, 7u, b, sizeof(b));
			CHECK(b[6] == (shape == 2u ? 21u : 2u) &&
			      (b[13] & S02_STORE_SIZE_MASK) >> S02_STORE_SIZE_SHIFT == v &&
			      (b[13] & 0x80u) == 0u &&
			      ((b[13] & S02_STORE_FLAG2_HOST_OFF) != 0u) == (shape == 1u) &&
			      (b[13] & S02_STORE_SCHEME2_MASK) >> S02_STORE_SCHEME2_SHIFT ==
				      (shape == 3u ? 12u : 0u));
			CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &w));
		}
	s.size = 3u;
	n = s02_store_encode(&s, 7u, b, sizeof(b));
	CHECK(n == S02_STORE_WRITTEN && s02_store_decode(b, n, 7u, &out) && out.size == 0u);
	memset(p, 0, sizeof(p));
	p[0] = 0x06u;
	p[1] = 0x60u;		/* 3: Normal */
	n = build(b, S02_STORE_MAGIC, 1u, 2u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.size == S02_STORE_SIZE_NORMAL && out.host_link);
	p[1] = 0xA1u;		/* Small, Compact, the host link off */
	n = build(b, S02_STORE_MAGIC, 1u, 2u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.size == S02_STORE_SIZE_SMALL && !out.host_link &&
	      out.compact);
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.size == S02_STORE_SIZE_NORMAL && !out.compact);

	setup(0);
	s = st(false, true, true, false);
	s.size = S02_STORE_SIZE_SMALL;
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
	s.size = S02_STORE_SIZE_LARGE;
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_PROGRAM) == 1u);
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && g_f.nmut == 0u);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s) && only_store_written(0));
}

/*
 * S-02.119: the row spacing in payload byte 1's bit 7: Compact writes byte
 * 1 (N 2 where it would be 1) beside the other fields of byte 1, and every
 * longer form keeps its length; Normal writes the record as before; no
 * byte 1 reads as Normal; a save of the other writes a page, the same one
 * nothing.
 */
static void test_compact(void)
{
	static const char key[] = "waffle bench key";
	uint8_t b[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, true, true, false), out;
	size_t n;

	s02_store_defaults(&out);
	CHECK(out.compact);
	for (unsigned shape = 0; shape < 5u; shape++) {
		struct s02_store w = s;

		w.compact = true;
		w.host_link = shape != 1u;
		w.scheme2 = shape == 3u ? 12u : 0u;
		w.size = shape == 4u ? (uint8_t)S02_STORE_SIZE_LARGE : (uint8_t)S02_STORE_SIZE_NORMAL;
		if (shape == 2u) {
			w.key_len = 16u;
			memcpy(w.key, key, 16u);
			w.power_confirm = true;
		}
		n = s02_store_encode(&w, 7u, b, sizeof(b));
		CHECK(b[6] == (shape == 2u ? 21u : 2u) && (b[13] & S02_STORE_FLAG2_COMPACT) != 0u &&
		      ((b[13] & S02_STORE_FLAG2_HOST_OFF) != 0u) == (shape == 1u) &&
		      (b[13] & S02_STORE_SIZE_MASK) >> S02_STORE_SIZE_SHIFT == w.size);
		CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &w));
		w.compact = false;
		n = s02_store_encode(&w, 7u, b, sizeof(b));
		CHECK((b[6] == 1u) == (shape == 0u) && (b[6] < 2u || (b[13] & S02_STORE_FLAG2_COMPACT) == 0u));
		CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &w));
	}
	memset(p, 0, sizeof(p));
	p[0] = 0x06u;
	p[1] = 0x80u;
	n = build(b, S02_STORE_MAGIC, 1u, 1u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && !out.compact);

	setup(0);
	s = st(false, true, true, false);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
	s.compact = true;
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_PROGRAM) == 1u);
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && g_f.nmut == 0u);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s) && only_store_written(0));
}

/*
 * S-02.120: the navigation style after the power bytes: Tabs writes the
 * record as before; another style writes byte 1, the key's length and the
 * power bytes, 0 when off, and then itself; a value past the last, no such
 * byte or a bad key length reads as Tabs; a save of another style writes a
 * page, the same one nothing.
 */
static void test_nav(void)
{
	static const char key[] = "waffle bench key";
	uint8_t b[S02_PAGE_SIZE], b2[S02_PAGE_SIZE], p[S02_STORE_PAYLOAD_MAX];
	struct s02_store s = st(true, true, true, false), out;
	size_t n;

	s02_store_defaults(&out);
	CHECK(out.nav == 0u);
	for (unsigned shape = 0; shape < 4u; shape++) {
		struct s02_store w = s;
		const unsigned l = (shape & 1u) != 0u ? 16u : 0u;

		if (l != 0u) {
			w.key_len = 16u;
			memcpy(w.key, key, 16u);
		}
		if ((shape & 2u) != 0u) {
			w.power_confirm = true;
			w.auto_off = 30u;
		}
		w.nav = 0u;
		n = s02_store_encode(&w, 7u, b2, sizeof(b2));
		CHECK(b2[6] == ((shape & 2u) != 0u ? 5u + l : l != 0u ? 3u + l : 1u));
		CHECK(s02_store_decode(b2, n, 7u, &out) && eq(&out, &w));
		for (unsigned v = 1; v <= S02_STORE_NAV_MAX; v++) {
			w.nav = (uint8_t)v;
			n = s02_store_encode(&w, 7u, b, sizeof(b));
			CHECK(n <= S02_STORE_WRITTEN_MAX && b[6] == 6u + l && b[13] == 0u && b[14] == l &&
			      b[15u + l] == ((shape & 2u) != 0u ? 1u : 0u) &&
			      b[16u + l] == ((shape & 2u) != 0u ? 30u : 0u) && b[17u + l] == v);
			CHECK(s02_store_decode(b, n, 7u, &out) && eq(&out, &w));
		}
		/* out of range: written as Tabs, the bytes without a style */
		w.nav = S02_STORE_NAV_MAX + 1u;
		n = s02_store_encode(&w, 7u, b, sizeof(b));
		CHECK(n == 16u + b2[6] && memcmp(b, b2, n) == 0);
	}
	memset(p, 0, sizeof(p));
	p[0] = 0x07u;
	p[5] = 3u;
	n = build(b, S02_STORE_MAGIC, 1u, 6u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.nav == 3u && !out.power_confirm);
	n = build(b, S02_STORE_MAGIC, 1u, 5u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.nav == 0u);
	p[5] = 5u;
	n = build(b, S02_STORE_MAGIC, 1u, 6u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.nav == 0u);
	p[5] = 0xFFu;
	n = build(b, S02_STORE_MAGIC, 1u, 9u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.nav == 0u);
	p[2] = 3u;		/* no key's length */
	memset(p + 3, 1, 8u);
	n = build(b, S02_STORE_MAGIC, 1u, 20u, 9u, p, 0u);
	CHECK(s02_store_decode(b, n, 9u, &out) && out.nav == 0u);

	setup(0);
	s = st(false, true, true, false);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK);
	s.nav = 2u;
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && count(FF_PROGRAM) == 1u);
	ff_reset(&g_f);
	CHECK(s02_store_write(&g_env, &g_run, &s) == S02_STORE_OK && g_f.nmut == 0u);
	CHECK(s02_store_read(&g_env, &g_run, &out) && eq(&out, &s) && only_store_written(0));
}

int main(void)
{
	RUN(test_look);
	RUN(test_nav);
	RUN(test_compact);
	RUN(test_look2);
	RUN(test_size);
	RUN(test_power);
	RUN(test_key);
	RUN(test_host_link);
	RUN(test_place);
	RUN(test_encode);
	RUN(test_decode);
	RUN(test_torn_prefix);
	RUN(test_pick);
	RUN(test_save_ops);
	RUN(test_append_and_wrap);
	RUN(test_not_valid);
	RUN(test_stamp);
	RUN(test_guards);
	RUN(test_failures);
	RUN(test_cuts);
	RUN(test_clear);
	return check_summary("test_s02_store");
}
