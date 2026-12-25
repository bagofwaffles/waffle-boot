/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The front's side of the PSoC's link (src/front/hw/uart.c, built here for
 * the host since the front links it for the target only), against a model of
 * UART0: S-13b.070's one set-up, register by register and in order; bytes
 * received in order, each read once and only while UART_STAT.DR is set; a
 * full ring leaving the bytes in the controller; the line errors written
 * back 1 and the overruns counted; and the transmitter, a byte only into an
 * empty holding register.
 */
#include <string.h>

#include "support/check.h"
#include "support/fake_core.h"
#include "support/fake_mmr.h"

#include "front/hw/uart.c"

#define N 0u			/* S-13b.070: UART0 */
#define FIFO 8u			/* the model's receive FIFO */
#define ERRORS 0x1Eu		/* OE, PE, FE, BI (HRM UART_STAT) */

static struct {
	uint8_t line[1024];	/* bytes on the wire, oldest first */
	unsigned sent, taken;	/* arrived; read out of RBR */
	unsigned fed;		/* bytes put in line[] */
	unsigned lost;		/* arrived at a full FIFO */
	uint32_t errors;	/* the sticky bits of UART_STAT */
	uint8_t out[64];
	unsigned nout, room;	/* bytes THR takes before THRE stays 0 */
	bool shifting;		/* TEMT 0 */
	unsigned violations;
} u;

/* The wire's bytes into the FIFO: one arriving at a full FIFO is lost. */
static void arrive(void)
{
	while (u.sent < u.fed) {
		if (u.sent - u.taken == FIFO) {
			u.errors |= UART_STAT_OE;
			u.lost += u.fed - u.sent;
			u.fed = u.sent;
			return;
		}
		u.sent++;
	}
}

static bool hook(void *ctx, enum fake_mmr_op op, unsigned width, wb_mmr_addr addr,
		 uint32_t *value)
{
	(void)ctx;
	if (op != FAKE_MMR_READ && op != FAKE_MMR_WRITE)
		return true;
	if (width != 32u || addr < UART_BASE(N) || addr > UART_THR(N))
		u.violations++;
	if (op == FAKE_MMR_READ) {
		if (addr == UART_STAT(N)) {
			*value = u.errors | (u.sent != u.taken ? 1u : 0u) |
				 (u.nout < u.room ? 0x20u : 0u) | (u.shifting ? 0u : 0x80u);
		} else if (addr == UART_RBR(N)) {
			if (u.sent == u.taken)
				u.violations++;		/* nothing there */
			else
				*value = u.line[u.taken++];
		}
		return true;
	}
	if (addr == UART_STAT(N)) {
		u.errors &= ~*value;			/* W1C */
		if (*value & ~ERRORS)
			u.violations++;
	} else if (addr == UART_THR(N)) {
		if (u.nout >= u.room)
			u.violations++;			/* not empty */
		else if (u.nout < sizeof u.out)
			u.out[u.nout++] = (uint8_t)*value;
	}
	return true;
}

static void start(void)
{
	fake_mmr_reset();
	fake_core_reset();
	memset(&u, 0, sizeof u);
	u.room = sizeof u.out;
	fake_mmr_set_hook(hook, NULL);
	fr_hw_uart_start();
}

static void feed(const uint8_t *p, unsigned n)
{
	memcpy(u.line + u.fed, p, n);
	u.fed += n;
	arrive();
}

/* S-13b.070: UART0_CLK 0x80000064 (1 Mbaud from 100 MHz), UART0_CTL 0x301
 * (8N1, UART mode, no loopback, no flow control). The controller is off
 * while its clock and interrupt mask are set, and its old errors are
 * written back 1 once it is on. */
static void test_setup(void)
{
	const struct fake_mmr_access *a;
	size_t i, n, mask = 0, sync = 0;
	uint32_t masked = 0;
	const struct fake_mmr_access seq[] = {
		FAKE_W32(0x2005F004u, 0u),		/* UART0_CTL */
		FAKE_W32(0x2005F010u, 0x80000064u),	/* UART0_CLK */
		FAKE_W32(0x2005F004u, 0x00000301u),
		FAKE_W32(0x2005F008u, ERRORS),		/* UART0_STAT */
	};
	size_t k = 0;

	start();
	a = fake_mmr_log();
	n = fake_mmr_count();
	for (i = 0; i < n; i++) {
		if (a[i].op == FAKE_MMR_SYNC) {
			sync = i + 1u;
			continue;
		}
		CHECK(a[i].op == FAKE_MMR_WRITE);
		if (a[i].addr == 0x2005F01Cu) {		/* UART0_IMSK_CLR */
			CHECK(k == 1u || k == 2u);	/* off, then masked */
			masked |= a[i].value;
			mask++;
			continue;
		}
		CHECK(k < ARRAY_LEN(seq));
		if (k < ARRAY_LEN(seq))
			CHECK(a[i].addr == seq[k].addr && a[i].value == seq[k].value);
		k++;
	}
	CHECK(k == ARRAY_LEN(seq) && mask == 1u && sync == n);
	/* the front polls: neither buffer's nor the line status's interrupt */
	CHECK((masked & 0x7u) == 0x7u);
	CHECK(u.violations == 0u && fake_mmr_errors() == 0u);
}

/* Bytes in order, the FIFO emptied by one call, a read of what is there and
 * no more. */
static void test_receive(void)
{
	static const uint8_t in[FIFO] = { 0x00, 0xFF, 0x7E, 0x11, 0x22, 0x33, 0x80, 0x01 };
	uint8_t b[32];

	start();
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == 0u);
	feed(in, sizeof in);
	CHECK(fr_hw_psoc.read(NULL, b, 3u) == 3u && memcmp(b, in, 3) == 0);
	CHECK(u.taken == sizeof in);		/* the rest is in the ring */
	feed(in, 2u);
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == 7u);
	CHECK(memcmp(b, in + 3, 5) == 0 && memcmp(b + 5, in, 2) == 0);
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == 0u);
	/* fr_serve_hook's take alone keeps them too */
	feed(in, 4u);
	fr_hw_uart_take();
	feed(in + 4, 4u);
	fr_hw_uart_take();
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == 8u && memcmp(b, in, 8) == 0);
	CHECK(u.violations == 0u);
}

/* The ring wraps many times with no byte lost, doubled or out of order;
 * full, it leaves the bytes in the controller. */
static void test_ring(void)
{
	uint8_t b[RING + 32u], in[FIFO], next = 0, want = 0;
	unsigned i, held = 0;

	start();
	for (i = 0; i < 3u * RING / FIFO; i++) {
		for (unsigned k = 0; k < FIFO; k++)
			in[k] = next++;
		u.fed = u.sent = u.taken = 0;
		feed(in, FIFO);
		CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == FIFO);
		for (unsigned k = 0; k < FIFO; k++)
			CHECK(b[k] == want++);
	}
	for (i = 0; i < RING / FIFO; i++) {
		for (unsigned k = 0; k < FIFO; k++)
			in[k] = next++;
		u.fed = u.sent = u.taken = 0;
		feed(in, FIFO);
		fr_hw_uart_take();
		held += u.taken;
	}
	CHECK(held == RING);
	u.fed = u.sent = u.taken = 0;
	for (unsigned k = 0; k < FIFO; k++)
		in[k] = next++;
	feed(in, FIFO);
	fr_hw_uart_take();
	CHECK(u.taken == 0u);			/* no room: still there */
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == RING);
	for (i = 0; i < RING; i++)
		CHECK(b[i] == want++);
	CHECK(u.taken == FIFO);			/* taken once there is room */
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == FIFO);
	for (i = 0; i < FIFO; i++)
		CHECK(b[i] == want++);
	CHECK(u.violations == 0u);
}

/* Each error bit is written back 1, alone, and costs no byte; an overrun
 * is counted once for each read that finds it, the others are not. */
static void test_errors(void)
{
	static const uint32_t bits[] = { UART_STAT_PE, UART_STAT_FE, UART_STAT_BI, UART_STAT_OE };
	static const uint8_t in[2] = { 0x5A, 0xA5 };
	uint8_t b[32];
	uint32_t gap;
	uint16_t over;
	unsigned i;

	start();
	for (i = 0; i < ARRAY_LEN(bits); i++) {
		u.errors = bits[i];
		feed(in, 2u);
		fake_mmr_clear_log();
		CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == 2u && memcmp(b, in, 2) == 0);
		CHECK(u.errors == 0u);
		fr_hw_uart_report(&gap, &over);
		CHECK(over == (bits[i] == UART_STAT_OE ? 1u : 0u));
	}
	{
		uint8_t many[FIFO + 3u] = { 0 };

		feed(many, sizeof many);
	}
	CHECK(u.lost == 3u);
	CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == FIFO);
	fr_hw_uart_report(&gap, &over);
	CHECK(over == 2u);
	/* a fresh start of the link starts the counts again */
	fr_hw_uart_start();
	fr_hw_uart_report(&gap, &over);
	CHECK(over == 0u && gap == 0u);
	CHECK(u.violations == 0u);
}

/* The longest time between two reads of the receiver, in microseconds of
 * the 400 MHz counter. */
static void test_gap(void)
{
	uint32_t gap;
	uint16_t over;

	start();
	fr_hw_uart_take();
	fake_core_set_cycles(fake_core_peek_cycles() + 1500u * 400u);
	fr_hw_uart_take();
	fake_core_set_cycles(fake_core_peek_cycles() + 300u * 400u);
	fr_hw_uart_take();
	fr_hw_uart_report(&gap, &over);
	CHECK(gap >= 1500u && gap <= 1501u);
}

/* A byte goes only into an empty holding register, and none is dropped: the
 * count says how many went. Idle is TEMT. */
static void test_transmit(void)
{
	static const uint8_t p[24] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
				       17, 18, 19, 20, 21, 22, 23, 24 };
	size_t done;

	start();
	u.room = 5u;
	done = fr_hw_psoc.write(NULL, p, sizeof p);
	CHECK(done == 5u && u.nout == 5u);
	CHECK(fr_hw_psoc.write(NULL, p + done, sizeof p - done) == 0u);
	u.room = sizeof u.out;
	while (done < sizeof p) {
		const size_t n = fr_hw_psoc.write(NULL, p + done, sizeof p - done);

		CHECK(n != 0u);
		if (n == 0u)
			break;
		done += n;
	}
	CHECK(u.nout == sizeof p && memcmp(u.out, p, sizeof p) == 0);
	u.shifting = true;
	CHECK(!fr_hw_psoc.idle(NULL));
	u.shifting = false;
	CHECK(fr_hw_psoc.idle(NULL));
	CHECK(u.violations == 0u);
	/* bytes that arrive while it writes and waits are kept */
	feed(p, 6u);
	(void)fr_hw_psoc.write(NULL, p, 1u);
	feed(p + 6, 6u);
	(void)fr_hw_psoc.idle(NULL);
	{
		uint8_t b[32];

		CHECK(fr_hw_psoc.read(NULL, b, sizeof b) == 12u && memcmp(b, p, 12) == 0);
	}
	CHECK(u.lost == 0u);
}

int main(void)
{
	RUN(test_setup);
	RUN(test_receive);
	RUN(test_ring);
	RUN(test_errors);
	RUN(test_gap);
	RUN(test_transmit);
	return check_summary("test_front_uart");
}
