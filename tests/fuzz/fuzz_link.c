/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-06's receiver, frame codec and links (src/core/link/) as the master has
 * them: five links and the forwarding table. The input chooses the device and
 * the paced links, then is a list of steps: bytes on a link as sent, a frame
 * sent whole after a delimiter, a request and its reply, messages taken, raw
 * mode, a link held, a transmit side with little room, time.
 *
 * Besides memory errors it checks that a whole frame after a delimiter does
 * exactly what its route says, whatever came before it, that a link is
 * written whole frames only, and that a paced link loses no message.
 */
#include <stdbool.h>

#include "fuzz.h"

#include "waffle/boot/device.h"
#include "waffle/link/link.h"
#include "waffle/util/crc.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_STEPS 200
#define PORT_IN 2048u

static struct s06_node node;
static struct s06_link links[S06_MAX_LINKS];

static struct port {
	uint8_t in[PORT_IN];
	size_t head, n;			/* bytes waiting to be read */
	size_t most, room;		/* bytes a read gives, a write takes */
	uint8_t out[S06_MAX_WIRE];	/* the last frame written */
	size_t out_n;
	unsigned writes;
} port[S06_MAX_LINKS];

static uint32_t now;
static unsigned drops[32];

/* ---- the ports ---- */

static size_t p_read(void *c, uint8_t *buf, size_t max)
{
	struct port *p = c;
	size_t n = p->n < max ? p->n : max;

	if (n > p->most)
		n = p->most;
	memcpy(buf, p->in + p->head, n);
	p->head += n;
	p->n -= n;
	return n;
}

static size_t p_room(void *c)
{
	return ((struct port *)c)->room;
}

static void p_write(void *c, const uint8_t *d, size_t n)
{
	struct port *p = c;

	FZ_CHECK(n <= p->room, "a write fits the room there is");
	FZ_CHECK(!links[p - port].raw, "no frame goes out on a raw link");
	FZ_CHECK(n >= 3u && n <= S06_MAX_WIRE && d[n - 1u] == 0u &&
		 memchr(d, 0, n - 1u) == NULL, "a link is written whole frames");
	memcpy(p->out, d, n);
	p->out_n = n;
	p->writes++;
}

static const struct s06_port_ops ops = { p_read, p_room, p_write };

static uint32_t c_now(void *c)
{
	(void)c;
	return now;
}

static void c_idle(void *c, uint32_t until)
{
	(void)c;
	now = until;
}

static const struct s06_clock the_clock = { c_now, c_idle, NULL };

static void dropped(void *c, unsigned link, int why, const uint8_t *d, size_t n)
{
	(void)c;
	FZ_CHECK(link < S06_MAX_LINKS && why > 0 && why < 32, "a drop's link and reason");
	FZ_CHECK(d != NULL && n <= S06_MAX_WIRE, "what was collected of it");
	drops[why]++;
}

static void arrive(unsigned l, const uint8_t *d, size_t n)
{
	struct port *p = &port[l];

	if (p->n == 0u)
		p->head = 0;
	if (n > PORT_IN - p->head - p->n)
		n = PORT_IN - p->head - p->n;
	if (n != 0u)
		memcpy(p->in + p->head + p->n, d, n);
	p->n += n;
}

static void empty_inbox(unsigned l)
{
	struct s06_frame f;

	while (s06_link_take(&links[l], &f))
		FZ_CHECK(f.len <= S06_MAX_PAYLOAD, "a message's length");
}

static unsigned all_drops(void)
{
	unsigned n = 0;

	for (size_t i = 0; i < sizeof drops / sizeof drops[0]; i++)
		n += drops[i];
	return n;
}

static int route_of(unsigned l, uint8_t dst)
{
	for (unsigned i = 0; i < node.nroutes; i++)
		if (node.routes[i].in == l && node.routes[i].dst == dst &&
		    (node.routes_off >> i & 1u) == 0u)
			return node.routes[i].out;
	return -1;
}

/* A frame after a delimiter, with the link read and its inbox empty. */
static void whole_frame(unsigned l, struct fz *f)
{
	static const uint8_t delimiter = 0;
	const uint8_t route = fz_u8(f), seq = fz_u8(f), id = fz_u8(f);
	uint8_t wire[S06_MAX_WIRE];
	struct s06_frame got;
	const uint8_t *p;
	size_t n, w;
	unsigned before;

	p = fz_take(f, fz_u8(f) % (S06_MAX_PAYLOAD + 1u), &n);
	if (links[l].raw)
		s06_set_raw(&node, l, false);
	s06_link_hold(&links[l], false);
	do {			/* what waits, and the delimiter that ends it */
		empty_inbox(l);
		s06_node_poll_link(&node, l);
	} while (port[l].n != 0u);
	arrive(l, &delimiter, 1);
	s06_node_poll_link(&node, l);
	empty_inbox(l);
	for (unsigned i = 0; i < S06_SLOTS; i++)
		s06_request_collect(&node, l, (int)i, NULL);

	w = s06_frame_encode(route, seq, id, p, n, wire_crc8_frame, wire);
	FZ_CHECK(w == n + 7u && wire[w - 1u] == 0u && memchr(wire, 0, w - 1u) == NULL,
		 "a frame's bytes");
	before = all_drops();
	for (unsigned i = 0; i < S06_MAX_LINKS; i++)
		port[i].writes = 0;
	arrive(l, wire, w);
	s06_node_poll_link(&node, l);
	FZ_CHECK(port[l].n == 0u, "a link with room is read empty");
	if (s06_rx_for_node(links[l].own, route)) {
		FZ_CHECK(s06_link_take(&links[l], &got) && got.route == route && got.seq == seq &&
			 got.id == id && got.len == n && memcmp(got.payload, p, n) == 0,
			 "a frame for the node is delivered as sent");
		FZ_CHECK(all_drops() == before, "and nothing dropped");
	} else {
		const int out = route_of(l, route & 0x0Fu);

		if (out >= 0 && !links[out].raw && port[out].room >= w)
			FZ_CHECK(port[out].writes == 1u && port[out].out_n == w &&
				 memcmp(port[out].out, wire, w) == 0 && all_drops() == before,
				 "a frame for another node goes on unchanged");
		else
			FZ_CHECK(all_drops() == before + 1u, "or is dropped, and said so");
	}
	FZ_CHECK(!s06_link_take(&links[l], &got), "one frame is one message");
}

static void request(unsigned l, struct fz *f)
{
	const uint8_t b = fz_u8(f);
	struct s06_frame reply, sent;
	const uint8_t *p;
	uint8_t wire[S06_MAX_WIRE];
	size_t n;
	int slot, state;

	p = fz_take(f, fz_u8(f), &n);
	slot = s06_request(&node, l, b, p, n, 1000u * b);
	if (slot < 0)
		return;
	FZ_CHECK(slot < S06_SLOTS, "a slot of the link's");
	sent.route = s06_route(links[l].peer, (uint8_t)(S06_ADDR_SLOT0 + (unsigned)slot));
	n = s06_frame_encode(sent.route, 0, 0x02, p, n < 20u ? n : 20u, wire_crc8_frame, wire);
	if ((b & 1u) != 0u)
		arrive(l, wire, n);
	s06_node_poll(&node);
	state = s06_request_state(&node, l, slot);
	if (state == S06_SLOT_DONE) {
		s06_request_collect(&node, l, slot, &reply);
		FZ_CHECK(s06_dst(reply.route) == S06_ADDR_SLOT0 + (unsigned)slot &&
			 reply.len <= S06_MAX_PAYLOAD, "a reply to that slot");
	}
}

static void step(struct fz *f)
{
	static uint8_t raw[64];
	const uint8_t b = fz_u8(f);
	const unsigned l = b % S06_MAX_LINKS;
	const uint8_t *p;
	struct s06_frame m;
	size_t n;

	switch (b / S06_MAX_LINKS % 10u) {
	case 0:
	case 1:
		p = fz_take(f, fz_u8(f), &n);
		arrive(l, p, n);
		break;
	case 2:
	case 3:
		whole_frame(l, f);
		break;
	case 4:
		request(l, f);
		break;
	case 5:
		s06_set_raw(&node, l, (fz_u8(f) & 1u) != 0u);
		(void)s06_raw_read(&node, l, raw, fz_u8(f) % sizeof raw);
		break;
	case 6:
		s06_link_hold(&links[l], (fz_u8(f) & 1u) != 0u);
		break;
	case 7:
		port[l].most = 1u + fz_u8(f) % 64u;
		port[l].room = 4u * fz_u8(f);
		break;
	case 8:			/* a message taken, and put back or answered */
		if (!s06_link_take(&links[l], &m))
			break;
		if ((fz_u8(f) & 1u) != 0u)
			s06_link_put(&links[l], &m);
		else
			(void)s06_send(&node, l, s06_swap_route(m.route), m.id, m.payload, m.len);
		break;
	default:
		now += 1000u * fz_u8(f);
		p = fz_take(f, fz_u8(f), &n);
		(void)s06_send_log(&node, l, 0x03, p, n);
		break;
	}
	s06_node_poll(&node);
	for (unsigned i = 0; i < S06_MAX_LINKS; i++)
		FZ_CHECK(!links[i].paced || links[i].inbox_lost == 0u,
			 "a paced link loses no message");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static const uint8_t peer[S06_MAX_LINKS] = { S06_ADDR_HOST, S06_ADDR_HOST, S06_ADDR_PSOC,
						     S06_ADDR_NORDIC, S06_ADDR_SLAVE };
	struct fz f = { data, size };
	const uint8_t shape = fz_u8(&f);

	now = 0;
	memset(drops, 0, sizeof drops);
	s06_node_init(&node, wire_crc8_frame, &the_clock);
	s06_node_master_routes(&node, (shape & 0x80u) != 0u ? &wb_device_op1f : &wb_device_opxy);
	node.obs.dropped = dropped;
	for (unsigned i = 0; i < S06_MAX_LINKS; i++) {
		port[i].head = port[i].n = port[i].out_n = 0;
		port[i].most = 64;
		port[i].room = 1024;
		port[i].writes = 0;
		s06_link_init(&links[i], &ops, &port[i], S06_ADDR_MASTER, peer[i]);
		links[i].paced = (shape >> i & 1u) != 0u;
		node.link[i] = &links[i];
	}
	for (int k = 0; k < MAX_STEPS && f.n != 0; k++)
		step(&f);
	return 0;
}
