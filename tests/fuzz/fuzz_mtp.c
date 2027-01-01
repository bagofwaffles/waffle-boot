/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The MTP responder (src/core/mtp/) at level W, and at level R, on a small
 * volume in memory. The input sets the listing's room, then is a list of
 * steps: bulk transfers as sent, whole transactions with their lengths and
 * transaction IDs right, a file sent after its ObjectInfo, a Cancel, a bus
 * reset, and failures of the volume.
 *
 * Besides memory errors it checks that a transaction gets one response, that
 * a data phase answered OK has the length its header states, that the volume
 * is asked for nothing but whole paths, and that after every change each
 * listed object is on the volume once, of its kind and size.
 */
#include <stdbool.h>

#include "fuzz.h"
#include "memfs.h"

#include "waffle/mtp/mtp.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_STEPS 120
#define MAX_OBJECTS 64u
#define POOL 4096u
#define NO_RESPONSE 0u

static struct s10b M;
static struct s10b_object objects[MAX_OBJECTS];
static uint8_t names[POOL];

static struct {
	bool level_w;
	size_t mps, cap;	/* bytes of each bulk IN transfer asked for */
	size_t first;		/* the first transfer of a data container, at most */
	uint32_t clock, tid;
	unsigned fail_in;	/* the change that fails, 0: none */
	enum s10b_result fail_with;
	uint64_t free_bytes;
	int writing;
	unsigned open;
	bool changed;		/* the volume or the session, since the last check */
	/* what the host has read since the last command */
	unsigned responses;
	uint16_t code;
	uint32_t data_len, data_got;
	bool in_data;
} S;

/* ---- the volume ---- */

static bool fails(void)
{
	return S.fail_in != 0u && --S.fail_in == 0u;
}

static void changes(void)
{
	FZ_CHECK(S.level_w, "level R changes nothing");
	S.changed = true;
}

static bool v_space(void *c, uint64_t *total, uint64_t *free_bytes)
{
	(void)c;
	*total = 1u << 20;
	*free_bytes = S.free_bytes;
	return true;
}

static void entry_of(int i, struct s10b_entry *e)
{
	e->kind = mf[i].dir ? S10B_KIND_DIR : S10B_KIND_FILE;
	e->size = mf[i].len;
	e->mtime = e->ctime = mf[i].mtime;
}

static bool v_list(void *c, const char *path, s10b_entry_fn fn, void *arg)
{
	(void)c;
	mf_path_ok(path);
	for (int i = 0; i < MF_NODES; i++) {
		const char *name = mf_child(i, path);
		struct s10b_entry e;

		if (name == NULL)
			continue;
		e.name = (const uint8_t *)name;
		e.name_len = strlen(name);
		entry_of(i, &e);
		fn(arg, &e);
	}
	return true;
}

static long v_read(void *c, const char *path, uint32_t off, uint8_t *buf, size_t n)
{
	const int i = mf_find(path);

	(void)c;
	if (i < 0 || mf[i].dir || (n != 0 && fails()))
		return -1;
	if (off >= mf[i].len)
		return 0;
	if (n > mf[i].len - off)
		n = mf[i].len - off;
	memcpy(buf, mf[i].data + off, n);
	return (long)n;
}

static bool v_stat(void *c, const char *path, struct s10b_entry *e)
{
	const int i = mf_find(path);

	(void)c;
	if (i < 0)
		return false;
	entry_of(i, e);
	return true;
}

static enum s10b_result v_mkdir(void *c, const char *path)
{
	(void)c;
	changes();
	if (fails())
		return S.fail_with;
	if (mf_find(path) >= 0)
		return S10B_V_EXISTS;
	return mf_add(path, true) >= 0 ? S10B_V_OK : S10B_V_FULL;
}

static enum s10b_result v_create(void *c, const char *path, int32_t *fd)
{
	(void)c;
	changes();
	FZ_CHECK(S.open == 0u, "one file is written at a time");
	if (fails())
		return S.fail_with;
	if (mf_find(path) >= 0)
		return S10B_V_EXISTS;
	S.writing = mf_add(path, false);
	if (S.writing < 0)
		return S10B_V_FULL;
	*fd = S.writing;
	S.open = 1;
	return S10B_V_OK;
}

static enum s10b_result v_write(void *c, int32_t fd, const uint8_t *p, size_t n)
{
	(void)c;
	FZ_CHECK(S.open == 1u && fd == S.writing, "a write has its file open");
	if (fails())
		return S.fail_with;
	return mf_append(fd, p, n) ? S10B_V_OK : S10B_V_FULL;
}

static enum s10b_result v_close(void *c, int32_t fd)
{
	(void)c;
	FZ_CHECK(S.open == 1u && fd == S.writing, "a close has its file open");
	S.open = 0;
	return fails() ? S.fail_with : S10B_V_OK;
}

/* A failed removal of a folder has taken what was listed last in it. */
static enum s10b_result v_remove(void *c, const char *path)
{
	(void)c;
	changes();
	FZ_CHECK(strcmp(path, "/") != 0, "never the root");
	if (fails()) {
		for (int i = MF_NODES; i-- > 0;)
			if (mf_under(i, path) && strcmp(mf[i].path, path) != 0) {
				char gone[MF_PATH];

				strcpy(gone, mf[i].path);
				mf_remove(gone);
				break;
			}
		return S.fail_with;
	}
	if (mf_find(path) < 0)
		return S10B_V_FAIL;
	mf_remove(path);
	return S10B_V_OK;
}

static enum s10b_result v_rename(void *c, const char *from, const char *to)
{
	(void)c;
	changes();
	FZ_CHECK(strncmp(to, from, strlen(from)) != 0 || to[strlen(from)] != '/',
		 "no folder is moved beneath itself");
	if (fails())
		return S.fail_with;
	if (mf_find(to) >= 0)
		return S10B_V_EXISTS;
	return mf_rename(from, to) ? S10B_V_OK : S10B_V_FAIL;
}

static enum s10b_result v_times(void *c, const char *path, uint32_t atime, uint32_t mtime)
{
	const int i = mf_find(path);

	(void)c;
	(void)atime;
	changes();
	if (i < 0 || fails())
		return S10B_V_FAIL;
	mf[i].mtime = mtime;
	return S10B_V_OK;
}

static void v_commit(void *c)
{
	(void)c;
	changes();
}

static const struct s10b_volume_ops volume = {
	.space = v_space, .list = v_list, .read = v_read, .stat = v_stat,
	.mkdir = v_mkdir, .create = v_create, .write = v_write, .close = v_close,
	.remove = v_remove, .rename = v_rename, .set_times = v_times, .commit = v_commit,
};

static unsigned d_battery(void *c)
{
	(void)c;
	return S.clock & 0xFFu;
}

static uint32_t d_clock_read(void *c)
{
	(void)c;
	return S.clock;
}

static void d_clock_write(void *c, uint32_t count)
{
	(void)c;
	S.clock = count;
}

static const struct s10b_device_ops device = {
	.battery = d_battery, .clock_read = d_clock_read, .clock_write = d_clock_write,
};

/* ---- the host ---- */

/* One bulk IN transfer's bytes: containers, one after another. */
static void took(const uint8_t *p, size_t n)
{
	if (S.in_data) {
		S.data_got += (uint32_t)n;
		FZ_CHECK(S.data_got <= S.data_len, "no more data than the header states");
		if (n == 0 || n % S.mps != 0 || S.data_got == S.data_len)
			S.in_data = false;
		return;
	}
	if (n == 0)
		return;			/* the data phase's zero-length packet */
	FZ_CHECK(n >= S10B_CONTAINER_HEADER, "a container has its header");
	if (fz_get16(p + 4) == 2u) {
		S.data_len = fz_get32(p);
		S.data_got = (uint32_t)n;
		S.in_data = S.data_got < S.data_len && n % S.mps == 0;
		FZ_CHECK(S.data_got <= S.data_len, "no more data than the header states");
		return;
	}
	FZ_CHECK(fz_get16(p + 4) == 3u && fz_get32(p) == n && n <= S10B_CONTAINER_HEADER + 20u,
		 "a response container");
	S.responses++;
	S.code = (uint16_t)fz_get16(p + 6);
	FZ_CHECK(S.code != S10B_OK || S.data_got == S.data_len,
		 "a data phase answered OK is whole");
}

static void drain(void)
{
	static uint8_t in[5u * 512u];
	uint8_t *buf = in + sizeof in - S.cap;	/* its end is the array's */
	size_t n = 0;

	while (s10b_tx(&M, buf, S.cap, &n)) {
		FZ_CHECK(n <= S.cap, "a transfer fits its buffer");
		took(buf, n);
	}
}

/* A container's bytes as the device arms its transfers, the first one of at
 * most `most` (0: as armed), answers read as they come. */
static void feed(const uint8_t *p, size_t n, size_t most)
{
	do {
		size_t k = s10b_rx_size(&M);
		uint8_t *t;

		FZ_CHECK(k != 0 && k % S.mps == 0, "a transfer is armed between answers");
		k = k < n ? k : n;
		if (most != 0 && k > most)
			k = most;
		most = 0;
		t = fz_exact(p, k);
		s10b_rx(&M, t, k);
		free(t);
		p += k;
		n -= k;
		drain();
	} while (n != 0);
}

static void header(uint8_t *p, size_t len, unsigned type, unsigned code)
{
	fz_put32(p, (uint32_t)len);
	fz_put16(p + 4, type);
	fz_put16(p + 6, code);
	fz_put32(p + 8, S.tid);
}

/* A whole transaction: its command, the data the operation takes (none of it
 * sent for one that takes none), its response. */
static uint16_t transact(unsigned code, const uint32_t *params, unsigned np, const uint8_t *d,
			 size_t dn)
{
	static uint8_t c[S10B_CONTAINER_HEADER + 65536u];

	if (s10b_busy(&M))
		s10b_cancel(&M);
	S.in_data = false;
	S.responses = 0;
	S.code = NO_RESPONSE;
	S.data_len = S.data_got = 0;
	S.tid++;
	header(c, S10B_CONTAINER_HEADER + 4u * np, 1, code);
	for (unsigned k = 0; k < np; k++)
		fz_put32(c + S10B_CONTAINER_HEADER + 4u * k, params[k]);
	feed(c, S10B_CONTAINER_HEADER + 4u * np, 0);
	if (s10b_busy(&M)) {
		FZ_CHECK(S.responses == 0u, "no response before the data phase");
		if (dn > sizeof c - S10B_CONTAINER_HEADER)
			dn = sizeof c - S10B_CONTAINER_HEADER;
		header(c, S10B_CONTAINER_HEADER + dn, 2, code);
		if (dn != 0)
			memcpy(c + S10B_CONTAINER_HEADER, d, dn);
		feed(c, S10B_CONTAINER_HEADER + dn, S.first);
	}
	FZ_CHECK(S.responses == 1u && !s10b_busy(&M), "one response a transaction");
	return S.code;
}

/* A handle, or one of the values that stand for none and for all. */
static uint32_t param(struct fz *f)
{
	const uint8_t b = fz_u8(f);

	if (b < 0xC0u)
		return b == 0u ? 0u : s10b_handle(b - 1u);
	switch (b & 7u) {
	case 0:
	case 1:
		return S10B_ALL;
	case 2:
	case 3:
		return S10B_STORAGE_ID;
	case 4:
		return 0x3000u + fz_u8(f);
	case 5:
		return 0xDC00u + fz_u8(f);
	case 6:
		return 0x5000u + fz_u8(f);
	default:
		return fz_u32(f);
	}
}

static const uint16_t codes[] = {
	0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009,
	0x100B, 0x100C, 0x100D, 0x100E, 0x1014, 0x1015, 0x1016, 0x1019, 0x101B,
	0x9801, 0x9802, 0x9803, 0x9804, 0x9805, 0x9810, 0x9811, 0x95C2,
};

static void any_operation(struct fz *f)
{
	const uint8_t b = fz_u8(f), shape = fz_u8(f);
	const unsigned code = b < 0xF0u ? codes[b % (sizeof codes / sizeof codes[0])] : fz_u16(f);
	const unsigned np = (shape & 7u) % 6u;
	uint32_t params[5] = { 0 };
	const uint8_t *d;
	size_t dn;

	for (unsigned k = 0; k < np; k++)
		params[k] = param(f);
	d = fz_take(f, (shape >> 3) == 31u ? fz_u16(f) : 2u * (shape >> 3), &dn);
	(void)transact(code, params, np, d, dn);
}

/* An MTP String of n units from the input: bytes as characters, 0xFF before
 * a whole unit. */
static size_t string(struct fz *f, uint8_t *out)
{
	const size_t n = fz_u8(f);
	size_t o = 1;

	for (size_t k = 0; k < n; k++, o += 2) {
		const uint8_t b = fz_u8(f);

		fz_put16(out + o, b == 0xFFu ? fz_u16(f) : b);
	}
	if (n != 0 && n < 255u) {
		fz_put16(out + o, 0);		/* its NUL, where there is room */
		o += 2;
		out[0] = (uint8_t)(n + 1u);
	} else {
		out[0] = (uint8_t)n;
	}
	return o;
}

/* SendObjectInfo and, when it is taken, SendObject with the bytes it
 * announced or with others. */
static void send_file(struct fz *f)
{
	static uint8_t body[16384];
	uint8_t info[52u + 3u * 513u] = { 0 };
	const uint8_t shape = fz_u8(f);
	const uint32_t size = (shape & 1u) != 0u ? fz_u16(f) % sizeof body : fz_u8(f);
	const uint32_t at[2] = { S10B_STORAGE_ID, param(f) };
	size_t n = 52;

	fz_put32(info, S10B_STORAGE_ID);
	fz_put16(info + 4, (shape & 2u) != 0u ? 0x3001u : 0x3000u);
	fz_put32(info + 8, size);
	n += string(f, info + n);
	n += string(f, info + n);
	n += string(f, info + n);
	if (transact(0x100C, at, 2, info, n) != S10B_OK || (shape & 2u) != 0u)
		return;
	memset(body, shape, sizeof body);
	(void)transact(0x100D, NULL, 0, body, (shape & 4u) != 0u ? size + fz_u8(f) : size);
}

static void rename_to(struct fz *f)
{
	const uint32_t p[2] = { param(f), 0xDC07u };
	uint8_t s[513];
	const size_t n = string(f, s);

	(void)transact(0x9804, p, 2, s, n);
}

/* What the engine lists is what the volume holds. */
static void listing_ok(void)
{
	static char paths[MAX_OBJECTS][MF_PATH];
	size_t live = 0;

	FZ_CHECK(M.n_objects <= M.cfg.max_objects && M.names_used <= M.cfg.names_size,
		 "the listing is inside its room");
	for (size_t i = 0; i < M.n_objects; i++) {
		size_t k = i, len = objects[i].path_len;
		char *path = paths[live];
		int at;

		if (objects[i].kind != S10B_KIND_FILE && objects[i].kind != S10B_KIND_DIR)
			continue;
		FZ_CHECK(len < S10B_PATH_MAX, "a path's length");
		path[len] = '\0';
		for (;;) {
			const struct s10b_object *o = &objects[k];

			FZ_CHECK(o->kind == S10B_KIND_DIR || k == i, "a listed folder above");
			FZ_CHECK(len >= o->name_len + 1u &&
				 o->name + o->name_len <= M.names_used, "a name in its path");
			len -= o->name_len;
			memcpy(path + len, names + o->name, o->name_len);
			path[--len] = '/';
			if (o->parent == 0u)
				break;
			k = o->parent - 1u;
			FZ_CHECK(k < M.n_objects, "a parent in the table");
		}
		FZ_CHECK(len == 0, "a path's length is its names'");
		at = mf_find(path);
		FZ_CHECK(at >= 0, "a listed object is on the volume");
		FZ_CHECK(mf[at].dir == (objects[i].kind == S10B_KIND_DIR), "of its kind");
		FZ_CHECK(mf[at].dir || mf[at].len == objects[i].size, "of its size");
		for (size_t j = 0; j < live; j++)
			FZ_CHECK(strcmp(paths[j], path) != 0, "and listed once");
		live++;
	}
}

static void step(struct fz *f)
{
	const uint32_t open[1] = { 1 };
	const uint8_t *p;
	uint8_t b;
	size_t n;

	switch (fz_u8(f) % 12u) {
	case 0:			/* transfers as sent */
		p = fz_take(f, fz_u16(f) % 1500u, &n);
		S.data_len = S.data_got = 0;
		S.in_data = false;
		feed(p, n, 0);
		break;
	case 1:
		send_file(f);
		break;
	case 2:
		rename_to(f);
		break;
	case 3:
		s10b_cancel(&M);
		if ((fz_u8(f) & 1u) != 0u)
			s10b_service(&M);
		break;
	case 4:			/* a bus event; the host opens its session again */
		b = fz_u8(f);
		S.mps = (b & 1u) != 0u ? 64 : 512;
		S.cap = S.mps * (1u + (b >> 1) % 5u);
		s10b_reset(&M, S.mps);
		if ((b & 0x80u) == 0u)
			(void)transact(0x1002, open, 1, NULL, 0);
		break;
	case 5:
		S.fail_in = 1u + fz_u8(f) % 6u;
		S.fail_with = (fz_u8(f) & 1u) != 0u ? S10B_V_FULL : S10B_V_FAIL;
		break;
	case 6:
		S.first = fz_u8(f);
		S.clock = fz_u32(f);
		S.free_bytes = fz_u16(f);
		break;
	default:
		any_operation(f);
		break;
	}
	if (!s10b_busy(&M)) {
		s10b_service(&M);
		FZ_CHECK(S.open == 0u, "no file is left open between transactions");
		if (M.session != 0u && S.changed)
			listing_ok();
		S.changed = M.session == 0u;
	}
}

static void fill_volume(bool deep)
{
	char path[64] = "";
	int i;

	mf_reset();
	(void)mf_add("/lost+found", true);
	(void)mf_add("/a", true);
	i = mf_add("/a/kick.wav", false);
	(void)mf_append(i, names, 1012);
	i = mf_add("/notes.txt", false);
	(void)mf_append(i, names, 500);		/* a container of one packet */
	(void)mf_add("/a/\xC3\xA9\xF0\x9F\x8E\xB9\xFF.aif", false);
	for (unsigned k = 0; deep && k < 10u; k++) {
		strcat(path, "/dir");
		(void)mf_add(path, true);
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fz f = { data, size };
	const uint8_t shape = fz_u8(&f), room = fz_u8(&f);
	const uint32_t session[1] = { 1 };
	const struct s10b_config cfg = {
		.level = (shape & 1u) != 0u ? S10B_LEVEL_R : S10B_LEVEL_W,
		.vol = &volume, .dev = &device,
		.manufacturer = "maker", .model = "OP-XY", .version = "1.0.0", .serial = "AB123456",
		.objects = objects, .max_objects = 8u + room % (MAX_OBJECTS - 7u),
		.names = names, .names_size = (shape & 2u) != 0u ? 300u + 4u * room : POOL,
	};

	memset(names, 0x11, sizeof names);
	memset(&S, 0, sizeof S);
	S.level_w = cfg.level == S10B_LEVEL_W;
	S.mps = (shape & 4u) != 0u ? 64 : 512;
	S.cap = S.mps;
	S.clock = 2719924224u;
	S.free_bytes = 65536;
	S.writing = -1;
	fill_volume((shape & 8u) != 0u);
	s10b_init(&M, &cfg);
	s10b_reset(&M, S.mps);
	(void)transact(0x1002, session, 1, NULL, 0);
	listing_ok();

	for (int k = 0; k < MAX_STEPS && f.n != 0; k++)
		step(&f);

	s10b_reset(&M, 512);
	s10b_service(&M);
	FZ_CHECK(S.open == 0u, "no file is left open after a bus event");
	return 0;
}
