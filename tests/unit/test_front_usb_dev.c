/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Recovery's USB driver (src/front/hw/usb.c, built here for the host since
 * the front links it for the target only), against a model of the
 * controller in peripheral mode and of the host behind it. The model does
 * what the HRM's register tables and transfer flows give (chapter 28,
 * "Control Transactions as a Peripheral", USB_EP0_CSR[n]_P,
 * USB_EP[n]_TXCSR_P, USB_EP[n]_RXCSR_P) and counts what they forbid: a
 * register at another width than its diagram's, a FIFO read past its packet
 * or written with one waiting, a flush or a packet size written at the wrong
 * time, a packet given up unread, a register the driver has no use for.
 *
 * Over it: the attach (S-13a.080, S-10a.030), the chapter 9 requests
 * (S-10a.021, S-10a.031 to .033), the address at the status stage's end, a
 * transfer the host gives up, the CDC requests, both bulk endpoints, and
 * the bus reset.
 */
#include <string.h>

#include "support/check.h"
#include "support/fake_core.h"
#include "support/fake_mmr.h"

#include "front/hw/usb.c"

#define NAK   (-1)
#define STALL (-2)
#define DEAD  (-3)		/* no answer: another address */
#define EPS   12u

struct ep {
	uint8_t tx[512], rx[512];
	unsigned ntx, nrx, rrx;		/* loaded; received; read */
	bool txrdy, rxrdy;
	bool tx_stall, rx_stall, tx_sent, rx_sent;
	bool ne;			/* NEFIFO still set after the packet went */
	unsigned tx_tgl, rx_tgl;	/* the device's data toggles */
	uint16_t txmaxp, rxmaxp;
	uint8_t txsz, rxsz;
	uint16_t txaddr, rxaddr;
};

static struct {
	struct ep ep[EPS];
	bool dataend, setupend;		/* endpoint 0 (index 0 holds the rest) */
	bool open;			/* a transfer with no DATAEND yet */
	uint8_t irq;
	uint16_t intrtx, intrrx;
	uint8_t index, faddr;
	bool hs_host;
	uint8_t host_addr;		/* the address the host uses */
	uint64_t us, phy_on, conn_on, conn_off;
	uint8_t late[8];		/* a SETUP that arrives inside a poll */
	bool late_armed, late_send;	/* at INTRTX's read; at a FIFO write */
	unsigned violations;
} m;

static void bad(const char *what, wb_mmr_addr addr)
{
	printf("  model: %s (register 0x%03x)\n", what, (unsigned)(addr - USB0_BASE));
	m.violations++;
}

static bool host_setup(const uint8_t s[8]);

/* The width in bits of each register the driver may use (HRM Table A-77
 * and the diagrams); 0 for any other. The FIFOs take 32, 16 and 8. */
static unsigned width_of(wb_mmr_addr a)
{
	const unsigned off = a - USB0_BASE;

	switch (off) {
	case 0x000: case 0x001: case 0x00A: case 0x00B: case 0x00E:
	case 0x062: case 0x063: case 0x394:
		return 8;
	case 0x002: case 0x004: case 0x006: case 0x008: case 0x064: case 0x066:
		return 16;
	default:
		break;
	}
	if (off >= 0x100u && off < 0x100u + 0x10u * EPS && (off & 0xFu) <= 8u && !(off & 1u))
		return 16;
	return 0;
}

static uint32_t fifo_pop(unsigned n, wb_mmr_addr addr, unsigned bytes)
{
	struct ep *e = &m.ep[n];
	uint32_t v = 0;

	for (unsigned i = 0; i < bytes; i++) {
		if (!e->rxrdy || e->rrx >= e->nrx) {
			bad("FIFO read past the packet", addr);
			return v;
		}
		v |= (uint32_t)e->rx[e->rrx++] << (8u * i);
	}
	return v;
}

static void fifo_push(unsigned n, wb_mmr_addr addr, unsigned bytes, uint32_t v)
{
	struct ep *e = &m.ep[n];
	const unsigned room = n == 0u ? 64u : 8u << (e->txsz & 0xFu);

	if (e->txrdy)
		bad("FIFO written with a packet waiting", addr);
	for (unsigned i = 0; i < bytes; i++) {
		if (e->ntx >= room || e->ntx >= sizeof e->tx) {
			bad("FIFO overrun", addr);
			return;
		}
		e->tx[e->ntx++] = (uint8_t)(v >> (8u * i));
	}
}

static uint32_t csr0_get(void)
{
	const struct ep *e = &m.ep[0];

	return (e->rxrdy ? 1u << 0 : 0u) | (e->txrdy ? 1u << 1 : 0u) |
	       (e->tx_sent ? 1u << 2 : 0u) | (m.dataend ? 1u << 3 : 0u) |
	       (m.setupend ? 1u << 4 : 0u) | (e->tx_stall ? 1u << 5 : 0u);
}

/* Table 28-28: RXPKTRDY and SENTSTALL R/W0C, TXPKTRDY and DATAEND R/W1S,
 * SPKTRDY clears RXPKTRDY and SSETUPEND clears SETUPEND. */
static void csr0_put(uint32_t v, wb_mmr_addr addr)
{
	struct ep *e = &m.ep[0];

	if (v & ~0x1FFu)
		bad("reserved bits written", addr);
	if (v & 1u << 8)
		bad("endpoint 0 flushed", addr);
	if (e->rxrdy && (v & 1u << 6)) {
		if (e->rrx != e->nrx && !(v & 1u << 5))
			bad("a packet released unread", addr);
		e->rxrdy = false;
	}
	if (e->rxrdy && !(v & 1u << 0)) {
		bad("a received packet given up", addr);
		e->rxrdy = false;
	}
	if (v & 1u << 7)
		m.setupend = false;
	if (!(v & 1u << 2))
		e->tx_sent = false;
	if (v & 1u << 5) {
		e->tx_stall = true;
		m.open = false;
	}
	if (v & 1u << 3) {
		m.dataend = true;
		m.open = false;
	}
	if (v & 1u << 1)
		e->txrdy = true;
}

/* Table 28-50. */
static void txcsr_put(struct ep *e, uint32_t v, wb_mmr_addr addr)
{
	if (v & 1u << 3) {
		if (!e->txrdy)
			bad("a transmit flush without TXPKTRDY", addr);
		e->txrdy = false;
		e->ntx = 0;
	}
	if (v & 1u << 6)
		e->tx_tgl = 0;
	e->tx_stall = (v & 1u << 4) != 0u;
	if (!(v & 1u << 5))
		e->tx_sent = false;
	if (v & 1u << 0)
		e->txrdy = true;
	if (v & ~0x7Fu)
		bad("reserved or unused bits written", addr);
}

/* Table 28-45. */
static void rxcsr_put(struct ep *e, uint32_t v, wb_mmr_addr addr)
{
	if (v & 1u << 4) {
		if (!e->rxrdy)
			bad("a receive flush without RXPKTRDY", addr);
		e->rxrdy = false;
	}
	if (!(v & 1u << 0) && e->rxrdy) {
		if (e->rrx != e->nrx && !(v & 1u << 5))
			bad("a packet released unread", addr);
		e->rxrdy = false;
	}
	if (v & 1u << 7)
		e->rx_tgl = 0;
	e->rx_stall = (v & 1u << 5) != 0u;
	if (!(v & 1u << 6))
		e->rx_sent = false;
	if (v & ~0xFFu)
		bad("unused bits written", addr);
}

static bool on_read(unsigned width, wb_mmr_addr addr, uint32_t *value)
{
	const unsigned off = addr - USB0_BASE;
	const struct ep *e;

	if (off >= 0x20u && off < 0x20u + 4u * EPS) {
		*value = fifo_pop((off - 0x20u) / 4u, addr, width / 8u);
		return true;
	}
	if (width_of(addr) != width) {
		bad("read at another width, or not the driver's", addr);
		return true;
	}
	switch (off) {
	case 0x000:
		*value = m.faddr;
		return true;
	case 0x002:
		*value = m.intrtx;		/* read clears */
		m.intrtx = 0;
		if (m.late_armed) {
			m.late_armed = false;
			(void)host_setup(m.late);
		}
		return true;
	case 0x004:
		*value = m.intrrx;
		m.intrrx = 0;
		return true;
	case 0x00A:
		*value = m.irq;
		m.irq = 0;
		return true;
	case 0x102:
		*value = csr0_get();
		return true;
	default:
		break;
	}
	if (off < 0x100u || off >= 0x100u + 0x10u * EPS)
		return true;
	e = &m.ep[(off - 0x100u) / 0x10u];
	switch (off & 0xFu) {
	case 0x0:
		*value = e->txmaxp;
		break;
	case 0x2:
		*value = (e->txrdy ? 3u : 0u) | (e->tx_stall ? 1u << 4 : 0u) |
			 (e->tx_sent ? 1u << 5 : 0u);
		if (e->ne)
			*value |= 1u << 1;
		break;
	case 0x4:
		*value = e->rxmaxp;
		break;
	case 0x6:
		*value = (e->rxrdy ? 3u : 0u) | (e->rx_stall ? 1u << 5 : 0u) |
			 (e->rx_sent ? 1u << 6 : 0u);
		break;
	default:
		*value = e->rxrdy ? e->nrx : 0u;
		break;
	}
	return true;
}

static bool on_write(unsigned width, wb_mmr_addr addr, uint32_t v)
{
	const unsigned off = addr - USB0_BASE;
	struct ep *e;

	if (off >= 0x20u && off < 0x20u + 4u * EPS) {
		if (m.late_send) {
			m.late_send = false;
			(void)host_setup(m.late);
		}
		fifo_push((off - 0x20u) / 4u, addr, width / 8u, v);
		return true;
	}
	if (width_of(addr) != width) {
		bad("written at another width, or not the driver's", addr);
		return true;
	}
	switch (off) {
	case 0x000:
		if (v > 127u)
			bad("an address over 127", addr);
		m.faddr = (uint8_t)v;
		return true;
	case 0x001:
		if ((v & 1u << 6) && !(fake_mmr_get(addr) & 1u << 6))
			m.conn_on = m.us;
		if (!(v & 1u << 6) && (fake_mmr_get(addr) & 1u << 6))
			m.conn_off = m.us;
		return true;
	case 0x002: case 0x004: case 0x00A:
		bad("a read-only register written", addr);
		return true;
	case 0x00E:
		m.index = (uint8_t)v;
		return true;
	case 0x062:
		m.ep[m.index % EPS].txsz = (uint8_t)v;
		return true;
	case 0x063:
		m.ep[m.index % EPS].rxsz = (uint8_t)v;
		return true;
	case 0x064:
		m.ep[m.index % EPS].txaddr = (uint16_t)v;
		return true;
	case 0x066:
		m.ep[m.index % EPS].rxaddr = (uint16_t)v;
		return true;
	case 0x102:
		csr0_put(v, addr);
		return true;
	case 0x394:
		if (v & 1u << 7)
			m.phy_on = m.us;
		return true;
	default:
		break;
	}
	if (off < 0x100u)
		return true;
	e = &m.ep[(off - 0x100u) / 0x10u];
	switch (off & 0xFu) {
	case 0x0:
		if (e->ntx != 0u)
			bad("TXMAXP written with data in the FIFO", addr);
		e->txmaxp = (uint16_t)v;
		break;
	case 0x2:
		txcsr_put(e, v, addr);
		break;
	case 0x4:
		e->rxmaxp = (uint16_t)v;
		break;
	case 0x6:
		rxcsr_put(e, v, addr);
		break;
	default:
		bad("a count written", addr);
		break;
	}
	return true;
}

static bool hook(void *ctx, enum fake_mmr_op op, unsigned width, wb_mmr_addr addr,
		 uint32_t *value)
{
	(void)ctx;
	if (addr < USB0_BASE || addr >= USB0_BASE + 0x1000u) {
		bad("outside the controller", addr);
		return true;
	}
	return op == FAKE_MMR_READ ? on_read(width, addr, value) :
				     on_write(width, addr, *value);
}

/* --- The host --------------------------------------------------------- */

static void poll(void)
{
	fake_mmr_clear_log();
	fr_usb_poll();
}

/* Bus reset (HRM "Reset in Peripheral Mode"): FADDR, INDEX, the FIFOs and
 * the control and status registers cleared, the interrupts enabled. */
static void host_reset(bool hs)
{
	const uint32_t pw = fake_mmr_get(USB0_POWER);

	memset(m.ep, 0, sizeof m.ep);
	m.dataend = m.setupend = m.open = false;
	m.faddr = m.index = 0;
	m.intrtx = m.intrrx = 0;
	fake_mmr_set(USB0_INTRTXE, 0xFFFu);
	fake_mmr_set(USB0_INTRRXE, 0xFFEu);
	fake_mmr_set(USB0_POWER, (pw & ~(1u << 4)) | (hs && (pw & 1u << 5) ? 1u << 4 : 0u));
	m.irq |= 1u << 2;
	m.host_addr = 0;
}

static bool host_setup(const uint8_t s[8])
{
	struct ep *e = &m.ep[0];

	if (m.faddr != m.host_addr)
		return false;
	if (m.open) {
		m.setupend = true;	/* before DATAEND: the FIFO is flushed */
		e->txrdy = false;
	}
	e->ntx = 0;
	m.dataend = false;
	m.open = true;
	e->tx_stall = false;		/* a SETUP ends a STALL (S-10a.033) */
	memcpy(e->rx, s, 8);
	e->nrx = 8;
	e->rrx = 0;
	e->rxrdy = true;
	m.intrtx |= 1u;
	return true;
}

static int stall0(void)
{
	m.ep[0].tx_stall = false;
	m.ep[0].tx_sent = true;
	m.intrtx |= 1u;
	return STALL;
}

static int host_in0(uint8_t *out)
{
	struct ep *e = &m.ep[0];
	const unsigned n = e->ntx;

	if (m.faddr != m.host_addr)
		return DEAD;
	if (e->tx_stall)
		return stall0();
	if (!e->txrdy)
		return NAK;
	memcpy(out, e->tx, n);
	e->txrdy = false;
	e->ntx = 0;
	m.intrtx |= 1u;
	return (int)n;
}

static int host_out0(const uint8_t *p, unsigned n)
{
	struct ep *e = &m.ep[0];

	if (m.faddr != m.host_addr)
		return DEAD;
	if (e->tx_stall)
		return stall0();
	if (e->rxrdy)
		return NAK;
	memcpy(e->rx, p, n);
	e->nrx = n;
	e->rrx = 0;
	e->rxrdy = true;
	m.intrtx |= 1u;
	return 0;
}

/* The status stage of a transfer: the controller's own, once DATAEND is
 * set and the last packet has gone; until then an IN is answered NAK. An
 * OUT before it ends the data stage early. */
static int host_status(bool in)
{
	if (m.faddr != m.host_addr)
		return DEAD;
	if (m.ep[0].tx_stall)
		return stall0();
	if (!m.dataend || m.ep[0].txrdy) {
		if (in)
			return NAK;
		m.setupend = true;
		m.ep[0].txrdy = false;
		m.ep[0].ntx = 0;
		m.open = false;
	}
	m.dataend = false;
	m.intrtx |= 1u;
	return 0;
}

/* A whole control transfer, as a host makes one, a poll after each stage's
 * packet. The bytes got or 0, or STALL, NAK, DEAD. */
static int control(const uint8_t s[8], const uint8_t *out, uint8_t *in)
{
	const unsigned len = (unsigned)s[6] | (unsigned)s[7] << 8;
	unsigned got = 0;
	int r;

	if (!host_setup(s))
		return DEAD;
	poll();
	if (s[0] & 0x80u) {
		do {
			r = host_in0(in + got);
			if (r < 0) {
				poll();
				return r;
			}
			got += (unsigned)r;
			poll();
		} while (r == 64 && got < len);
		r = host_status(false);
	} else {
		while (got < len) {
			const unsigned n = len - got < 64u ? len - got : 64u;

			r = host_out0(out + got, n);
			if (r < 0) {
				poll();
				return r;
			}
			got += n;
			poll();
		}
		r = host_status(true);
		got = 0;
	}
	if (r < 0) {
		poll();
		return r;
	}
	poll();
	return (int)got;
}

static int request(uint8_t rt, uint8_t rq, unsigned value, unsigned index, unsigned len,
		   uint8_t *in)
{
	const uint8_t s[8] = { rt, rq, (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)index,
			       (uint8_t)(index >> 8), (uint8_t)len, (uint8_t)(len >> 8) };
	static const uint8_t none[64];

	return control(s, none, in);
}

/* An IN or OUT token to a bulk endpoint, the host's toggle checked. */
static int bulk_in(unsigned *tgl, uint8_t *out)
{
	struct ep *e = &m.ep[9];
	const unsigned n = e->ntx;

	if (e->tx_stall) {
		e->tx_sent = true;		/* and the FIFO flushed */
		e->txrdy = false;
		e->ntx = 0;
		return STALL;
	}
	if (!e->txrdy)
		return NAK;
	if (n > e->txmaxp)
		bad("a packet over TXMAXP", USB0_EP_TXMAXP(9));
	CHECK(e->tx_tgl == *tgl);
	memcpy(out, e->tx, n);
	e->txrdy = false;
	e->ntx = 0;
	e->tx_tgl ^= 1u;
	*tgl ^= 1u;
	m.intrtx |= 1u << 9;
	return (int)n;
}

static int bulk_out(unsigned *tgl, const uint8_t *p, unsigned n)
{
	struct ep *e = &m.ep[10];

	if (e->rx_stall) {
		e->rx_sent = true;
		return STALL;
	}
	if (e->rxrdy)
		return NAK;
	CHECK(n <= e->rxmaxp && e->rx_tgl == *tgl);
	memcpy(e->rx, p, n);
	e->nrx = n;
	e->rrx = 0;
	e->rxrdy = true;
	e->rx_tgl ^= 1u;
	*tgl ^= 1u;
	m.intrrx |= 1u << 10;
	return 0;
}

/* --- The clock and the set-up ------------------------------------------- */

static uint64_t clk_now(void *ctx)
{
	(void)ctx;
	return m.us;
}

static void clk_delay(void *ctx, uint32_t us)
{
	(void)ctx;
	m.us += us;
}

static const struct fr_clock clk = { clk_now, clk_delay, NULL };

static void fresh(void)
{
	fake_mmr_reset();
	fake_core_reset();
	memset(&m, 0, sizeof m);
	m.us = 1000u;
	/* as an earlier stage may leave it: attached, SUSEN set */
	fake_mmr_set(USB0_POWER, 1u << 6 | 1u << 0);
	fake_mmr_set_hook(hook, NULL);
	fr_usb_device(&fr_dev_opxy);
	fr_usb_start(&clk);
}

/* Attached, reset by a host of this speed, at address 5. */
static void addressed(bool hs)
{
	fresh();
	host_reset(hs);
	poll();
	CHECK(request(0x00, 5, 5, 0, 0, NULL) == 0);
	m.host_addr = 5;
}

static void configured(bool hs)
{
	addressed(hs);
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
	CHECK(fr_usb_configured());
}

static bool clean(void)
{
	return m.violations == 0u && fake_mmr_errors() == 0u;
}

/* --- Tests ------------------------------------------------------------- */

/* S-10a.030, S-13a.080: the pull-up off for 5 ms, the PHY on for 5 ms
 * before the pull-up, high speed allowed no later than the pull-up; no old
 * flag left for the first poll; USB_PLL_OSC never written. */
static void test_attach(void)
{
	const struct fake_mmr_access *a;
	size_t i, irq = 0, up = 0;

	fresh();
	CHECK(m.conn_off == 1000u);
	CHECK(m.conn_on - m.conn_off >= 5000u && m.conn_on - m.phy_on >= 5000u);
	CHECK(fake_mmr_get(USB0_PHY_CTL) == 0x80u);
	CHECK(fake_mmr_get(USB0_POWER) == (1u << 6 | 1u << 5 | 1u << 0));
	CHECK(fake_mmr_get(USB0_INTRTXE) == 1u);	/* endpoint 0's flag */
	CHECK((fake_mmr_get(USB0_IEN) & 0x24u) == 0x24u);	/* reset, disconnect */
	a = fake_mmr_log();
	for (i = 0; i < fake_mmr_count(); i++) {
		if (a[i].op == FAKE_MMR_READ && a[i].addr == USB0_IRQ)
			irq = i + 1u;
		if (a[i].op == FAKE_MMR_WRITE && a[i].addr == USB0_POWER)
			up = i + 1u;		/* the last: the pull-up */
		CHECK(a[i].addr != USB0_PLL_OSC || a[i].op != FAKE_MMR_WRITE);
	}
	CHECK(irq != 0u && irq < up);
	CHECK(!fr_usb_configured() && fr_usb_ma() == 0u && fr_usb_serial.idle(NULL));
	CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"x", 1u) == 0u);
	CHECK(clean());
}

/* An enumeration as a host makes it, at both speeds. */
static void test_enumerate(void)
{
	for (unsigned hs = 0; hs < 2u; hs++) {
		uint8_t d[256], ref[128];

		fresh();
		host_reset(hs != 0u);
		poll();
		CHECK(fake_mmr_get(USB0_INTRTXE) == 1u);	/* written again */
		CHECK(request(0x80, 6, 0x0100, 0, 64, d) == 18);
		CHECK(fr_usb_desc_device(&fr_dev_opxy, ref, sizeof ref) == 18u &&
		      memcmp(d, ref, 18) == 0);
		CHECK(request(0x80, 6, 0x0100, 0, 8, d) == 8 && memcmp(d, ref, 8) == 0);
		CHECK(request(0x00, 5, 5, 0, 0, NULL) == 0);
		CHECK(m.faddr == 5u);
		CHECK(request(0x80, 6, 0x0100, 0, 18, d) == DEAD);	/* at address 0 */
		m.host_addr = 5;
		CHECK(request(0x80, 6, 0x0200, 0, 9, d) == 9 && d[2] == 67u);
		memset(d, 0xEE, sizeof d);
		CHECK(request(0x80, 6, 0x0200, 0, 255, d) == 67);	/* 64 + 3 */
		(void)fr_usb_desc_config(hs != 0u, ref, sizeof ref);
		CHECK(memcmp(d, ref, 67) == 0 && d[67] == 0xEE);
		CHECK(request(0x80, 6, 0x0200, 0, 64, d) == 64 && memcmp(d, ref, 64) == 0);
		CHECK(request(0x80, 6, 0x0302, 0x0409, 255, d) == 2 + 2 * 14);
		CHECK(request(0x80, 6, 0x0600, 0, 10, d) == 10 && d[1] == 6u);
		CHECK(request(0x80, 6, 0x0201, 0, 9, d) == STALL);
		CHECK(request(0x80, 6, 0x0309, 0, 9, d) == STALL);
		CHECK(request(0x80, 6, 0x0F00, 0, 5, d) == STALL);	/* BOS */
		/* the SETUP after a STALL is answered (S-10a.031) */
		CHECK(request(0x80, 8, 0, 0, 1, d) == 1 && d[0] == 0u);
		CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
		CHECK(request(0x80, 8, 0, 0, 1, d) == 1 && d[0] == 1u);
		CHECK(fr_usb_configured() && fr_usb_ma() == 500u);
		CHECK(clean());
	}
}

/* S-10a.021: the configuration as at the other speed, bDescriptorType 7. */
static void test_other_speed(void)
{
	for (unsigned hs = 0; hs < 2u; hs++) {
		uint8_t d[128], ref[128];

		addressed(hs != 0u);
		CHECK(request(0x80, 6, 0x0700, 0, 255, d) == 67);
		(void)fr_usb_desc_config(hs == 0u, ref, sizeof ref);
		ref[1] = 7u;
		CHECK(memcmp(d, ref, 67) == 0);
		CHECK(request(0x80, 6, 0x0700, 0, 9, d) == 9 && d[1] == 7u && d[2] == 67u);
		CHECK(request(0x80, 6, 0x0701, 0, 9, d) == STALL);
		/* the current speed's keeps its type */
		CHECK(request(0x80, 6, 0x0200, 0, 9, d) == 9 && d[1] == 2u);
		CHECK(clean());
	}
}

/* The configured endpoints: FIFO blocks that lie apart, past endpoint 0's
 * 64 bytes and inside the 16 KB, each no smaller than its packet, which is
 * the speed's (S-10a.021), at DATA0. */
static void test_endpoints(void)
{
	for (unsigned hs = 0; hs < 2u; hs++) {
		const unsigned bulk = hs ? 512u : 64u;
		unsigned lo[3], hi[3];

		configured(hs != 0u);
		CHECK(m.ep[1].txmaxp == 16u && m.ep[9].txmaxp == bulk && m.ep[10].rxmaxp == bulk);
		lo[0] = m.ep[1].txaddr * 8u;
		hi[0] = lo[0] + (8u << m.ep[1].txsz);
		lo[1] = m.ep[9].txaddr * 8u;
		hi[1] = lo[1] + (8u << m.ep[9].txsz);
		lo[2] = m.ep[10].rxaddr * 8u;
		hi[2] = lo[2] + (8u << m.ep[10].rxsz);
		CHECK(hi[0] - lo[0] >= 16u && hi[1] - lo[1] >= 512u && hi[2] - lo[2] >= 512u);
		for (unsigned i = 0; i < 3u; i++) {
			CHECK(lo[i] >= 64u && hi[i] <= 16384u);
			for (unsigned k = 0; k < i; k++)
				CHECK(hi[k] <= lo[i] || hi[i] <= lo[k]);
		}
		CHECK(clean());
	}
}

/* USB 2.0 9.4.6: the address holds from the end of SET_ADDRESS's status
 * stage, not before. */
static void test_address(void)
{
	static const uint8_t set[8] = { 0x00, 5, 9, 0, 0, 0, 0, 0 };

	addressed(true);
	CHECK(host_setup(set));
	poll();
	poll();				/* the host has not asked yet */
	CHECK(m.faddr == 5u);
	CHECK(host_status(true) == 0);	/* taken at the old address */
	CHECK(m.faddr == 5u);
	poll();
	CHECK(m.faddr == 9u);
	m.host_addr = 9;
	/* the next SETUP already there when the driver looks */
	{
		static const uint8_t two[8] = { 0x00, 5, 9, 0, 0, 0, 0, 0 };
		uint8_t d[8];

		CHECK(host_setup(two));
		poll();
		CHECK(host_status(true) == 0);
		CHECK(request(0x80, 8, 0, 0, 1, d) == 1);
		CHECK(m.faddr == 9u);
	}
	/* refused, and nothing kept: an address over 127, a data stage */
	CHECK(request(0x00, 5, 128, 0, 0, NULL) == STALL);
	CHECK(request(0x00, 9, 0, 0, 0, NULL) == 0);
	CHECK(m.faddr == 9u);
	/* back to the default state */
	CHECK(request(0x00, 5, 0, 0, 0, NULL) == 0 && m.faddr == 0u);
	CHECK(clean());
}

/* A status stage that did not complete: the address is not taken, then or
 * at a later request's end. */
static void test_address_given_up(void)
{
	static const uint8_t set[8] = { 0x00, 5, 9, 0, 0, 0, 0, 0 };
	uint8_t d[8];

	/* SETUPEND: the host gave the transfer up for a new SETUP */
	addressed(true);
	CHECK(host_setup(set));
	poll();
	m.dataend = false;
	m.open = true;			/* the DATAEND write came too late */
	CHECK(request(0x80, 8, 0, 0, 1, d) == 1);
	CHECK(m.faddr == 5u);
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
	CHECK(m.faddr == 5u);

	/* the same with nothing after it yet */
	CHECK(host_setup(set));
	poll();
	m.dataend = false;
	m.setupend = true;
	m.intrtx |= 1u;
	poll();
	CHECK(m.faddr == 5u);
	CHECK(request(0x80, 8, 0, 0, 1, d) == 1 && m.faddr == 5u);

	/* a new SETUP in place of the status stage, DATAEND set */
	CHECK(host_setup(set));
	poll();
	CHECK(m.dataend && !m.open);
	CHECK(request(0x80, 8, 0, 0, 1, d) == 1);
	CHECK(m.faddr == 5u);
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0 && m.faddr == 5u);

	/* the controller answered the status stage with a STALL */
	CHECK(host_setup(set));
	poll();
	m.dataend = false;
	(void)stall0();
	poll();
	CHECK(m.faddr == 5u);
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0 && m.faddr == 5u);
	CHECK(clean());
}

/* A SETUP that arrives between the driver's reading of the interrupt flags
 * and of the control register is served in that poll; its flag, read in the
 * next, is not the status stage's end. */
static void test_address_flag_race(void)
{
	static const uint8_t set[8] = { 0x00, 5, 9, 0, 0, 0, 0, 0 };

	addressed(true);
	memcpy(m.late, set, 8);
	m.late_armed = true;
	poll();
	CHECK(m.dataend);		/* served */
	poll();
	poll();
	CHECK(m.faddr == 5u);
	CHECK(host_status(true) == 0);
	poll();
	CHECK(m.faddr == 9u);
	CHECK(clean());
}

/* S-10a.030: SENTSTALL and SETUPEND cleared with a SETUP waiting keep it. */
static void test_setup_kept(void)
{
	static const uint8_t cfg[8] = { 0x80, 6, 0, 2, 0, 0, 255, 0 };
	static const uint8_t what[8] = { 0x80, 0x40, 0, 0, 0, 0, 1, 0 };
	static const uint8_t get[8] = { 0x80, 8, 0, 0, 0, 0, 1, 0 };
	uint8_t d[64];

	/* given up after the first packet of a data stage */
	addressed(true);
	CHECK(host_setup(cfg));
	poll();
	CHECK(host_in0(d) == 64);
	CHECK(control(get, NULL, d) == 1 && d[0] == 0u);
	/* given up by an early status stage */
	CHECK(host_setup(cfg));
	poll();
	CHECK(host_in0(d) == 64);
	CHECK(host_status(false) == 0);
	CHECK(control(get, NULL, d) == 1 && d[0] == 0u);
	/* a STALL taken and the next SETUP sent between two polls */
	CHECK(host_setup(what));
	poll();
	CHECK(host_in0(d) == STALL);
	CHECK(host_setup(get));
	poll();
	poll();
	CHECK(host_in0(d) == 1 && d[0] == 0u);
	poll();
	CHECK(host_status(false) == 0);
	poll();
	CHECK(clean());
	/* sent while the driver loads a reply's packet, a full or a last one */
	for (unsigned i = 0; i < 2u; i++) {
		addressed(true);
		memcpy(m.late, get, 8);
		CHECK(host_setup(i ? get : cfg));
		m.late_send = true;
		poll();
		CHECK(!m.late_send && m.ep[0].rxrdy);
		CHECK(clean());
	}
}

/* A packet that is no SETUP is refused, and the next SETUP answered. */
static void test_not_a_setup(void)
{
	uint8_t d[8] = { 0 };

	addressed(true);
	CHECK(host_out0(d, 3) == 0);
	poll();
	CHECK(host_in0(d) == STALL);
	poll();
	CHECK(request(0x80, 8, 0, 0, 1, d) == 1);
	CHECK(clean());
}

/* S-10a.031's table in the address and the configured state. */
static void test_requests(void)
{
	uint8_t d[8];

	addressed(true);
	CHECK(request(0x80, 0, 0, 0, 2, d) == 2 && (d[0] & ~1u) == 0u && d[1] == 0u);
	CHECK(request(0x81, 0, 0, 0, 2, d) == STALL);
	CHECK(request(0x82, 0, 0, 0x89, 2, d) == STALL);
	CHECK(request(0x82, 0, 0, 0, 2, d) == 2 && d[0] == 0u);
	CHECK(request(0x81, 10, 0, 0, 1, d) == STALL);
	CHECK(request(0x01, 11, 0, 0, 0, NULL) == STALL);
	CHECK(request(0x02, 3, 0, 0x89, 0, NULL) == STALL);
	CHECK(request(0x00, 9, 2, 0, 0, NULL) == STALL);
	CHECK(request(0x21, 0x22, 1, 0, 0, NULL) == STALL);
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
	CHECK(request(0x00, 9, 2, 0, 0, NULL) == STALL && fr_usb_configured());
	CHECK(request(0x80, 0, 0, 0, 2, d) == 2 && d[0] == 1u && d[1] == 0u);
	CHECK(request(0x81, 0, 0, 1, 2, d) == 2 && d[0] == 0u && d[1] == 0u);
	CHECK(request(0x81, 0, 0, 2, 2, d) == STALL);
	CHECK(request(0x81, 10, 0, 1, 1, d) == 1 && d[0] == 0u);
	CHECK(request(0x01, 11, 1, 1, 0, NULL) == STALL);
	CHECK(request(0x01, 11, 0, 2, 0, NULL) == STALL);
	CHECK(request(0x80, 12, 0, 0, 2, d) == STALL);		/* SYNCH_FRAME */
	CHECK(request(0xC0, 1, 0, 0, 2, d) == STALL);		/* vendor */
	CHECK(request(0x40, 1, 0, 0, 0, NULL) == STALL);
	CHECK(request(0xA0, 0x21, 0, 0, 7, d) == STALL);	/* class, to the device */
	/* SET_CONFIGURATION(0): the address state */
	CHECK(request(0x00, 9, 0, 0, 0, NULL) == 0 && !fr_usb_configured());
	CHECK(fr_usb_ma() == 0u && request(0x81, 0, 0, 0, 2, d) == STALL);
	CHECK(m.ep[9].txmaxp == 0u && m.ep[10].rxmaxp == 0u);
	CHECK(clean());
}

/* S-10a.060: the line coding both ways, its data stage, the line state. */
static void test_cdc(void)
{
	static const uint8_t set[8] = { 0x21, 0x20, 0, 0, 0, 0, 7, 0 };
	static const uint8_t lc[7] = { 0x80, 0x25, 0, 0, 1, 2, 7 };
	uint8_t d[8];

	configured(true);
	CHECK(control(set, lc, NULL) == 0);
	CHECK(request(0xA1, 0x21, 0, 0, 7, d) == 7 && memcmp(d, lc, 7) == 0);
	CHECK(request(0x21, 0x22, 3, 0, 0, NULL) == 0);
	CHECK(request(0x21, 0x23, 0, 0, 0, NULL) == 0);
	CHECK(request(0x21, 0x20, 0, 0, 65, NULL) == STALL);
	CHECK(request(0x21, 0x22, 3, 1, 0, NULL) == STALL);	/* not interface 0 */
	/* more data than wLength said: refused, the coding kept */
	{
		static const uint8_t junk[16] = { 9, 9, 9, 9, 9, 9, 9, 9, 9 };

		CHECK(host_setup(set));
		poll();
		CHECK(host_out0(junk, 9) == 0);
		poll();
		CHECK(host_status(true) == STALL);
		poll();
	}
	CHECK(request(0xA1, 0x21, 0, 0, 7, d) == 7 && memcmp(d, lc, 7) == 0);
	CHECK(clean());
}

static uint8_t pattern(unsigned i)
{
	return (uint8_t)(i * 7u + (i >> 8));
}

/* Bulk OUT: every length arrives whole and in order; a packet that does not
 * fit the ring waits in the FIFO, the host answered NAK, and loses nothing. */
static void test_bulk_out(void)
{
	for (unsigned hs = 0; hs < 2u; hs++) {
		const unsigned mps = hs ? 512u : 64u;
		static const unsigned lens[] = { 1, 2, 3, 4, 5, 63, 64, 512, 0, 7 };
		uint8_t p[512], q[4096];
		unsigned tgl = 0, sent = 0, got = 0, i, naks = 0;

		configured(hs != 0u);
		for (i = 0; i < ARRAY_LEN(lens); i++) {
			const unsigned n = lens[i] < mps ? lens[i] : mps;

			for (unsigned k = 0; k < n; k++)
				p[k] = pattern(sent + k);
			CHECK(bulk_out(&tgl, p, n) == 0);
			poll();
			sent += n;
		}
		got = (unsigned)fr_usb_serial.read(NULL, q, sizeof q);
		CHECK(got == sent);
		for (i = 0; i < got; i++)
			CHECK(q[i] == pattern(i));
		/* fill it */
		sent = 0;
		for (i = 0; i < 4096u / mps + 2u; i++) {
			for (unsigned k = 0; k < mps; k++)
				p[k] = pattern(sent + k);
			if (bulk_out(&tgl, p, mps) == NAK) {
				naks++;
				break;
			}
			poll();
			sent += mps;
		}
		CHECK(naks == 1u && sent == RING + mps && m.ep[10].rxrdy);
		got = (unsigned)fr_usb_serial.read(NULL, q, 100u);
		CHECK(got == 100u);
		while (got < sent) {
			const size_t n = fr_usb_serial.read(NULL, q + got, sizeof q - got);

			CHECK(n != 0u);
			if (n == 0u)
				break;
			got += (unsigned)n;
		}
		CHECK(got == sent);
		for (i = 0; i < got; i++)
			CHECK(q[i] == pattern(i));
		CHECK(clean());
	}
}

/* Bulk IN: packets of the speed's size, a shorter one at the end, and a
 * zero-length one after a last packet that was full. */
static void test_bulk_in(void)
{
	for (unsigned hs = 0; hs < 2u; hs++) {
		const int mps = hs ? 512 : 64;
		uint8_t p[1200], q[512];
		unsigned tgl = 0, got = 0;
		int r;

		for (unsigned i = 0; i < sizeof p; i++)
			p[i] = pattern(i);
		configured(hs != 0u);
		CHECK(bulk_in(&tgl, q) == NAK);
		CHECK(fr_usb_serial.write(NULL, p, 3u) == 3u);
		CHECK(!fr_usb_serial.idle(NULL));
		CHECK(bulk_in(&tgl, q) == 3 && memcmp(q, p, 3) == 0);
		poll();
		CHECK(bulk_in(&tgl, q) == NAK && fr_usb_serial.idle(NULL));
		/* a full packet, then nothing: the zero-length one */
		CHECK(fr_usb_serial.write(NULL, p, (size_t)mps) == (size_t)mps);
		CHECK(bulk_in(&tgl, q) == mps);
		CHECK(!fr_usb_serial.idle(NULL));
		poll();
		CHECK(bulk_in(&tgl, q) == 0);
		poll();
		CHECK(bulk_in(&tgl, q) == NAK && fr_usb_serial.idle(NULL));
		/* several */
		CHECK(fr_usb_serial.write(NULL, p, sizeof p) == sizeof p);
		do {
			r = bulk_in(&tgl, q);
			CHECK(r >= 0 && memcmp(q, p + got, (size_t)r) == 0);
			got += r > 0 ? (unsigned)r : 0u;
			poll();
		} while (r == mps);
		CHECK(got == sizeof p && fr_usb_serial.idle(NULL));
		CHECK(clean());
	}
	/* no more than the ring holds */
	{
		static uint8_t big[RING + 1024u];

		configured(true);
		CHECK(fr_usb_serial.write(NULL, big, sizeof big) == RING);
		CHECK(clean());
	}
}

/* S-10a.033: a halted endpoint answers STALL and GET_STATUS shows it; the
 * clear starts it at DATA0, with nothing of before. */
static void test_halt(void)
{
	uint8_t d[8], q[512];
	unsigned in = 0, out = 0;

	configured(true);
	CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"ab", 2u) == 2u);
	CHECK(bulk_in(&in, q) == 2 && in == 1u);
	CHECK(bulk_out(&out, (const uint8_t *)"cd", 2u) == 0 && out == 1u);
	poll();
	CHECK(request(0x02, 3, 0, 0x89, 0, NULL) == 0);
	CHECK(request(0x02, 3, 0, 0x0A, 0, NULL) == 0);
	CHECK(request(0x02, 3, 0, 0x81, 0, NULL) == 0);
	CHECK(request(0x82, 0, 0, 0x89, 2, d) == 2 && d[0] == 1u);
	CHECK(request(0x82, 0, 0, 0x0A, 2, d) == 2 && d[0] == 1u);
	CHECK(bulk_in(&in, q) == STALL && bulk_out(&out, q, 1u) == STALL);
	poll();
	CHECK(bulk_in(&in, q) == STALL && bulk_out(&out, q, 1u) == STALL);	/* still */
	CHECK(request(0x02, 1, 0, 0x89, 0, NULL) == 0);
	CHECK(request(0x02, 1, 0, 0x0A, 0, NULL) == 0);
	CHECK(request(0x82, 0, 0, 0x89, 2, d) == 2 && d[0] == 0u);
	in = out = 0;			/* DATA0 on both sides */
	CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"ef", 2u) == 2u);
	CHECK(bulk_in(&in, q) == 2 && memcmp(q, "ef", 2) == 0);
	CHECK(bulk_out(&out, (const uint8_t *)"gh", 2u) == 0);
	poll();
	CHECK(fr_usb_serial.read(NULL, q, sizeof q) == 4u && memcmp(q, "cdgh", 4) == 0);
	/* endpoint 0: accepted, never halted; one not there: STALL */
	CHECK(request(0x02, 3, 0, 0, 0, NULL) == 0);
	CHECK(request(0x82, 0, 0, 0, 2, d) == 2 && d[0] == 0u);
	CHECK(request(0x02, 3, 0, 0x83, 0, NULL) == STALL);
	CHECK(clean());
}

/* S-10a.032: the same configuration again, and SET_INTERFACE: the toggles
 * at DATA0, a waiting packet thrown away. */
static void test_reselect(void)
{
	uint8_t q[512];

	for (unsigned how = 0; how < 2u; how++) {
		unsigned in = 0, out = 0;

		configured(true);
		CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"ab", 2u) == 2u);
		CHECK(bulk_in(&in, q) == 2);
		CHECK(bulk_out(&out, (const uint8_t *)"cd", 2u) == 0);
		poll();
		CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"old", 3u) == 3u);
		CHECK(m.ep[9].txrdy);
		if (how == 0u)
			CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
		else
			CHECK(request(0x01, 11, 0, 1, 0, NULL) == 0);
		in = out = 0;
		CHECK(bulk_in(&in, q) == NAK && m.ep[9].txmaxp == 512u);
		CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"new", 3u) == 3u);
		CHECK(bulk_in(&in, q) == 3 && memcmp(q, "new", 3) == 0);
		CHECK(bulk_out(&out, (const uint8_t *)"ef", 2u) == 0);
		poll();
		CHECK(fr_usb_configured());
		CHECK(clean());
	}
}

/* NEFIFO alone is no reason to flush: FLUSHFIFO is for a packet that is
 * ready (HRM USB_EP[n]_TXCSR_P). */
static void test_flush(void)
{
	configured(true);
	m.ep[9].ne = true;
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
	CHECK(clean());
}

/* A bus reset, and a disconnect: address, configuration and data gone; the
 * next host starts from the default state, at its own speed. */
static void test_reset(void)
{
	uint8_t d[64];

	configured(true);
	CHECK(fr_usb_serial.write(NULL, (const uint8_t *)"ab", 2u) == 2u);
	host_reset(false);
	poll();
	CHECK(!fr_usb_configured() && fr_usb_serial.idle(NULL));
	CHECK(fake_mmr_get(USB0_INTRTXE) == 1u && fake_mmr_get(USB0_INTRRXE) == 0u);
	CHECK(request(0x80, 6, 0x0100, 0, 64, d) == 18);
	CHECK(request(0x00, 5, 7, 0, 0, NULL) == 0);
	m.host_addr = 7;
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0);
	CHECK(m.ep[9].txmaxp == 64u);
	/* in the middle of SET_ADDRESS: not taken after the reset */
	{
		static const uint8_t set[8] = { 0x00, 5, 9, 0, 0, 0, 0, 0 };

		CHECK(host_setup(set));
		poll();
		host_reset(true);
		poll();
		CHECK(request(0x80, 8, 0, 0, 1, d) == 1 && d[0] == 0u);
		CHECK(m.faddr == 0u);
	}
	CHECK(request(0x00, 9, 1, 0, 0, NULL) == 0 && fr_usb_configured());
	m.irq |= 1u << 5;		/* DISCON */
	poll();
	CHECK(!fr_usb_configured());
	CHECK(clean());
}

int main(void)
{
	RUN(test_attach);
	RUN(test_enumerate);
	RUN(test_other_speed);
	RUN(test_endpoints);
	RUN(test_address);
	RUN(test_address_given_up);
	RUN(test_address_flag_race);
	RUN(test_setup_kept);
	RUN(test_not_a_setup);
	RUN(test_requests);
	RUN(test_cdc);
	RUN(test_bulk_out);
	RUN(test_bulk_in);
	RUN(test_halt);
	RUN(test_reselect);
	RUN(test_flush);
	RUN(test_reset);
	return check_summary("test_front_usb_dev");
}
