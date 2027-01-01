/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The mass-storage function (src/core/usb/msc_bot.c, msc_scsi.c) as a host
 * drives it, on a small disk in memory. The input is a list of steps: a whole
 * command as BOT 1.0 has the host run it, any CDB and any expected length,
 * with something happening in its data phase or not; a bulk OUT transfer as
 * sent; class requests, halts cleared, bus events; and the bootloader's side,
 * the disk offered or withdrawn, a block device that fails.
 *
 * Besides memory errors it checks that no command reaches outside the disk,
 * that each one ends in its CSW with its tag and a residue that fits what was
 * moved, that data read is the disk's and data a GOOD write took is on it,
 * and that the next CBW is expected after it.
 */
#include <stdbool.h>

#include "fuzz.h"

#include "waffle/boot/device.h"
#include "waffle/usb/msc.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_STEPS 100
#define BLOCKS 128u

static struct s10a_lu lu;
static struct s10a_bot bot;

/* ---- the disk ---- */

static uint8_t disk[BLOCKS * S10A_BLOCK];
static unsigned fail_in;	/* the disk access that fails, 0: none */
static bool failed;		/* one has, in this command */

static bool fails(void)
{
	if (fail_in == 0u || --fail_in != 0u)
		return false;
	failed = true;
	return true;
}

static int d_read(void *c, uint32_t lba, void *buf, uint32_t n)
{
	(void)c;
	FZ_CHECK(n != 0u && lba < BLOCKS && n <= BLOCKS - lba, "a read is inside the disk");
	if (fails())
		return -1;
	memcpy(buf, disk + (size_t)lba * S10A_BLOCK, (size_t)n * S10A_BLOCK);
	return 0;
}

static int d_write(void *c, uint32_t lba, const void *buf, uint32_t n)
{
	(void)c;
	FZ_CHECK(n != 0u && lba < BLOCKS && n <= BLOCKS - lba, "a write is inside the disk");
	FZ_CHECK(lu.offered, "nothing is stored on a withdrawn disk");
	if (fails())
		return -1;
	memcpy(disk + (size_t)lba * S10A_BLOCK, buf, (size_t)n * S10A_BLOCK);
	return 0;
}

static const struct wb_blockdev dev = { .n_sectors = BLOCKS, .read = d_read, .write = d_write };

/* ---- the two bulk endpoints ---- */

static struct {
	const uint8_t *in;
	uint8_t *out;
	uint32_t in_n, out_n;
	bool in_armed, out_armed, in_halted, out_halted;
} ep;

static bool xfer_in(void *c, const uint8_t *buf, uint32_t n)
{
	(void)c;
	FZ_CHECK(n != 0u && n <= S10A_BOT_BUF, "a transfer of a chunk at most");
	if (ep.in_halted || ep.in_armed)
		return false;
	ep.in = buf;
	ep.in_n = n;
	ep.in_armed = true;
	return true;
}

static bool xfer_out(void *c, uint8_t *buf, uint32_t n)
{
	(void)c;
	FZ_CHECK(n != 0u && n <= S10A_BOT_BUF, "a transfer of a chunk at most");
	if (ep.out_halted || ep.out_armed)
		return false;
	ep.out = buf;
	ep.out_n = n;
	ep.out_armed = true;
	return true;
}

static void stall_in(void *c)
{
	(void)c;
	ep.in_halted = true;
	ep.in_armed = false;
}

static void stall_out(void *c)
{
	(void)c;
	ep.out_halted = true;
	ep.out_armed = false;
}

static const struct s10a_bot_port port = {
	.xfer_in = xfer_in, .xfer_out = xfer_out, .stall_in = stall_in, .stall_out = stall_out,
};

/* ---- the host's transfers ---- */

/* CLEAR_FEATURE(ENDPOINT_HALT): it ends what was armed, too. */
static void clear_halt(bool in)
{
	if (in)
		ep.in_halted = ep.in_armed = false;
	else
		ep.out_halted = ep.out_armed = false;
	s10a_bot_clear_halt(&bot, in);
}

/* n bytes on bulk OUT: what is armed of them; false when none is. */
static bool send(const uint8_t *p, uint32_t n)
{
	if (ep.out_halted || !ep.out_armed)
		return false;
	if (n > ep.out_n)
		n = ep.out_n;
	if (n != 0u)
		memcpy(ep.out, p, n);
	ep.out_armed = false;
	s10a_bot_xfer_done(&bot, false, n);
	return true;
}

/* The transfer bulk IN has, into d (S10A_BOT_BUF bytes); 0 when it has none. */
static uint32_t take(uint8_t *d)
{
	const uint32_t n = ep.in_n;

	if (ep.in_halted || !ep.in_armed)
		return 0;
	memcpy(d, ep.in, n);
	ep.in_armed = false;
	s10a_bot_xfer_done(&bot, true, n);
	return n;
}

static void reset_recovery(void)
{
	uint8_t reply;

	FZ_CHECK(s10a_bot_class_request(&bot, 0x21, 0xFF, 0, 0, &reply), "the class's reset");
	clear_halt(true);
	clear_halt(false);
	FZ_CHECK(bot.state == S10A_BOT_CBW && ep.out_armed && !ep.in_halted,
		 "a CBW is expected after a reset recovery");
}

static void configured(void)
{
	memset(&ep, 0, sizeof ep);
	s10a_lu_select_configuration(&lu);
	s10a_bot_start(&bot);
}

/* What happens on the unit, or on the bus, at any time. True when the
 * command under way is abandoned. */
static bool event(uint8_t b)
{
	switch (b % 8u) {
	case 0:
	case 1:
		s10a_lu_offer(&lu);
		break;
	case 2:
		s10a_lu_withdraw(&lu, S10A_WITHDRAW_SCAN);
		break;
	case 3:
		s10a_lu_withdraw(&lu, S10A_WITHDRAW_OWN_WRITE);
		break;
	case 4:
	case 5:
		fail_in = 1u + (b >> 3) % 4u;
		break;
	case 6:
		s10a_bot_stop(&bot);
		s10a_lu_deconfigure(&lu);
		if ((b & 0x80u) != 0u)
			s10a_lu_bus_reset(&lu);
		configured();
		return true;
	default:
		reset_recovery();
		return true;
	}
	return false;
}

/* The blocks a READ or WRITE names; false for any other command. */
static bool blocks_of(const uint8_t *cdb, uint32_t *lba, uint32_t *n)
{
	const uint32_t be2 = (uint32_t)cdb[2] << 24 | (uint32_t)cdb[3] << 16 |
			     (uint32_t)cdb[4] << 8 | cdb[5];

	switch (cdb[0]) {
	case 0x08:
	case 0x0A:
		*lba = (uint32_t)(cdb[1] & 0x1Fu) << 16 | (uint32_t)cdb[2] << 8 | cdb[3];
		*n = cdb[4] != 0u ? cdb[4] : 256u;
		return true;
	case 0x28:
	case 0x2A:
		*lba = be2;
		*n = (uint32_t)cdb[7] << 8 | cdb[8];
		return true;
	case 0xA8:
	case 0xAA:
		*lba = be2;
		*n = (uint32_t)cdb[6] << 24 | (uint32_t)cdb[7] << 16 | (uint32_t)cdb[8] << 8 |
		     cdb[9];
		return true;
	default:
		return false;
	}
}

static const uint8_t group[8] = { 6, 10, 10, 1, 16, 12, 1, 1 };
static uint32_t tag;
static uint8_t out_data[256u * S10A_BLOCK];

/* A whole command (BOT 1.0 5.3, 6.7). */
static void command(struct fz *f)
{
	static uint8_t in[S10A_BOT_BUF];
	uint8_t cbw[S10A_BOT_CBW_LEN] = { 'U', 'S', 'B', 'C' };
	uint8_t *cdb = cbw + 15, csw[S10A_BOT_BUF];
	const uint8_t shape = fz_u8(f), when = fz_u8(f), what = fz_u8(f);
	uint32_t lba = 0, n = 0, len, moved = 0, chunk, k;
	const uint8_t *p;
	bool blocks, to_host, ends = false;
	size_t cn;

	p = fz_take(f, group[(f->n != 0 ? f->p[0] : 0u) >> 5], &cn);
	memcpy(cdb, p, cn);
	blocks = blocks_of(cdb, &lba, &n);
	to_host = (shape & 1u) != 0u;
	switch (shape >> 1 & 3u) {
	case 0:			/* as the command asks */
		to_host = cdb[0] != 0x0Au && cdb[0] != 0x2Au && cdb[0] != 0xAAu &&
			  cdb[0] != 0x15u && cdb[0] != 0x55u;
		len = blocks ? n * S10A_BLOCK : fz_u8(f);
		break;
	case 1:
		len = fz_u16(f);
		break;
	case 2:
		len = fz_u32(f);
		break;
	default:
		len = 0;
		break;
	}
	fz_put32(cbw + 4, ++tag);
	fz_put32(cbw + 8, len);
	cbw[12] = to_host ? 0x80u : 0u;
	cbw[14] = (shape & 8u) != 0u ? shape >> 4 : (uint8_t)cn;
	for (k = 0; k < sizeof out_data; k += 64u)
		fz_put32(out_data + k, tag * 0x01000193u + k);

	failed = false;
	FZ_CHECK(send(cbw, sizeof cbw), "a CBW is taken");
	for (chunk = 0; moved < len && !ends; chunk++) {
		/* the host ends its data early, or an event */
		if (when != 0u && chunk == when - 1u) {
			ends = !to_host && (what & 0xC0u) == 0xC0u;
			if (!ends && event(what))
				return;
		}
		if (to_host) {
			k = take(in);
			if (k == 0u)
				break;
			if (blocks)
				FZ_CHECK(memcmp(in, disk + (size_t)lba * S10A_BLOCK + moved, k) == 0,
					 "data read is the disk's");
		} else {
			k = len - moved < ep.out_n ? len - moved : ep.out_n;
			if (moved + k > sizeof out_data) {
				(void)event(7);		/* more than this host has */
				return;
			}
			if (ends)
				k = k * (what & 0x3Fu) / 64u;
			if (!send(out_data + moved, k))
				break;
		}
		moved += k;
		FZ_CHECK(moved <= len, "no more than the host expects");
	}
	if (ep.out_halted && !to_host && len != 0u)
		clear_halt(false);
	if (ep.in_halted)
		clear_halt(true);
	FZ_CHECK(take(csw) == S10A_BOT_CSW_LEN, "a command ends in its CSW");
	k = fz_get32(csw + 8);
	FZ_CHECK(memcmp(csw, "USBS", 4) == 0 && fz_get32(csw + 4) == tag && csw[12] <= 2u,
		 "a CSW for that CBW");
	FZ_CHECK(k <= len, "a residue of the length expected");
	if (csw[12] != 2u && (to_host || csw[12] == 0u))
		FZ_CHECK(k == len - moved, "and of what was not moved");
	if (ends && blocks && !to_host && moved != 0u && moved < len)
		FZ_CHECK(csw[12] != 0u, "a write whose host ended its data early fails");
	if (csw[12] == 1u)
		FZ_CHECK(lu.key != S10A_KEY_NONE && (failed || ends || lu.key != S10A_KEY_MEDIUM_ERROR),
			 "a failed command has its sense, a medium error for a failed or cut access");
	if (csw[12] == 0u && blocks && !to_host && moved >= S10A_BLOCK)
		FZ_CHECK(memcmp(disk + (size_t)lba * S10A_BLOCK, out_data,
				moved / S10A_BLOCK * S10A_BLOCK) == 0,
			 "the blocks a GOOD write took are on the disk");
	FZ_CHECK(bot.state == S10A_BOT_CBW && ep.out_armed, "the next CBW is expected");
}

static void step(struct fz *f)
{
	uint8_t d[S10A_BOT_BUF], reply, b;
	const uint8_t *p;
	size_t n;

	switch (fz_u8(f) % 8u) {
	case 0:			/* a transfer as sent, and the recovery from it */
		p = fz_take(f, fz_u16(f) % (S10A_BLOCK + 1u), &n);
		(void)send(p, (uint32_t)n);
		(void)take(d);
		if ((fz_u8(f) & 1u) != 0u)
			break;
		clear_halt(true);
		clear_halt(false);
		FZ_CHECK(!s10a_bot_reset_owed(&bot) || (ep.in_halted && ep.out_halted),
			 "halted until the class's reset");
		break;
	case 1:
		(void)event(fz_u8(f));
		break;
	case 2:			/* a class request as sent */
		b = fz_u8(f);
		(void)s10a_bot_class_request(&bot, (b & 1u) != 0u ? 0xA1 : 0x21, fz_u8(f),
					     (uint16_t)(b >> 4), (uint16_t)(b >> 1 & 7u), &reply);
		clear_halt(true);
		clear_halt(false);
		break;
	default:
		if (bot.state != S10A_BOT_CBW || !ep.out_armed || ep.in_armed || ep.in_halted)
			reset_recovery();
		command(f);
		break;
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fz f = { data, size };
	const uint8_t shape = fz_u8(&f);

	for (uint32_t i = 0; i < sizeof disk; i += 64u)
		fz_put32(disk + i, i * 0x9E3779B1u);
	fail_in = 0;
	tag = 0;
	s10a_lu_init(&lu, &dev, (shape & 1u) != 0u ? "AB123456" : "",
		     (shape & 2u) != 0u ? &wb_device_op1f : &wb_device_opxy);
	s10a_bot_init(&bot, &lu, &port);
	configured();
	if ((shape & 4u) == 0u)
		s10a_lu_offer(&lu);

	for (int k = 0; k < MAX_STEPS && f.n != 0; k++)
		step(&f);

	reset_recovery();
	return 0;
}
