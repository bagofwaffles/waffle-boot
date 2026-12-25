/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The front's panel bus (src/front/hw/lcd.c, built here for the host since
 * the front links it for the target only) on both devices: the bank's timing
 * before its enable and inside S-13c.003's floors; every pin's level before
 * its driver, RESET left alone (S-13c.001, S-13c.004); D/C and CS moved only
 * between write cycles that have ended, each byte of the processor's one
 * cycle followed by a sync (S-13c.002); the memory DMA's set-up register by
 * register, the destination first (S-13c.018); its state; and its stop, the
 * source first, bounded when a channel never reads idle.
 */
#include <string.h>

#include "support/check.h"
#include "support/fake_core.h"
#include "support/fake_mmr.h"

#include "front/hw/lcd.c"

#define A(n) (1u << (n))
#define BANK0 0x70000000u	/* SMC bank 0 (S-13c.001) */
#define SRC 20u			/* MDMA2 (S-13c.018) */
#define DST 21u

/* What the writes make of the pins and the bus. */
static struct {
	uint32_t out, dir, inen, fer_a, fer_b;	/* the port registers */
	unsigned bytes, violations;
	uint8_t sent[64];
	bool as_cmd[64];
	uint32_t dc;			/* D/C's bit */
	uint32_t run[2];		/* source, destination: RUN's value */
	bool stuck;			/* RUN stays after the disable */
} b;

static bool hook(void *ctx, enum fake_mmr_op op, unsigned width, wb_mmr_addr addr,
		 uint32_t *value)
{
	(void)ctx;
	if (op == FAKE_MMR_READ) {
		if (width != 32u)
			b.violations++;
		if (addr == DMA_STAT(SRC) || addr == DMA_STAT(DST))
			*value |= b.run[addr == DMA_STAT(DST)];
		return true;
	}
	if (op != FAKE_MMR_WRITE)
		return true;
	if (addr == BANK0) {
		if (width != 8u)
			b.violations++;		/* one write cycle a byte */
		/* CS low, RESET and RD high (S-13c.002) */
		if ((b.out & A(15)) || !(b.out & A(13)) || !(b.out & A(8)))
			b.violations++;
		if (b.bytes < sizeof b.sent) {
			b.sent[b.bytes] = (uint8_t)*value;
			b.as_cmd[b.bytes] = (b.out & b.dc) == 0u;
		}
		b.bytes++;
		return true;
	}
	if (width != 32u)
		b.violations++;
	if (addr == PORT_DATA_SET(WB_PORT_A) || addr == PORT_DATA_CLR(WB_PORT_A)) {
		b.out = addr == PORT_DATA_SET(WB_PORT_A) ? b.out | *value : b.out & ~*value;
	} else if (addr == PORT_DIR_SET(WB_PORT_A)) {
		b.dir |= *value;
	} else if (addr == PORT_DIR_CLR(WB_PORT_A)) {
		b.dir &= ~*value;
	} else if (addr == PORT_INEN_SET(WB_PORT_A)) {
		b.inen |= *value;
	} else if (addr == PORT_FER_SET(WB_PORT_A)) {
		b.fer_a |= *value;
	} else if (addr == PORT_FER_SET(WB_PORT_B)) {
		b.fer_b |= *value;
	} else if (addr == DMA_CFG(SRC) || addr == DMA_CFG(DST)) {
		const unsigned dst = addr == DMA_CFG(DST);

		if (*value & 1u)
			b.run[dst] = 2u << 8;
		else if (!b.stuck)
			b.run[dst] = 0u;
	} else if (addr == DMA_STAT(SRC) || addr == DMA_STAT(DST)) {
		fake_mmr_set(addr, fake_mmr_get(addr) & ~(*value & 7u));
		return false;
	}
	return true;
}

/* Writes to the bank are posted: a sync stands between a byte and whatever
 * is written next, a pin, a DMA register or the next byte. */
static bool ended(void)
{
	const struct fake_mmr_access *a = fake_mmr_log();
	bool posted = false;

	for (size_t i = 0; i < fake_mmr_count(); i++) {
		if (a[i].op == FAKE_MMR_SYNC) {
			posted = false;
		} else if (a[i].op == FAKE_MMR_WRITE) {
			if (posted)
				return false;
			posted = a[i].addr == BANK0;
		}
	}
	return !posted;
}

/* The place, from 1, of the first write of a value holding every bit of
 * bits to addr; 0 for none. */
static size_t wrote(wb_mmr_addr addr, uint32_t bits)
{
	const struct fake_mmr_access *a = fake_mmr_log();

	for (size_t i = 0; i < fake_mmr_count(); i++)
		if (a[i].op == FAKE_MMR_WRITE && a[i].addr == addr && (a[i].value & bits) == bits)
			return i + 1u;
	return 0u;
}

static const struct fr_panel_bus *start(const struct fr_dev *dev, unsigned dc_pin)
{
	const struct fr_panel_bus *p;

	fake_mmr_reset();
	fake_core_reset();
	memset(&b, 0, sizeof b);
	b.dc = A(dc_pin);
	b.out = A(8);		/* RESET as the strap or the first stage left it */
	fake_mmr_set_hook(hook, NULL);
	p = fr_hw_lcd_start(dev);
	return p;
}

static const struct {
	const struct fr_dev *dev;
	unsigned dc;		/* S-18.030 device.panel_dc */
} devs[] = { { &fr_dev_opxy, 5u }, { &fr_dev_op1f, 11u } };

/* S-13c.003's floors in the bank's timing at SCLK0 100 MHz (HRM SMC_B0TIM:
 * WST 2:0, WHT 6:4, WAT 13:8; SMC_B0ETIM: IT 14:12). */
static void test_timing(void)
{
	uint32_t tim, etim, wst, wht, wat, it;

	(void)start(&fr_dev_opxy, 5u);
	tim = fake_mmr_get(SMC0_B0TIM);
	etim = fake_mmr_get(SMC0_B0ETIM);
	wst = tim & 7u;
	wht = (tim >> 4) & 7u;
	wat = (tim >> 8) & 0x3Fu;
	it = (etim >> 12) & 7u;
	CHECK(wst >= 1u && wat >= 1u);
	CHECK(wat * 10u >= 15u);			/* tWRL */
	CHECK((wst + wat + wht + it) * 10u >= 66u);	/* tWC */
	CHECK((wst + wat) * 10u >= 15u);		/* tAST, tDST */
	CHECK(wht * 10u >= 15u);			/* tAHT, tDHT */
	CHECK(fake_mmr_get(SMC0_B0CTL) == 1u);		/* asynchronous SRAM, AMS0 */
	CHECK(((etim >> 16) & 0xFu) >= 2u);		/* PGWS: never 0 or 1 */
	/* the timing before the enable */
	CHECK(wrote(SMC0_B0TIM, 0u) != 0u && wrote(SMC0_B0ETIM, 0u) != 0u);
	CHECK(wrote(SMC0_B0TIM, 0u) < wrote(SMC0_B0CTL, 1u));
	CHECK(wrote(SMC0_B0ETIM, 0u) < wrote(SMC0_B0CTL, 1u));
}

static void test_pins(void)
{
	for (size_t i = 0; i < ARRAY_LEN(devs); i++) {
		const uint32_t outs = A(devs[i].dc) | A(13) | A(15);

		(void)start(devs[i].dev, devs[i].dc);
		/* D/C, RD and CS high before they are driven; nothing else is */
		CHECK(b.dir == outs && (b.out & outs) == outs);
		CHECK(wrote(PORT_DATA_SET(WB_PORT_A), outs) != 0u);
		CHECK(wrote(PORT_DATA_SET(WB_PORT_A), outs) <
		      wrote(PORT_DIR_SET(WB_PORT_A), outs));
		/* TE an input; D[7:0] and WR on the SMC, after its bank is set */
		CHECK(b.inen == A(7));
		CHECK(wrote(PORT_DIR_CLR(WB_PORT_A), A(7)) != 0u);
		CHECK(wrote(PORT_DIR_CLR(WB_PORT_A), A(7)) <
		      wrote(PORT_INEN_SET(WB_PORT_A), A(7)));
		CHECK(b.fer_b == 0xFFu && b.fer_a == A(14));
		CHECK(wrote(SMC0_B0CTL, 1u) < wrote(PORT_FER_SET(WB_PORT_A), A(14)));
		/* no byte, and RESET as it was (S-13c.004) */
		CHECK(b.bytes == 0u && (b.out & A(8)) != 0u);
		CHECK(fake_mmr_log()[fake_mmr_count() - 1u].op == FAKE_MMR_SYNC);
		CHECK(b.violations == 0u && fake_mmr_errors() == 0u);
	}
}

/* The level, then the driver, then a sync, so that the pulse's length is
 * counted from the pin's change. */
static void test_reset(void)
{
	const struct fr_panel_bus *p = start(&fr_dev_opxy, 5u);

	fake_mmr_clear_log();
	p->reset(p->ctx, false);
	CHECK((b.out & A(8)) == 0u && (b.dir & A(8)) != 0u);
	CHECK(wrote(PORT_DATA_CLR(WB_PORT_A), A(8)) != 0u);
	CHECK(wrote(PORT_DATA_CLR(WB_PORT_A), A(8)) < wrote(PORT_DIR_SET(WB_PORT_A), A(8)));
	CHECK(fake_mmr_log()[fake_mmr_count() - 1u].op == FAKE_MMR_SYNC);
	p->reset(p->ctx, true);
	CHECK((b.out & A(8)) != 0u);
	CHECK(b.violations == 0u);
}

/* Commands with D/C low, parameters with it high, each byte its own write
 * cycle of the bank, ended before D/C, CS or the next byte. */
static void test_bytes(void)
{
	static const uint8_t par[3] = { 0x00, 0x31, 0xFF };
	static const uint8_t want[7] = { 0x2A, 0x00, 0x31, 0xFF, 0x2C, 0x29, 0x31 };
	static const bool cmd[7] = { true, false, false, false, true, true, false };

	for (size_t i = 0; i < ARRAY_LEN(devs); i++) {
		const struct fr_panel_bus *p = start(devs[i].dev, devs[i].dc);

		p->select(p->ctx, true);
		CHECK((b.out & A(15)) == 0u);
		p->cmd(p->ctx, 0x2A);
		p->data(p->ctx, par, 3u);
		p->cmd(p->ctx, 0x2C);
		p->cmd(p->ctx, 0x29);
		p->data(p->ctx, par + 1, 1u);
		p->data(p->ctx, par, 0u);
		p->select(p->ctx, false);
		CHECK((b.out & A(15)) != 0u);
		CHECK(b.bytes == 7u);
		CHECK(memcmp(b.sent, want, 7) == 0 && memcmp(b.as_cmd, cmd, sizeof cmd) == 0);
		CHECK(ended());
		CHECK(b.violations == 0u);
	}
}

/* TE as the pin reads, port A's bit 7. */
static void test_te(void)
{
	const struct fr_panel_bus *p = start(&fr_dev_opxy, 5u);

	fake_mmr_set(PORT_DATA(WB_PORT_A), 0xFFFFFF7Fu);
	CHECK(!p->te(p->ctx));
	fake_mmr_set(PORT_DATA(WB_PORT_A), A(7));
	CHECK(p->te(p->ctx));
}

/*
 * The frame's memory DMA (HRM "Memory DMA", DMA_CFG): each channel's old
 * status cleared, its address, count and modify written, then its
 * configuration with the enable; the destination channel first, so that it
 * waits when the source starts. Destination: write to memory (bit 1), one
 * byte on both sides (PSIZE, MSIZE 0), stop flow, an interrupt flag at the
 * count's end (INT 1), the address fixed. Source: the same without the
 * direction and the flag, one byte forward.
 */
static void test_dma_start(void)
{
	static uint8_t frame[64];
	const uint32_t from = (uint32_t)(uintptr_t)frame;
	const struct fr_panel_bus *p = start(&fr_dev_opxy, 5u);
	const struct fake_mmr_access want[] = {
		FAKE_W32(DMA_STAT(DST), 7u), FAKE_W32(DMA_ADDRSTART(DST), BANK0),
		FAKE_W32(DMA_XCNT(DST), 215040u), FAKE_W32(DMA_XMOD(DST), 0u),
		FAKE_W32(DMA_CFG(DST), 0x00100003u),
		FAKE_W32(DMA_STAT(SRC), 7u), FAKE_W32(DMA_ADDRSTART(SRC), from),
		FAKE_W32(DMA_XCNT(SRC), 215040u), FAKE_W32(DMA_XMOD(SRC), 1u),
		FAKE_W32(DMA_CFG(SRC), 0x00000001u),
	};

	CHECK(DMA_CFG(SRC) == 0x200A2008u && DMA_CFG(DST) == 0x200A3008u);
	p->select(p->ctx, true);
	p->cmd(p->ctx, 0x2C);
	fake_mmr_clear_log();
	p->dma_start(p->ctx, frame, 215040u);
	{
		struct fake_mmr_access got[16];
		const size_t n = fake_mmr_writes(got, ARRAY_LEN(got));

		/* D/C high, then the channels */
		CHECK(n == ARRAY_LEN(want) + 1u);
		CHECK(got[0].addr == PORT_DATA_SET(WB_PORT_A) && got[0].value == A(5));
		for (size_t i = 0; i < ARRAY_LEN(want) && i + 1u < n; i++)
			CHECK(got[i + 1u].addr == want[i].addr &&
			      got[i + 1u].value == want[i].value && got[i + 1u].width == 32u);
	}
	CHECK(fake_mmr_log()[0].op == FAKE_MMR_SYNC);	/* the command's cycle ended */
	CHECK(fake_mmr_log()[fake_mmr_count() - 1u].op == FAKE_MMR_SYNC);
	CHECK(b.violations == 0u);
}

/* Done only when the destination says so and no longer runs. */
static void test_dma_state(void)
{
	static const uint8_t frame[4];
	const struct fr_panel_bus *p = start(&fr_dev_opxy, 5u);

	CHECK(p->dma_state(p->ctx) == FR_DMA_IDLE);	/* none started */
	p->select(p->ctx, true);
	p->dma_start(p->ctx, frame, sizeof frame);
	CHECK(p->dma_state(p->ctx) == FR_DMA_BUSY);
	fake_mmr_set(DMA_STAT(DST), 1u);		/* IRQDONE, still running */
	CHECK(p->dma_state(p->ctx) == FR_DMA_BUSY);
	b.run[0] = b.run[1] = 0u;
	CHECK(p->dma_state(p->ctx) == FR_DMA_IDLE);
	fake_mmr_set(DMA_STAT(DST), 0u);		/* stopped, no IRQDONE */
	CHECK(p->dma_state(p->ctx) == FR_DMA_BUSY);
	fake_mmr_set(DMA_STAT(DST), 2u);
	CHECK(p->dma_state(p->ctx) == FR_DMA_ERROR);
	fake_mmr_set(DMA_STAT(DST), 3u);
	CHECK(p->dma_state(p->ctx) == FR_DMA_ERROR);
}

/* Each channel disabled, waited idle and its status cleared, the source
 * before the destination; one that never reads idle costs 100 us and no
 * more, and is given up. */
static void test_dma_stop(void)
{
	static const uint8_t frame[4];
	const struct fr_panel_bus *p = start(&fr_dev_opxy, 5u);
	uint64_t t;

	p->select(p->ctx, true);
	p->dma_start(p->ctx, frame, sizeof frame);
	fake_mmr_set(DMA_STAT(DST), 3u);
	fake_mmr_clear_log();
	p->dma_stop(p->ctx);
	CHECK(b.run[0] == 0u && b.run[1] == 0u);
	CHECK((fake_mmr_get(DMA_STAT(DST)) & 7u) == 0u);
	{
		const struct fake_mmr_access want[] = {
			FAKE_W32(DMA_CFG(SRC), 0u), FAKE_W32(DMA_STAT(SRC), 7u),
			FAKE_W32(DMA_CFG(DST), 0u), FAKE_W32(DMA_STAT(DST), 7u),
		};

		CHECK(fake_mmr_expect_writes("stop", want, ARRAY_LEN(want)));
	}
	CHECK(p->dma_state(p->ctx) == FR_DMA_IDLE);

	p->dma_start(p->ctx, frame, sizeof frame);
	b.stuck = true;
	fake_core_set_cycle_step(400u);			/* 1 us a reading */
	t = fake_core_peek_cycles();
	p->dma_stop(p->ctx);
	t = fake_core_peek_cycles() - t;
	CHECK(t >= 2u * 100u * 400u && t < 2u * 110u * 400u);
	CHECK((fake_mmr_get(DMA_CFG(SRC)) & 1u) == 0u);
	CHECK((fake_mmr_get(DMA_CFG(DST)) & 1u) == 0u);
}

int main(void)
{
	RUN(test_timing);
	RUN(test_pins);
	RUN(test_reset);
	RUN(test_bytes);
	RUN(test_te);
	RUN(test_dma_start);
	RUN(test_dma_state);
	RUN(test_dma_stop);
	return check_summary("test_front_lcd");
}
