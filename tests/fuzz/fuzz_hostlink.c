/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The host link (src/core/host/hostlink.c) and its FAT root (hostlink_fat.c)
 * as a computer drives them: the input is a list of steps, each a byte naming
 * it and its fields. A step is a request as sent, one of the exchanges whose
 * checksum or key a fuzzer would not find (a whole put, an image into RAM, a
 * challenge answered), or something that happens on the unit: the approval's
 * answer, a setting, time, the PSoC's bytes, a failing volume.
 *
 * Besides memory errors it checks that nothing the approval guards is done
 * without it, that no call is given a path outside its root, that the OS's
 * own root is never written, and that a reply fits its frame.
 */
#include <stdbool.h>

#include "fuzz.h"
#include "memfs.h"

#include "bearssl_hash.h"
#include "wb_fatfs.h"
#include "waffle/host/hostlink.h"
#include "waffle/host/hostlink_fat.h"
#include "waffle/util/hmac.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_STEPS 200
#define PSOC_ROOM 4096u

static struct hostlink H;
static uint8_t out[HL_PAYLOAD];
static uint8_t op;			/* the call being served */

static struct {
	bool link, screen, no_hold, dev, greeted, canceled, gone, asks, psoc_ok;
	bool user_root;
	unsigned fail_in;		/* the call of an op that fails, 0: none */
	int fail_with;
	int writing;			/* the drive's file a put writes, or -1 */
	bool put_open;
	uint32_t ms, lost;
	size_t psoc_waits;
	uint8_t ram[4096];
	uint32_t ram_size;
	bool ram_held;
	uint8_t key[HL_KEY_MAX], offer[HL_KEY_MAX];
	size_t key_n, offer_n;
	uint8_t key_gen;
	uint32_t challenges;
} S;

/* ---- /user: a FAT volume in memory, as made before each run ---- */

#define USER_SECTORS 512u
static uint8_t user_disk[USER_SECTORS * 512u], user_fresh[USER_SECTORS * 512u];
static bool user_dirty[USER_SECTORS];
static struct hl_fat U;

static int u_read(void *c, uint32_t lba, void *buf, uint32_t n)
{
	(void)c;
	if (lba >= USER_SECTORS || n > USER_SECTORS - lba)
		return -1;
	memcpy(buf, user_disk + (size_t)lba * 512u, (size_t)n * 512u);
	return 0;
}

static int u_write(void *c, uint32_t lba, const void *buf, uint32_t n)
{
	(void)c;
	if (lba >= USER_SECTORS || n > USER_SECTORS - lba)
		return -1;
	memcpy(user_disk + (size_t)lba * 512u, buf, (size_t)n * 512u);
	for (uint32_t i = 0; i < n; i++)
		user_dirty[lba + i] = true;
	return 0;
}

static const struct wb_blockdev user_dev = { .n_sectors = USER_SECTORS, .read = u_read,
					     .write = u_write };

static void user_make(void)
{
	static uint8_t work[4096];
	static FATFS fs;
	const MKFS_PARM opt = { FM_FAT | FM_SFD, 1, 1, 64, 0 };
	FIL f;
	UINT done;

	wb_fatfs_attach(&user_dev);
	FZ_CHECK(f_mkfs("", &opt, work, sizeof work) == FR_OK, "the volume is made");
	FZ_CHECK(f_mount(&fs, "", 1) == FR_OK, "and mounts");
	(void)f_mkdir("tapes");
	if (f_open(&f, "tapes/one with a long name.aif", FA_WRITE | FA_CREATE_NEW) == FR_OK) {
		(void)f_write(&f, work, 1500, &done);
		(void)f_close(&f);
	}
	(void)f_mount(NULL, "", 0);
	wb_fatfs_attach(NULL);
	memcpy(user_fresh, user_disk, sizeof user_disk);
}

static void user_reset(void)
{
	for (uint32_t i = 0; i < USER_SECTORS; i++)
		if (user_dirty[i]) {
			memcpy(user_disk + (size_t)i * 512u, user_fresh + (size_t)i * 512u, 512u);
			user_dirty[i] = false;
		}
	memset(&U, 0, sizeof U);
	U.dev = &user_dev;
	wb_fatfs_attach(NULL);
}

/* ---- what every op checks ---- */

/* A call that needs the approval has it: the hold's, or any session's. */
static void guarded(bool hold)
{
	FZ_CHECK(S.link, "nothing is done while the link is off");
	FZ_CHECK(H.session == HL_S_APPROVED || H.session == HL_S_TRUSTED ||
		 (!hold && H.session == HL_S_NO_HOLD), "nothing guarded is done unapproved");
}

/* The put's own temporary file, which its end or the session's takes away. */
static bool put_tmp(const struct hl_path *p)
{
	return p == &H.put.tmp;
}

static void path_ok(const struct hl_path *p, bool change)
{
	const char *root = hl_roots[p->root < HL_ROOTS ? p->root : 0].name;
	const size_t n = strlen(root);

	FZ_CHECK(p->root < HL_ROOTS, "a path has a root");
	FZ_CHECK(p->full[0] == '/' && memcmp(p->full + 1, root, n) == 0 &&
		 (p->full[n + 1] == '/' || p->full[n + 1] == '\0'), "its root's name");
	FZ_CHECK(p->rest == p->full + n + (p->full[n + 1] == '/' ? 2 : 1), "its rest");
	mf_path_ok(p->full);
	if (change) {
		FZ_CHECK(p->root != HL_ROOT_OS, "the OS's root is never written");
		FZ_CHECK(*p->rest != '\0', "never the root itself");
	}
}

/* The injected failure's turn. */
static bool fails(int *rc)
{
	if (S.fail_in == 0u || --S.fail_in != 0u)
		return false;
	*rc = S.fail_with;
	return true;
}

/* ---- the ops ---- */

static bool o_on(void *c)
{
	(void)c;
	return S.link;
}

static bool o_approve(void *c)
{
	(void)c;
	return S.screen;
}

static void o_info(void *c, uint8_t o[HL_INFO_LEN])
{
	(void)c;
	memset(o, 0xA5, HL_INFO_LEN);
}

static bool o_root_ok(void *c, unsigned r)
{
	(void)c;
	return r != HL_ROOT_USER || S.user_root;
}

static unsigned os_part(const struct hl_path *p)
{
	return strcmp(p->rest, "boot1") == 0 ? 1u : strcmp(p->rest, "boot2") == 0 ? 2u : 0u;
}

static int o_stat(void *c, const struct hl_path *p, struct hl_stat *st)
{
	int i, rc;

	(void)c;
	path_ok(p, false);
	if (p->root != HL_ROOT_DRIVE)
		guarded(false);
	if (fails(&rc))
		return rc;
	st->type = 2;
	st->size = st->mtime = 0;
	if (p->root == HL_ROOT_USER)
		return hlfat_stat(&U, p->rest, st);
	if (*p->rest == '\0')
		return HL_OK;
	if (p->root == HL_ROOT_OS) {
		st->type = 1;
		st->size = 1000;
		return os_part(p) != 0u ? HL_OK : HL_E_NOT_FOUND;
	}
	i = mf_find(p->full);
	if (i < 0)
		return HL_E_NOT_FOUND;
	st->type = mf[i].dir ? 2u : 1u;
	st->size = mf[i].len;
	return HL_OK;
}

static int o_list(void *c, const struct hl_path *p, uint32_t start, hl_each_fn each, void *arg,
		  bool *end)
{
	static const char *const boot[] = { "boot1", "boot2" };
	uint32_t k = 0;
	int rc;

	(void)c;
	path_ok(p, false);
	if (p->root != HL_ROOT_DRIVE)
		guarded(false);
	*end = false;
	if (fails(&rc))
		return rc;
	if (p->root == HL_ROOT_USER)
		return hlfat_list(&U, p->rest, start, each, arg, end);
	for (int i = 0; i < (p->root == HL_ROOT_OS ? 2 : MF_NODES); i++) {
		const char *name = p->root == HL_ROOT_OS ? boot[i] : mf_child(i, p->full);
		const struct hl_stat st = { 1u, 9u, 0u };

		if (name == NULL || k++ < start)
			continue;
		if (!each(arg, name, &st))
			return HL_OK;
	}
	*end = true;
	return HL_OK;
}

static int o_read(void *c, const struct hl_path *p, uint32_t off, uint8_t *buf, uint32_t n,
		  uint32_t *got)
{
	int i, rc;

	(void)c;
	path_ok(p, false);
	guarded(false);
	*got = 0;
	if (fails(&rc))
		return rc;
	if (p->root == HL_ROOT_USER)
		return hlfat_read(&U, p->rest, off, buf, n, got);
	if (p->root == HL_ROOT_OS) {
		if (os_part(p) == 0u)
			return HL_E_NOT_FOUND;
		*got = off < 1000u ? (1000u - off < n ? 1000u - off : n) : 0u;
		memset(buf, 0x3C, *got);
		return HL_OK;
	}
	i = mf_find(p->full);
	if (i < 0 || mf[i].dir)
		return HL_E_NOT_FOUND;
	if (off < mf[i].len) {
		*got = mf[i].len - off < n ? mf[i].len - off : n;
		memcpy(buf, mf[i].data + off, *got);
	}
	return HL_OK;
}

static int o_hash(void *c, const struct hl_path *p, uint8_t sha[32], uint32_t *size)
{
	static uint8_t piece[512];
	br_sha256_context h;
	uint32_t got;
	int rc;

	br_sha256_init(&h);
	*size = 0;
	do {
		rc = o_read(c, p, *size, piece, sizeof piece, &got);
		br_sha256_update(&h, piece, got);
		*size += got;
	} while (rc == HL_OK && got == sizeof piece);
	br_sha256_out(&h, sha);
	return rc;
}

static int o_create(void *c, const struct hl_path *p)
{
	int i, rc;

	(void)c;
	path_ok(p, true);
	guarded(false);
	FZ_CHECK(!S.put_open, "one file is written at a time");
	if (fails(&rc))
		return rc;
	S.writing = -1;
	if (p->root == HL_ROOT_USER) {
		rc = hlfat_create(&U, p->rest);
	} else {
		i = mf_find(p->full);
		if (i >= 0 && mf[i].dir)
			return HL_E_IO;
		if (i < 0)
			i = mf_add(p->full, false);
		if (i >= 0)
			mf[i].len = 0;
		S.writing = i;
		rc = i < 0 ? HL_E_IO : HL_OK;
	}
	S.put_open = rc == HL_OK;
	return rc;
}

static int o_write(void *c, const uint8_t *b, uint32_t n)
{
	int rc;

	(void)c;
	guarded(false);
	FZ_CHECK(S.put_open, "a write has its file open");
	if (fails(&rc))
		return rc;
	if (S.writing < 0)
		return hlfat_write(&U, b, n);
	return mf_append(S.writing, b, n) ? HL_OK : HL_E_IO;
}

static int o_finish(void *c)
{
	int rc;

	(void)c;
	FZ_CHECK(S.put_open, "a finish has its file open");
	S.put_open = false;
	if (fails(&rc)) {
		if (S.writing < 0)
			hlfat_abandon(&U);
		return rc;
	}
	return S.writing < 0 ? hlfat_finish(&U) : HL_OK;
}

static void o_abandon(void *c)
{
	(void)c;
	FZ_CHECK(S.put_open, "an abandon has its file open");
	S.put_open = false;
	if (S.writing < 0)
		hlfat_abandon(&U);
}

static int o_remove(void *c, const struct hl_path *p)
{
	int i, rc;

	(void)c;
	path_ok(p, true);
	if (!put_tmp(p))
		guarded(false);
	FZ_CHECK(!S.put_open || p->root != H.put.tmp.root,
		 "no removal beside an open file of its root");
	if (fails(&rc))
		return rc;
	if (p->root == HL_ROOT_USER)
		return hlfat_remove(&U, p->rest);
	i = mf_find(p->full);
	if (i < 0)
		return HL_E_NOT_FOUND;
	for (int k = 0; k < MF_NODES; k++)
		if (k != i && mf_under(k, p->full))
			return HL_E_REFUSED;	/* a folder with something in it */
	mf[i].used = false;
	return HL_OK;
}

static int o_mkdir(void *c, const struct hl_path *p)
{
	int rc;

	(void)c;
	path_ok(p, true);
	guarded(false);
	if (fails(&rc))
		return rc;
	if (p->root == HL_ROOT_USER)
		return hlfat_mkdir(&U, p->rest);
	if (mf_find(p->full) >= 0)
		return HL_E_EXISTS;
	return mf_add(p->full, true) >= 0 ? HL_OK : HL_E_IO;
}

static int o_rename(void *c, const struct hl_path *from, const struct hl_path *to)
{
	int i, rc;

	(void)c;
	path_ok(from, true);
	path_ok(to, true);
	guarded(false);
	FZ_CHECK(from->root == to->root, "a rename stays in its root");
	FZ_CHECK(!S.put_open || from->root != H.put.tmp.root,
		 "no rename beside an open file of its root");
	if (fails(&rc))
		return rc;
	if (from->root == HL_ROOT_USER)
		return hlfat_rename(&U, from->rest, to->rest);
	i = mf_find(to->full);
	if (i >= 0 && strcmp(from->full, to->full) != 0) {
		if (mf[i].dir)
			return HL_E_EXISTS;
		mf[i].used = false;		/* a file in the way is replaced */
	}
	return mf_rename(from->full, to->full) ? HL_OK : HL_E_NOT_FOUND;
}

static int o_run(void *c, uint8_t action, uint8_t arg, const struct hl_path *p)
{
	int rc;

	(void)c;
	(void)arg;
	guarded(action == HL_A_INSTALL);
	FZ_CHECK(hl_class_of(hl_actions, hl_nactions, action) != 0xFFu &&
		 hl_class_of(hl_actions, hl_nactions, action) != HL_NEVER_C,
		 "an action a host may ask for");
	FZ_CHECK(H.job.state != HL_J_QUEUED && H.job.state != HL_J_RUNNING, "one job at a time");
	FZ_CHECK((p != NULL) == (action == HL_A_INSTALL || action == HL_A_OS_WRITE),
		 "a path where the action has one");
	FZ_CHECK(action != HL_A_RAM_START || S.ram_held, "an image to start");
	if (p != NULL) {
		path_ok(p, false);
		FZ_CHECK(p->root == HL_ROOT_DRIVE, "a file of the drive");
	}
	if (fails(&rc))
		return rc;
	if (action == HL_A_RAM_START)
		S.ram_held = false;		/* the start has it now */
	return HL_OK;
}

static int o_set(void *c, uint8_t setting, uint8_t value)
{
	(void)c;
	guarded(false);
	FZ_CHECK(setting != HL_SET_PROTECTED, "Protected writes are not a host's to set");
	if (setting == HL_SET_HOST_LINK)
		S.link = value != 0u;
	return HL_OK;
}

static bool o_no_hold(void *c)
{
	(void)c;
	return S.dev && S.no_hold;
}

/* ---- the trusted key ---- */

static uint8_t k_state(void *c)
{
	(void)c;
	if (S.offer_n != 0u)
		return HL_K_OFFERED;
	return S.dev && S.key_n != 0u ? HL_K_READY : HL_K_NONE;
}

static int k_offer(void *c, const uint8_t *key, size_t n)
{
	(void)c;
	FZ_CHECK(n >= HL_KEY_MIN && n <= HL_KEY_MAX, "a key's length");
	if (!S.dev || S.offer_n != 0u)
		return HL_E_REFUSED;
	memcpy(S.offer, key, n);
	S.offer_n = n;
	return HL_OK;
}

static uint8_t k_gen(void *c)
{
	(void)c;
	return S.key_gen;
}

static void k_challenge(void *c, uint8_t o[HL_KEY_CHALLENGE_LEN])
{
	(void)c;
	S.challenges++;
	for (unsigned i = 0; i < HL_KEY_CHALLENGE_LEN; i++)
		o[i] = (uint8_t)(S.challenges * 31u + i);
}

static bool k_check(void *c, const uint8_t *msg, size_t n, const uint8_t mac[HL_KEY_MAC_LEN])
{
	uint8_t want[WB_HMAC_LEN];

	(void)c;
	FZ_CHECK(H.key.wrong < HL_KEY_TRIES, "no answer is checked after the lockout");
	wb_hmac_sha256(S.key, S.key_n, msg, n, want);
	return wb_equal_ct(want, mac, sizeof want);
}

/* ---- an image into RAM ---- */

static int r_open(void *c, uint32_t size)
{
	(void)c;
	guarded(false);
	FZ_CHECK(!S.ram_held, "the image held is dropped first");
	if (size > sizeof S.ram)
		return HL_E_REFUSED;
	S.ram_size = size;
	S.ram_held = true;
	return HL_OK;
}

static int r_write(void *c, uint32_t off, const uint8_t *b, uint32_t n)
{
	int rc;

	(void)c;
	guarded(false);
	FZ_CHECK(S.ram_held && off <= S.ram_size && n <= S.ram_size - off,
		 "an image's bytes are inside it");
	if (fails(&rc))
		return rc;
	memcpy(S.ram + off, b, n);
	return HL_OK;
}

static int r_end(void *c, uint32_t size, uint8_t sha[32], uint8_t *why)
{
	br_sha256_context h;

	(void)c;
	FZ_CHECK(S.ram_held && size == S.ram_size, "the whole image is checked");
	br_sha256_init(&h);
	br_sha256_update(&h, S.ram, size);
	br_sha256_out(&h, sha);
	*why = S.ram[0] == 0xFFu ? 3u : 0u;
	return *why != 0u ? HL_E_REFUSED : HL_OK;
}

static void r_drop(void *c)
{
	(void)c;
	S.ram_held = false;
}

/* ---- the PSoC ---- */

static uint32_t p_now(void *c)
{
	(void)c;
	return S.ms;
}

static int p_warn(void *c, uint8_t what, uint8_t seconds)
{
	(void)c;
	(void)what;
	FZ_CHECK(seconds <= HL_PSOC_COUNT_MS / 1000u, "a countdown's seconds");
	return S.asks ? HL_OK : HL_E_BUSY;
}

static bool p_greeted(void *c)
{
	(void)c;
	return S.greeted;
}

static bool p_canceled(void *c)
{
	const bool was = S.canceled;

	(void)c;
	S.canceled = false;
	return was;
}

static bool p_gone(void *c)
{
	(void)c;
	return S.gone;
}

static void p_enter(void *c, bool entry)
{
	(void)c;
	(void)entry;
	FZ_CHECK(H.psoc.state == HL_PS_COUNTING, "a bridge opens after its warning");
}

static bool p_leave(void *c, bool raw)
{
	(void)c;
	return raw && S.psoc_ok;
}

static size_t p_read(void *c, uint8_t *buf, size_t max)
{
	const size_t n = S.psoc_waits < max ? S.psoc_waits : max;

	(void)c;
	memset(buf, 0x5A, n);
	S.psoc_waits -= n;
	return n;
}

static bool p_write(void *c, const uint8_t *b, size_t n)
{
	(void)c;
	(void)b;
	FZ_CHECK(n <= HL_PSOC_TX_MAX, "a message's bytes for the PSoC");
	return S.psoc_ok;
}

static uint32_t p_lost(void *c)
{
	(void)c;
	return S.lost;
}

static void p_reset(void *c)
{
	(void)c;
}

static void p_event(void *c, const uint8_t *payload, size_t n)
{
	(void)c;
	FZ_CHECK(n == 3u + HL_PSOC_REC && payload[0] == HL_PSOC_EVENT, "a PSoC event's record");
	FZ_CHECK(fz_get16(payload + 11) <= HL_PSOC_RING, "no more held than the ring has");
}

static const struct hl_ops ops = {
	.link_on = o_on, .approve_open = o_approve, .info = o_info, .root_ok = o_root_ok,
	.stat = o_stat, .list = o_list, .read = o_read, .hash = o_hash,
	.create = o_create, .write = o_write, .finish = o_finish, .abandon = o_abandon,
	.remove = o_remove, .mkdir = o_mkdir, .rename = o_rename, .run = o_run, .set = o_set,
	.no_hold = o_no_hold,
	.key_state = k_state, .key_offer = k_offer, .key_gen = k_gen,
	.key_challenge = k_challenge, .key_check = k_check,
	.ram_open = r_open, .ram_write = r_write, .ram_end = r_end, .ram_drop = r_drop,
	.now_ms = p_now, .psoc_warn = p_warn, .psoc_greeted = p_greeted,
	.psoc_canceled = p_canceled, .psoc_gone = p_gone, .psoc_enter = p_enter,
	.psoc_leave = p_leave, .psoc_read = p_read, .psoc_write = p_write,
	.psoc_lost = p_lost, .psoc_reset = p_reset, .psoc_reset_alone = p_reset,
	.psoc_event = p_event,
};

/* ---- the computer ---- */

static uint8_t status;		/* the last reply's */
static size_t reply_n;

/* A request as its frame carries it. right: its answer to a challenge is the
 * key's. */
static void request(const uint8_t *req, size_t n, bool right)
{
	const uint8_t before = H.session;
	uint8_t *r = fz_exact(req, n);

	op = n != 0 ? r[0] : 0xFFu;
	reply_n = hl_request(&H, r, n, out);
	free(r);
	FZ_CHECK(reply_n >= 3u && reply_n <= HL_PAYLOAD, "a reply fits its frame");
	status = out[2];
	FZ_CHECK(H.session != HL_S_APPROVED || before == HL_S_APPROVED,
		 "no request gives the hold's approval");
	FZ_CHECK(H.session != HL_S_TRUSTED || before == HL_S_TRUSTED ||
		 (op == HL_KEY_ANSWER && right), "only the key's answer is trusted");
	FZ_CHECK(H.session != HL_S_NO_HOLD || before == HL_S_NO_HOLD ||
		 (op == HL_APPROVE && S.dev && S.no_hold), "no hold only with its item on");
	FZ_CHECK(H.put.open == S.put_open, "the put's file is open while the put is");
	FZ_CHECK(S.ram_held == (H.ram.open || H.ram.ready),
		 "the image's memory is held while the image is");
}

static void sha(const uint8_t *p, size_t n, uint8_t d[32])
{
	br_sha256_context h;

	br_sha256_init(&h);
	br_sha256_update(&h, p, n);
	br_sha256_out(&h, d);
}

/* A file or an image sent whole: open, its pieces, end. */
static void send_whole(struct fz *f, bool ram)
{
	uint8_t req[2u + 36u + HL_PATH_MAX], piece[2u + 4u + HL_CHUNK];
	size_t pn = 0, n, k;
	const uint8_t *path = NULL, *body;

	if (!ram)
		path = fz_take(f, fz_u8(f) % (HL_PATH_MAX + 1u), &pn);
	body = fz_take(f, fz_u16(f) % 1500u, &n);
	req[0] = ram ? HL_RAM_OPEN : HL_PUT_OPEN;
	req[1] = 1;
	fz_put32(req + 2, (uint32_t)n);
	sha(body, n, req + 6);
	if (pn != 0)
		memcpy(req + 38, path, pn);
	request(req, 38u + pn, false);
	if (status != HL_OK)
		return;
	for (size_t at = 0; at < n; at += k) {
		k = n - at < HL_CHUNK ? n - at : HL_CHUNK;
		piece[0] = ram ? HL_RAM_DATA : HL_PUT_DATA;
		piece[1] = 2;
		fz_put32(piece + 2, (uint32_t)at);
		memcpy(piece + 6, body + at, k);
		request(piece, 6u + k, false);
		if (status != HL_OK)
			return;
	}
	req[0] = ram ? HL_RAM_END : HL_PUT_END;
	request(req, 2, false);
}

static void answer_challenge(void)
{
	uint8_t req[2u + HL_KEY_MAC_LEN] = { HL_KEY_CHALLENGE, 3 };
	uint8_t msg[HL_KEY_LABEL_LEN + HL_KEY_CHALLENGE_LEN];

	request(req, 2, false);
	if (reply_n != 5u + HL_KEY_CHALLENGE_LEN)
		return;
	memcpy(msg, HL_KEY_LABEL, HL_KEY_LABEL_LEN);
	memcpy(msg + HL_KEY_LABEL_LEN, out + 5, HL_KEY_CHALLENGE_LEN);
	wb_hmac_sha256(S.key, S.key_n, msg, sizeof msg, req + 2);
	req[0] = HL_KEY_ANSWER;
	request(req, sizeof req, true);
}

static void switches(uint8_t b)
{
	S.link = (b & 0x01u) != 0u;
	S.no_hold = (b & 0x02u) != 0u;
	S.dev = (b & 0x04u) != 0u;
	S.greeted = (b & 0x08u) != 0u;
	S.gone = (b & 0x10u) != 0u;
	S.screen = (b & 0x20u) != 0u;
	S.asks = (b & 0x40u) != 0u;
	S.psoc_ok = (b & 0x80u) != 0u;
}

static void job_moves(struct fz *f)
{
	char text[64];
	size_t n;
	const uint8_t *p;
	const uint8_t state = fz_u8(f), step = fz_u8(f);

	p = fz_take(f, state % sizeof text, &n);
	memcpy(text, p, n);
	text[n] = '\0';
	(void)hl_job_set(&H, state % 5u, step, step, 0, text);
	n = hl_event(&H, out);
	FZ_CHECK(n <= HL_PAYLOAD && n >= 10u && out[0] == HL_EVENT, "a job's event fits its frame");
}

static void step(struct fz *f)
{
	const uint8_t kind = fz_u8(f);
	const uint8_t *p;
	uint8_t b;
	size_t n;

	switch (kind % 16u) {
	case 6:
		send_whole(f, false);
		break;
	case 7:
		send_whole(f, true);
		break;
	case 8:
		answer_challenge();
		break;
	case 9:			/* the person answers the approval screen */
		b = fz_u8(f);
		hl_answer(&H, b % 4u < 2u ? HL_S_APPROVED : b % 4u == 2u ? HL_S_REFUSED :
									  HL_S_TIMEOUT);
		break;
	case 10:
		switches(fz_u8(f));
		break;
	case 11:
		S.ms += 100u * fz_u8(f);
		break;
	case 12:		/* the PSoC sends, some of it lost */
		b = fz_u8(f);
		S.psoc_waits += 16u * b;
		if (S.psoc_waits > PSOC_ROOM)
			S.psoc_waits = PSOC_ROOM;
		S.lost += b & 3u;
		S.canceled = (b & 0x40u) != 0u;
		break;
	case 13:		/* the offered key is saved, or the key forgotten */
		memcpy(S.key, S.offer, sizeof S.key);
		S.key_n = S.offer_n;
		S.offer_n = 0;
		S.key_gen++;
		break;
	case 14:
		job_moves(f);
		break;
	case 15:
		b = fz_u8(f);
		S.fail_in = 1u + b % 8u;
		S.fail_with = 1 + fz_u8(f) % (int)HL_E_NOT_OPEN;
		break;
	default:
		p = fz_take(f, fz_u8(f) % (HL_PAYLOAD + 1u), &n);
		request(p, n, false);
		break;
	}
	hl_poll(&H);
	FZ_CHECK(S.link || H.session == HL_S_NONE, "the session ends with the link");
	FZ_CHECK(H.put.open == S.put_open, "the put's file is open while the put is");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static bool made;
	static char long_name[8u + 255u + 1u] = "/yaffs2/";	/* no reply has room for it */
	struct fz f = { data, size };
	int i;

	if (!made) {
		for (i = 0; i < 126; i++)
			strcat(long_name, "\xC3\xA9");
		user_make();
		made = true;
	}
	memset(&S, 0, sizeof S);
	S.link = S.screen = S.asks = S.psoc_ok = S.user_root = true;
	S.writing = -1;
	S.key_gen = 1;
	mf_reset();
	(void)mf_add("/yaffs2", true);
	(void)mf_add("/yaffs2/logs", true);
	i = mf_add("/yaffs2/logs/boot.log", false);
	(void)mf_append(i, (const uint8_t *)"a log line\n", 11);
	(void)mf_add(long_name, false);
	user_reset();
	hl_init(&H, &ops);

	for (int k = 0; k < MAX_STEPS && f.n != 0; k++)
		step(&f);

	hl_end(&H);
	FZ_CHECK(!S.put_open && !S.ram_held, "nothing is left open at the session's end");
	FZ_CHECK(!hl_psoc_busy(&H) || H.psoc.state == HL_PS_RESETTING,
		 "the PSoC is given back at the session's end");
	return 0;
}
