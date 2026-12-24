/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The settings sector, S-02.096 - S-02.099, S-02.105, S-02.114 - S-02.120
 * (waffle/flash/settings.h). */
#include "waffle/flash/settings.h"

#include "waffle/util/bytes.h"
#include "waffle/util/crc.h"

uint32_t s02_store_off(unsigned slot)
{
	return s02_slot_base(slot) + S02_STORE_SLOT_MAX;
}

void s02_store_defaults(struct s02_store *s)
{
	s->dev_mode = false;
	s->color = false;
	s->mtp_macos = true;
	s->start_menu = false;
	s->host_link = true;
	s->key_len = 0u;
	for (size_t i = 0; i < S02_STORE_KEY_MAX; i++)
		s->key[i] = 0u;
	s->power_confirm = false;
	s->auto_off = 0u;
	s->scheme = S02_STORE_SCHEME_BY_COLOR;
	s->scheme2 = 0u;
	/* S-02.118, S-02.119: no record gives Large and Compact */
	s->size = S02_STORE_SIZE_LARGE;
	s->compact = true;
	s->nav = 0u;
}

/* S-02.116: a scheme field a record keeps; any other is the color bit's */
static uint8_t scheme_ok(uint32_t v)
{
	return v == S02_STORE_SCHEME_PAPER || v == S02_STORE_SCHEME_NIGHT ?
	       (uint8_t)v : (uint8_t)S02_STORE_SCHEME_BY_COLOR;
}

/* S-02.117: a scheme past Night a record keeps; any other is none */
static uint8_t scheme2_ok(uint32_t v)
{
	return v <= S02_STORE_SCHEME2_MAX ? (uint8_t)v : 0u;
}

/* S-02.118: a text size a record keeps; any other is Normal */
static uint8_t size_ok(uint32_t v)
{
	return v == S02_STORE_SIZE_SMALL || v == S02_STORE_SIZE_LARGE ? (uint8_t)v :
								       (uint8_t)S02_STORE_SIZE_NORMAL;
}

/* S-02.120: a navigation style a record keeps; any other is Tabs */
static uint8_t nav_ok(uint32_t v)
{
	return v <= S02_STORE_NAV_MAX ? (uint8_t)v : 0u;
}

bool s02_store_auto_off_ok(uint32_t m)
{
	static const uint8_t choices[] = S02_STORE_AUTO_OFF;

	if (m == 0u)
		return true;
	for (size_t i = 0; i < sizeof choices; i++)
		if (m == choices[i])
			return true;
	return false;
}

/* S-02.115: either power setting on */
static bool power_on(const struct s02_store *s)
{
	return s->power_confirm || (s->auto_off != 0u && s02_store_auto_off_ok(s->auto_off));
}

bool s02_store_key_ok(const uint8_t *k, size_t n)
{
	if (n < S02_STORE_KEY_MIN || n > S02_STORE_KEY_MAX)
		return false;
	for (size_t i = 0; i < n; i++)
		if (k[i] < 0x20u || k[i] > 0x7Eu)
			return false;
	return true;
}

bool s02_store_decode(const uint8_t *p, size_t n, uint32_t stamp, struct s02_store *out)
{
	uint32_t len;
	uint8_t f;

	s02_store_defaults(out);
	if (n < S02_STORE_HEADER || wb_get_le32(p) != S02_STORE_MAGIC ||
	    wb_get_le16(p + 4) != S02_STORE_VERSION)
		return false;
	len = wb_get_le16(p + 6);
	if (len < 1u || len > S02_STORE_PAYLOAD_MAX ||
	    n < S02_STORE_HEADER + len + S02_STORE_CRC)
		return false;
	/* software: a record of a few bytes */
	if (wire_crc32(0u, p, S02_STORE_HEADER + len) !=
	    wb_get_le32(p + S02_STORE_HEADER + len))
		return false;
	if (wb_get_le32(p + 8) != stamp)
		return false;
	/* payload version 1: byte 0's flags */
	f = p[S02_STORE_HEADER];
	out->dev_mode = (f & S02_STORE_FLAG_DEV) != 0u;
	out->color = (f & S02_STORE_FLAG_COLOR) != 0u;
	out->mtp_macos = (f & S02_STORE_FLAG_MTP_MACOS) != 0u;
	out->start_menu = (f & S02_STORE_FLAG_START_MENU) != 0u;
	/* S-02.116: the look; bits 6 and 7 are ignored */
	out->scheme = scheme_ok(((uint32_t)f & S02_STORE_SCHEME_MASK) >> S02_STORE_SCHEME_SHIFT);
	if (len >= 2u) {
		const uint32_t b1 = p[S02_STORE_HEADER + 1u];

		out->host_link = (b1 & S02_STORE_FLAG2_HOST_OFF) == 0u;
		out->scheme2 = scheme2_ok((b1 & S02_STORE_SCHEME2_MASK) >> S02_STORE_SCHEME2_SHIFT);
		out->size = size_ok((b1 & S02_STORE_SIZE_MASK) >> S02_STORE_SIZE_SHIFT);
		out->compact = (b1 & S02_STORE_FLAG2_COMPACT) != 0u;	/* S-02.119 */
	} else {
		/* S-02.118, S-02.119: a record without byte 1 is Normal, Normal */
		out->size = S02_STORE_SIZE_NORMAL;
		out->compact = false;
	}
	/* S-02.114: byte 2, the key's length, then the key; else no key */
	if (len >= 3u) {
		const uint32_t k = p[S02_STORE_HEADER + 2u];

		if (len >= 3u + k && s02_store_key_ok(p + S02_STORE_HEADER + 3u, k)) {
			out->key_len = (uint8_t)k;
			wb_copy(out->key, p + S02_STORE_HEADER + 3u, k);
		}
		/* S-02.115: the power bytes after the key's place */
		if ((k == 0u || (k >= S02_STORE_KEY_MIN && k <= S02_STORE_KEY_MAX)) &&
		    len >= 5u + k) {
			const uint8_t *pw = p + S02_STORE_HEADER + 3u + k;

			out->power_confirm = pw[0] == 1u;
			out->auto_off = s02_store_auto_off_ok(pw[1]) ? pw[1] : 0u;
			if (len >= 6u + k)
				out->nav = nav_ok(pw[2]);	/* S-02.120 */
		}
	}
	return true;
}

size_t s02_store_encode(const struct s02_store *s, uint32_t stamp, uint8_t *buf, size_t cap)
{
	const bool key = s02_store_key_ok(s->key, s->key_len);
	const uint32_t l = key ? s->key_len : 0u;
	const uint32_t nav = nav_ok(s->nav);
	const bool power = power_on(s) || nav != 0u;	/* the power bytes written */
	const uint32_t s2 = scheme2_ok(s->scheme2);
	const uint32_t sz = size_ok(s->size);
	const uint32_t n = nav != 0u ? 6u + l : power ? 5u + l : key ? 3u + l :
			   s->host_link && s2 == 0u && sz == 0u && !s->compact ? 1u : 2u;
	uint8_t f = 0u;

	if (cap < S02_STORE_HEADER + n + S02_STORE_CRC)
		return 0u;
	if (s->dev_mode)
		f |= S02_STORE_FLAG_DEV;
	if (s->color)
		f |= S02_STORE_FLAG_COLOR;
	if (s->mtp_macos)
		f |= S02_STORE_FLAG_MTP_MACOS;
	if (s->start_menu)
		f |= S02_STORE_FLAG_START_MENU;
	f |= (uint8_t)(scheme_ok(s->scheme) << S02_STORE_SCHEME_SHIFT);	/* S-02.116 */
	wb_put_le32(buf, S02_STORE_MAGIC);
	wb_put_le16(buf + 4, S02_STORE_VERSION);
	wb_put_le16(buf + 6, (uint16_t)n);
	wb_put_le32(buf + 8, stamp);
	buf[S02_STORE_HEADER] = f;
	/* used when n is 2 or more */
	buf[S02_STORE_HEADER + 1u] = (uint8_t)((s->host_link ? 0u : S02_STORE_FLAG2_HOST_OFF) |
					       s2 << S02_STORE_SCHEME2_SHIFT |
					       sz << S02_STORE_SIZE_SHIFT |
					       (s->compact ? S02_STORE_FLAG2_COMPACT : 0u));
	/* used when n is 3 or more */
	buf[S02_STORE_HEADER + 2u] = (uint8_t)l;
	if (key)
		wb_copy(buf + S02_STORE_HEADER + 3u, s->key, l);
	if (power) {
		buf[S02_STORE_HEADER + 3u + l] = s->power_confirm ? 1u : 0u;
		buf[S02_STORE_HEADER + 4u + l] =
			s02_store_auto_off_ok(s->auto_off) ? s->auto_off : 0u;
	}
	if (nav != 0u)
		buf[S02_STORE_HEADER + 5u + l] = (uint8_t)nav;	/* S-02.120 */
	wb_put_le32(buf + S02_STORE_HEADER + n,		/* software, as above */
		    wire_crc32(0u, buf, S02_STORE_HEADER + n));
	return S02_STORE_HEADER + n + S02_STORE_CRC;
}

bool s02_store_record_ok(const struct s02_record *rec)
{
	return s02_tag_ok(rec->tag) && rec->length >= 1u &&
	       rec->length <= S02_STORE_SLOT_MAX;
}

static bool page_erased(const uint8_t *p)
{
	for (uint32_t i = 0; i < S02_PAGE_SIZE; i++)
		if (p[i] != S02_ERASED)
			return false;
	return true;
}

bool s02_store_pick(const uint8_t sector[S02_STORE_SIZE], uint32_t stamp, struct s02_store *out)
{
	s02_store_defaults(out);
	for (uint32_t i = S02_STORE_PAGES; i-- > 0u;) {
		if (s02_store_decode(sector + i * S02_PAGE_SIZE, S02_PAGE_SIZE, stamp, out))
			return true;
	}
	return false;
}

/* The used pages: *used of them, and whether they are the first ones. */
static bool layout(const uint8_t *sector, uint32_t *used)
{
	bool gap = false, ok = true;

	*used = 0u;
	for (uint32_t i = 0; i < S02_STORE_PAGES; i++) {
		if (page_erased(sector + i * S02_PAGE_SIZE)) {
			gap = true;
		} else {
			ok = ok && !gap;
			*used = i + 1u;
		}
	}
	return ok;
}

/* The running slot keeps settings: established, good, a record that
 * leaves the sector alone, and that record read again unchanged. Every
 * flash range is checked against the sector before it is used. */
static bool usable(const struct s02_env *env, const struct s02_store_slot *run)
{
	struct s02_record now;

	if (!run->established || !run->good || run->slot > 1u ||
	    !s02_store_record_ok(&run->rec) || env->scratch_len < S02_STORE_SIZE)
		return false;
	if (s02_read_record(env, run->slot, &now) != S02_OK)
		return false;
	return now.crc32 == run->rec.crc32 && now.length == run->rec.length &&
	       now.tag == run->rec.tag;
}

static bool in_store(const struct s02_store_slot *run, uint32_t off, uint32_t len)
{
	const uint32_t base = s02_store_off(run->slot);

	return run->slot <= 1u && off >= base && len <= S02_STORE_SIZE &&
	       off - base <= S02_STORE_SIZE - len;
}

static int sector_read(const struct s02_env *env, const struct s02_store_slot *run)
{
	const uint32_t base = s02_store_off(run->slot);

	if (!in_store(run, base, S02_STORE_SIZE))
		return -1;
	return env->flash->read(env->flash->ctx, base, env->scratch, S02_STORE_SIZE);
}

/* The sector erased and read back erased. */
static enum s02_store_rc erase_sector(const struct s02_env *env, const struct s02_store_slot *run)
{
	const uint32_t base = s02_store_off(run->slot);

	if (!in_store(run, base, S02_STORE_SIZE) ||
	    env->flash->erase(env->flash->ctx, base) != 0 || sector_read(env, run) != 0)
		return S02_STORE_IO;
	for (uint32_t i = 0; i < S02_STORE_PAGES; i++)
		if (!page_erased(env->scratch + i * S02_PAGE_SIZE))
			return S02_STORE_VERIFY;
	return S02_STORE_OK;
}

/* S-02.114: the sector's bytes may hold the trusted key; none stays in the
 * scratch after a read, a save or a clear. */
static void scratch_wipe(const struct s02_env *env)
{
	if (env->scratch != NULL && env->scratch_len >= S02_STORE_SIZE)
		wb_wipe(env->scratch, S02_STORE_SIZE);
}

bool s02_store_read(const struct s02_env *env, const struct s02_store_slot *run,
		    struct s02_store *out)
{
	bool ok;

	s02_store_defaults(out);
	if (!usable(env, run))
		return false;
	ok = sector_read(env, run) == 0 && s02_store_pick(env->scratch, run->rec.crc32, out);
	scratch_wipe(env);
	return ok;
}

static bool same(const struct s02_store *a, const struct s02_store *b)
{
	const bool ka = s02_store_key_ok(a->key, a->key_len);
	const bool kb = s02_store_key_ok(b->key, b->key_len);

	return a->dev_mode == b->dev_mode && a->color == b->color &&
	       a->mtp_macos == b->mtp_macos && a->start_menu == b->start_menu &&
	       a->host_link == b->host_link && ka == kb &&
	       (!ka || (a->key_len == b->key_len && wb_equal(a->key, b->key, a->key_len))) &&
	       a->power_confirm == b->power_confirm &&
	       scheme_ok(a->scheme) == scheme_ok(b->scheme) &&
	       scheme2_ok(a->scheme2) == scheme2_ok(b->scheme2) &&
	       size_ok(a->size) == size_ok(b->size) && a->compact == b->compact &&
	       nav_ok(a->nav) == nav_ok(b->nav) &&
	       (s02_store_auto_off_ok(a->auto_off) ? a->auto_off : 0u) ==
		       (s02_store_auto_off_ok(b->auto_off) ? b->auto_off : 0u);
}

static enum s02_store_rc store_write(const struct s02_env *env, const struct s02_store_slot *run,
				     const struct s02_store *s, uint8_t *rec, struct s02_store *now)
{
	uint32_t used, at;
	size_t n;

	n = s02_store_encode(s, run->rec.crc32, rec, S02_STORE_WRITTEN_MAX);
	if (n == 0u || sector_read(env, run) != 0)
		return S02_STORE_IO;
	if (s02_store_pick(env->scratch, run->rec.crc32, now) && same(now, s))
		return S02_STORE_OK;
	if (!layout(env->scratch, &used) || used == S02_STORE_PAGES) {
		const enum s02_store_rc rc = erase_sector(env, run);

		if (rc != S02_STORE_OK)
			return rc;
		used = 0u;
	}
	/* one program, at a page's start, within that page (S-02.019) */
	at = s02_store_off(run->slot) + used * S02_PAGE_SIZE;
	if (!in_store(run, at, (uint32_t)n) ||
	    env->flash->program(env->flash->ctx, at, rec, (uint32_t)n) != 0)
		return S02_STORE_IO;
	if (env->flash->read(env->flash->ctx, at, env->scratch, (uint32_t)n) != 0)
		return S02_STORE_IO;
	return wb_equal(env->scratch, rec, n) ? S02_STORE_OK : S02_STORE_VERIFY;
}

enum s02_store_rc s02_store_write(const struct s02_env *env, const struct s02_store_slot *run,
				  const struct s02_store *s)
{
	uint8_t rec[S02_STORE_WRITTEN_MAX];
	struct s02_store now;
	enum s02_store_rc rc;

	if (!usable(env, run))
		return S02_STORE_UNUSABLE;
	rc = store_write(env, run, s, rec, &now);
	wb_wipe(rec, sizeof rec);
	wb_wipe(&now, sizeof now);
	scratch_wipe(env);
	return rc;
}

enum s02_store_rc s02_store_clear(const struct s02_env *env, const struct s02_store_slot *run)
{
	enum s02_store_rc rc;
	uint32_t used;

	if (!usable(env, run))
		return S02_STORE_UNUSABLE;
	if (sector_read(env, run) != 0)
		rc = S02_STORE_IO;
	else if (layout(env->scratch, &used) && used == 0u)
		rc = S02_STORE_OK;
	else
		rc = erase_sector(env, run);
	scratch_wipe(env);
	return rc;
}
