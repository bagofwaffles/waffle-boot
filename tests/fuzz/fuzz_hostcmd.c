/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The host commands (src/core/host/commands.c, sysex.c, text.c) as a computer
 * sends them: S-06 frames on a link, and USB MIDI event packets, whose SysEx
 * messages are TE requests, the identity request or S-06 frames carried. The
 * input chooses the device, then is a list of steps: a frame, packets as
 * sent, a message, a TE request or a carried frame packed as its form asks, a
 * long request, and what the unit answers by (the host link's consent, the
 * upgrade option, a transfer that fails).
 *
 * Besides memory errors it checks that nothing a host may not do without the
 * unit's consent is done without it, that a transfer's bytes and its end come
 * between its start and its end, and that every answer fits its frame or its
 * message and is one a receiver takes.
 */
#include <stdbool.h>

#include "fuzz.h"

#include "waffle/boot/device.h"
#include "waffle/host/commands.h"
#include "waffle/host/sysex.h"
#include "waffle/link/frame.h"
#include "waffle/link/rx.h"
#include "waffle/util/crc.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_STEPS 120
#define CARRIED 64		/* frames one carrier message can bring */

static struct s10c_host host;
static const struct wb_device *dev;
static struct s10c_midi_rx from_host, to_host;
static struct s06_rx midi;

static struct {
	enum s10c_gate gate;
	enum s10c_link link;		/* the link of the message being served */
	bool option, cdc_open, start_ok, append_ok, otp_ok, big;
	enum s10c_continue cont;
	enum s11_outcome_kind outcome;
	bool transfer;
	struct s06_frame carried[CARRIED];
	unsigned n_carried;
} S;

/* ---- what is checked of every op ---- */

static void guarded(void)
{
	FZ_CHECK(S.gate == S10C_GATE_OK || S.link == S10C_LINK_PSOC,
		 "nothing is done for a host without the unit's consent");
}

static void o_send_frame(void *c, enum s10c_link link, uint8_t route, uint8_t id,
			 const uint8_t *p, size_t n)
{
	uint8_t wire[S06_MAX_WIRE];

	(void)c;
	FZ_CHECK(link != S10C_LINK_CDC || S.cdc_open, "nothing goes to a closed port");
	FZ_CHECK(s06_frame_encode(route, 0, id, p, n, wire_crc8_frame, wire) == n + 7u,
		 "an answer fits its frame");
}

/* A packet of an answer, as the host's side takes it. */
static void one_packet(void *c, const uint8_t packet[4])
{
	size_t *whole = c;
	const size_t n = s10c_midi_rx_packet(&to_host, packet);

	FZ_CHECK(*whole == 0u, "a message ends with its last packet");
	*whole = n;
}

static void o_send_sysex(void *c, const uint8_t *m, size_t n)
{
	size_t whole = 0;

	(void)c;
	FZ_CHECK(n >= 6u && n <= S10C_SYSEX_MAX_SENT, "an answer fits its message");
	FZ_CHECK(m[0] == 0xF0u && m[n - 1u] == 0xF7u, "a SysEx message");
	/* but for a TE reply's command, the byte the request had there */
	for (size_t i = 1; i + 1u < n; i++)
		FZ_CHECK(m[i] < 0x80u || (i == 8u && m[5] == 0x40u), "of 7-bit bytes");
	s10c_usbmidi_send(m, n, one_packet, &whole);
	FZ_CHECK(whole == n && memcmp(to_host.buf, m, n) == 0, "that its packets give back");
}

static bool o_cdc_open(void *c)
{
	(void)c;
	return S.cdc_open;
}

static void o_cdc_restart(void *c)
{
	(void)c;
}

static void o_rx_restart(void *c)
{
	(void)c;
	s06_rx_reset(&midi);
}

/* The carried stream's frames, served once the message has been. */
static void o_rx_feed(void *c, const uint8_t *p, size_t n)
{
	(void)c;
	FZ_CHECK(n <= S10C_CARRIER_MAX_RX, "a carrier's stream bytes");
	for (size_t i = 0; i < n; i++) {
		struct s06_frame *f = &S.carried[S.n_carried];

		if (s06_rx_byte(&midi, p[i], wire_crc8_frame) != S06_RX_DELIVER ||
		    S.n_carried == CARRIED)
			continue;
		f->route = midi.buf[0];
		f->id = midi.buf[2];
		f->len = midi.buf[3];
		memcpy(f->payload, midi.buf + S06_HEADER, f->len);
		S.n_carried++;
	}
}

static bool o_option(void *c)
{
	(void)c;
	return S.option;
}

static void o_info(void *c, struct s10c_info *v)
{
	const uint16_t k = S.big ? 0xFFFFu : 1u;

	(void)c;
	memset(v, S.big ? 0xFF : 0, sizeof *v);
	memcpy(v->serial, "AB123456", 8);
	v->serial_len = S.big ? 255u : 8u;
	v->dsp_ok = S.otp_ok;
	memset(v->dsp_otp, 'Z', sizeof v->dsp_otp);
	v->sku = S.big ? 0xFFFFFFFFu : 7u;
	v->sw = v->bl = v->os = (struct s11_version){ k, k, k, k };
}

static bool o_metadata(void *c, const struct s10c_setmeta *m)
{
	(void)c;
	guarded();
	FZ_CHECK(S.option, "metadata is written with the option on");
	FZ_CHECK(!m->has_serial || m->serial_len <= sizeof m->serial, "a serial's length");
	FZ_CHECK(!m->has_factory || wb_has(dev, WB_F_FACTORY_WORD), "a key of the device's");
	return S.append_ok;
}

static bool o_fsn(void *c, uint32_t words[4])
{
	(void)c;
	words[0] = words[3] = 0x33221100u;
	return S.otp_ok;
}

static void o_log_config(void *c, const uint8_t *p, size_t n)
{
	(void)c;
	(void)p;
	(void)n;
	guarded();
}

static void o_log_relay(void *c, uint8_t id, const uint8_t *p, size_t n)
{
	(void)c;
	(void)p;
	(void)n;
	FZ_CHECK(id == 3u || id == 4u, "a log line");
}

static void o_restart(void *c)
{
	(void)c;
	guarded();
}

static void o_restart_mode(void *c, bool has, uint8_t mode)
{
	(void)c;
	(void)has;
	(void)mode;
	guarded();
}

static void o_screen(void *c, uint32_t total)
{
	(void)c;
	(void)total;
	guarded();
}

static void o_refused(void *c, enum s11_reason why)
{
	(void)c;
	(void)why;
	guarded();
}

static bool o_start(void *c)
{
	(void)c;
	guarded();
	FZ_CHECK(!S.transfer, "the transfer before is ended first");
	S.transfer = S.start_ok;
	return S.start_ok;
}

static bool o_append(void *c, const uint8_t *p, size_t n)
{
	(void)c;
	(void)p;
	guarded();
	FZ_CHECK(S.transfer, "bytes of a transfer that has started");
	FZ_CHECK(n <= S10C_TE_MAX_PAYLOAD, "a chunk's length");
	return S.append_ok;
}

static void o_discard(void *c)
{
	(void)c;
	FZ_CHECK(S.transfer, "a transfer to discard");
	S.transfer = false;
}

static void o_submit(void *c, enum s10c_source source, struct s11_outcome *o)
{
	(void)c;
	(void)source;
	guarded();
	FZ_CHECK(S.transfer, "a transfer to submit");
	S.transfer = false;
	s10c_host_progress(&host, 1, 3, S10C_LABEL_EXTRACTING);
	memset(o, 0, sizeof *o);
	o->kind = S.outcome;
	o->reason = S11_REASON_HASH;
	o->step = 3;
}

static void o_offer(void *c)
{
	(void)c;
}

static enum s10c_continue o_cont_check(void *c)
{
	(void)c;
	return S.cont;
}

static void o_continue(void *c, enum s10c_link link)
{
	(void)c;
	guarded();
	FZ_CHECK(link == S.link && S.cont == S10C_CONT_GO && !S.transfer,
		 "the OS starts from where it may");
}

static enum s10c_gate o_gate(void *c, enum s10c_link link)
{
	(void)c;
	FZ_CHECK(link == S.link && link != S10C_LINK_PSOC, "the consent asked for is that link's");
	return S.gate;
}

static const struct s10c_ops ops = {
	.send_frame = o_send_frame, .send_sysex = o_send_sysex, .cdc_open = o_cdc_open,
	.cdc_rx_restart = o_cdc_restart, .midi_rx_restart = o_rx_restart,
	.midi_rx_feed = o_rx_feed, .option_on = o_option, .read_info = o_info,
	.write_metadata = o_metadata, .read_fsn = o_fsn, .log_config = o_log_config,
	.log_relay = o_log_relay, .reboot_os = o_restart, .reboot_mode = o_restart_mode,
	.reboot_after_dfu = o_restart, .upgrade_screen = o_screen, .begin_refused = o_refused,
	.transfer_start = o_start, .transfer_append = o_append, .transfer_discard = o_discard,
	.transfer_submit = o_submit, .ramdisk_offer = o_offer, .continue_check = o_cont_check,
	.continue_os = o_continue, .gate = o_gate,
};

/* ---- the computer ---- */

static void frame(enum s10c_link link, uint8_t route, uint8_t id, const uint8_t *p, size_t n)
{
	uint8_t *d = fz_exact(p, n);

	S.link = link;
	(void)s10c_host_frame(&host, link, route, id, d, n);
	free(d);
	FZ_CHECK(host.transfer == S.transfer, "the transfer is the one the board has");
}

/* One event packet; a message it ends is served as the board serves it. */
static void packet(void *c, const uint8_t pk[4])
{
	const size_t n = s10c_midi_rx_packet(&from_host, pk);
	uint8_t *m;

	(void)c;
	if (n == 0u)
		return;
	m = fz_exact(from_host.buf, n);
	S.link = S10C_LINK_MIDI;
	S.n_carried = 0;
	s10c_host_midi_message(&host, m, n);
	free(m);
	FZ_CHECK(host.transfer == S.transfer, "the transfer is the one the board has");
	for (unsigned i = 0; i < S.n_carried; i++)
		frame(S10C_LINK_MIDI, S.carried[i].route, S.carried[i].id, S.carried[i].payload,
		      S.carried[i].len);
}

/* A TE request: its flags and id as the input says, its payload packed. */
static void te_request(uint8_t flags, uint8_t cmd, const uint8_t *p, size_t n)
{
	static uint8_t m[11u + 6000u];
	size_t o = 0;

	m[o++] = 0xF0;
	m[o++] = 0x00;
	m[o++] = 0x20;
	m[o++] = 0x76;
	m[o++] = dev->ident.midi_byte;
	m[o++] = 0x40;
	m[o++] = flags & 0x7Fu;
	m[o++] = 0x01;
	m[o++] = cmd & 0x7Fu;
	if ((flags & 0x40u) == 0u)
		m[o++] = 0;
	o += s10c_pack7(p, n, m + o);
	m[o++] = 0xF7;
	s10c_usbmidi_send(m, o, packet, NULL);
}

static void carried(void *c, const uint8_t *m, size_t n)
{
	(void)c;
	s10c_usbmidi_send(m, n, packet, NULL);
}

static void step(struct fz *f)
{
	static uint8_t long_one[5000];
	uint8_t wire[S06_MAX_WIRE], b, route, id;
	const uint8_t *p;
	size_t n;

	switch (fz_u8(f) % 10u) {
	case 0:
	case 1:
		b = fz_u8(f);
		route = fz_u8(f);
		id = fz_u8(f);
		p = fz_take(f, fz_u8(f) % (S06_MAX_PAYLOAD + 1u), &n);
		frame((enum s10c_link)(b % 4u), route, id, p, n);
		break;
	case 2:
	case 3:
		b = fz_u8(f);
		id = fz_u8(f);
		p = fz_take(f, fz_u8(f), &n);
		te_request(b, id, p, n);
		break;
	case 4:			/* a frame in carrier messages */
		route = fz_u8(f);
		id = fz_u8(f);
		p = fz_take(f, fz_u8(f) % (S06_MAX_PAYLOAD + 1u), &n);
		n = s06_frame_encode(route, 0, id, p, n, wire_crc8_frame, wire);
		s10c_carrier_send_frame(dev, wire, n, carried, NULL);
		break;
	case 5:			/* event packets as sent */
		p = fz_take(f, 4u * fz_u8(f), &n);
		for (; n >= 4u; n -= 4u, p += 4)
			packet(NULL, p);
		break;
	case 6:			/* a message as sent */
		p = fz_take(f, fz_u16(f) % 1200u, &n);
		s10c_usbmidi_send(p, n, packet, NULL);
		break;
	case 7:			/* a request about as long as one may be */
		b = fz_u8(f);
		n = 4000u + fz_u16(f) % 1000u;
		memset(long_one, 0xA5, n);
		for (size_t i = 0; i < 4u; i++)
			long_one[i] = fz_u8(f);
		te_request(b, 0x03, long_one, n);
		break;
	case 8:
		b = fz_u8(f);
		S.gate = (enum s10c_gate)((b & 1u) != 0u ? 1u + (b >> 1 & 3u) % 3u : 0u);
		S.option = (b & 0x08u) == 0u;
		S.cdc_open = (b & 0x10u) == 0u;
		S.start_ok = (b & 0x20u) == 0u;
		S.append_ok = (b & 0x40u) == 0u;
		S.big = (b & 0x80u) != 0u;
		b = fz_u8(f);
		S.otp_ok = (b & 1u) == 0u;
		S.cont = (enum s10c_continue)((b >> 1) % 3u);
		S.outcome = (enum s11_outcome_kind)((b >> 3) % 4u);
		break;
	default:
		b = fz_u8(f);
		if (b == 0u)
			s10c_host_cdc_line_state(&host);
		p = fz_take(f, b % 64u, &n);
		memcpy(long_one, p, n);
		long_one[n] = 0;
		s10c_host_progress(&host, b, fz_u32(f), (const char *)long_one);
		break;
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fz f = { data, size };
	const uint8_t shape = fz_u8(&f);

	memset(&S, 0, sizeof S);
	S.option = S.cdc_open = S.start_ok = S.append_ok = S.otp_ok = true;
	S.outcome = S11_OUTCOME_DONE;
	dev = (shape & 1u) != 0u ? &wb_device_op1f : &wb_device_opxy;
	s10c_midi_rx_init(&from_host);
	s10c_midi_rx_init(&to_host);
	s06_rx_init(&midi, S06_ADDR_MASTER);
	s10c_host_init(&host, &ops, NULL, dev,
		       (shape & 2u) != 0u ? WB_DEV_UNKNOWN : WB_DEV_BY_TABLE);
	for (int k = 0; k < MAX_STEPS && f.n != 0; k++)
		step(&f);
	return 0;
}
