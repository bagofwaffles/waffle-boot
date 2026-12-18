/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Two frame buffers (src/core/display/draw.c) and frames started at a
 * predicted TE edge (src/core/display/panel.c), over a bus that models the
 * panel's time: TE rising edges a period apart, a frame's transfer that
 * takes 15.05 ms, and a clock the waits move on.
 * Requirements: S-13c.017, S-13c.018, S-13c.024, S-15.217.
 */
#include <stdio.h>
#include <string.h>

#include "support/check.h"
#include "waffle/boot/device.h"
#include "waffle/display/display.h"

#define PERIOD 17200u		/* the panel's TE period here */
#define XFER   15050u		/* a frame's transfer */

struct fake {
	uint64_t t;
	uint64_t phase;		/* an edge's time */
	bool te_dead;		/* no edges */
	bool stuck;		/* a transfer that never ends */
	const uint8_t *inflight;
	uint64_t end;		/* the transfer's end */
	unsigned frames, stops, waits;
	uint64_t start[256];	/* each frame's start */
	const uint8_t *src[256];
	uint32_t longest;	/* the longest TE wait */
};

static struct fake g;
static uint8_t fb1[S13C_FRAME_BYTES], fb2[S13C_FRAME_BYTES];

static void f_reset(void *c, bool h) { (void)c; (void)h; }
static void f_select(void *c, bool on) { (void)c; (void)on; }
static void f_cmd(void *c, uint8_t b) { (void)c; (void)b; }
static void f_data(void *c, const uint8_t *p, size_t n) { (void)c; (void)p; (void)n; }
static void f_repeat(void *c, const uint8_t *p, size_t l, uint32_t n)
{
	(void)c; (void)p; (void)l; (void)n;
}

static int f_frame_start(void *c, const uint8_t *buf, uint32_t n)
{
	(void)c;
	CHECK(n == S13C_FRAME_BYTES);
	if (g.frames < 256u) {
		g.start[g.frames] = g.t;
		g.src[g.frames] = buf;
	}
	g.frames++;
	g.inflight = buf;
	g.end = g.t + XFER;
	return 0;
}

static bool f_frame_busy(void *c)
{
	(void)c;
	if (g.inflight != NULL && (g.stuck || g.t < g.end))
		return true;
	g.inflight = NULL;
	return false;
}

static void f_frame_stop(void *c)
{
	(void)c;
	g.stops++;
	g.inflight = NULL;
}

/* The first edge after t, 0 for none. */
static uint64_t next_edge(uint64_t t)
{
	if (g.te_dead)
		return 0;
	if (t < g.phase)
		return g.phase;
	return g.phase + ((t - g.phase) / PERIOD + 1u) * PERIOD;
}

/* A rising edge seen: the first after the wait starts (TE low first, so
 * one whose high part the wait starts in is not seen). */
static int f_te_wait(void *c, uint32_t timeout_us)
{
	uint64_t e = next_edge(g.t);
	const uint64_t t0 = g.t;

	(void)c;
	g.waits++;
	if (e != 0u && e - g.t <= timeout_us) {
		g.t = e + 2u;
		if (g.t - t0 > g.longest)
			g.longest = (uint32_t)(g.t - t0);
		return 0;
	}
	g.t += timeout_us;
	if (g.t - t0 > g.longest)
		g.longest = (uint32_t)(g.t - t0);
	return 1;
}

static uint64_t f_now_us(void *c)
{
	(void)c;
	return g.t;
}

static void f_delay_us(void *c, uint32_t us)
{
	(void)c;
	g.t += us;
}

static const struct s13c_bus bus = {
	f_reset, f_select, f_cmd, f_data, f_repeat, NULL, f_frame_start,
	f_frame_busy, f_frame_stop, f_te_wait, f_now_us, f_delay_us, NULL,
};

static void up(struct wb_display *d)
{
	memset(&g, 0, sizeof g);
	g.t = 200000;
	g.phase = 1000;
	wb_display_init(d, fb1);
	wb_display_begin(d, &bus, &wb_device_opxy, 0, 0, 1);
	CHECK(wb_display_start(d, false) == S13C_OK);
	g.t = 300000;
	wb_display_second(d, fb2);
}

/* A frame drawn: its first pixel set to n; the buffer drawn into is never
 * the one going out (S-13c.024). */
static void draw(struct wb_display *d, uint16_t n)
{
	const struct s15_draw_ops *o = wb_display_draw(d);

	o->fill(o->ctx, 0, 0, 1, 1, n);
	CHECK(g.inflight != d->fb || !f_frame_busy(NULL));
}

static uint16_t first_px(const uint8_t *b)
{
	const uint8_t *p = &b[2u * ((size_t)(WB_DISPLAY_W - 1u) * S13C_FRAME_W)];

	return (uint16_t)((unsigned)p[0] << 8 | p[1]);
}

/* The first frame waits for an edge as s13c_frame() does; once two edges a
 * period apart are known, a frame waits only when its edge is due, and
 * drawing goes on in the other buffer while one goes out. */
static void test_twin_edges(void)
{
	static struct wb_display d;
	int rc;

	up(&d);
	CHECK(wb_display_twin(&d, true));
	CHECK(wb_display_target(&d) == 0u);
	draw(&d, 1);
	CHECK(wb_display_present(&d) == S13C_OK && g.frames == 1);
	CHECK((g.start[0] - g.phase) % PERIOD == 2u);
	CHECK(wb_display_target(&d) == 1u && wb_display_shown(&d) == fb1);
	/* the second: drawn in the other buffer at once, no wait for the
	 * transfer; its edge is the next one */
	draw(&d, 2);
	rc = wb_display_present(&d);
	CHECK(rc == S13C_LATER || rc == S13C_OK);
	while (wb_display_waiting(&d)) {
		g.t += 200;
		(void)wb_display_pump(&d);
	}
	CHECK(g.frames == 2 && g.start[1] - g.start[0] == PERIOD);
	CHECK(d.panel.te.period_us == PERIOD);
	CHECK(first_px(fb2) == 2u && g.src[1] == fb2 && wb_display_target(&d) == 0u);
	/* now the phase is known: a frame drawn early waits without a spin */
	draw(&d, 3);
	g.waits = 0;
	CHECK(wb_display_present(&d) == S13C_LATER && g.waits == 0u);
	while (wb_display_waiting(&d)) {
		g.t += 200;
		g.longest = 0;
		(void)wb_display_pump(&d);
		CHECK(g.longest <= S13C_TE_EARLY_US + 10u);
	}
	CHECK(g.frames == 3 && g.start[2] - g.start[1] == PERIOD && g.src[2] == fb1);
}

/*
 * A loop: a pass every 200 us; a frame drawn when none waits and the lead
 * says so, its drawing 6 ms; each frame at the next edge, one a period,
 * the buffers alternating, and the lead puts the drawing just before the
 * edge. S-13c.017: at most one frame per period, each after an edge.
 */
static void test_twin_loop(void)
{
	static struct wb_display d;
	uint64_t drawn_at = 0;
	unsigned n = 0, late = 0;
	bool steady = false;

	up(&d);
	(void)wb_display_twin(&d, true);
	while (g.frames < 60u && g.t < 3000000u) {
		if (g.frames == 3u && !steady) {
			steady = true;
			g.longest = 0;	/* the edges known: every wait short */
		}
		if (!wb_display_waiting(&d) && wb_display_lead(&d) == 0u) {
			const uint64_t t0 = g.t;

			draw(&d, (uint16_t)++n);
			g.t += 6000;
			wb_display_drew(&d, (uint32_t)(g.t - t0));
			drawn_at = g.t;
			(void)wb_display_present(&d);
		} else {
			(void)wb_display_pump(&d);
		}
		g.t += 200;
	}
	CHECK(g.frames == 60u);
	for (unsigned i = 3; i < 60u; i++) {
		CHECK(g.start[i] - g.start[i - 1u] == PERIOD);
		CHECK(g.src[i] != g.src[i - 1u]);
		late += g.start[i] - g.start[i - 1u] != PERIOD;
	}
	CHECK(late == 0u);
	/* the last frame was drawn shortly before its edge, not a period early */
	CHECK(g.start[59] - drawn_at <= WB_DISPLAY_DRAW_MARGIN_US + 400u);
	CHECK(g.longest <= S13C_TE_EARLY_US + 10u);
}

/* An edge not where predicted: no frame, the phase given up, and the next
 * try waits whole and finds the edge. */
static void test_phase_lost(void)
{
	static struct wb_display d;

	up(&d);
	(void)wb_display_twin(&d, true);
	draw(&d, 1);
	(void)wb_display_present(&d);
	draw(&d, 2);
	(void)wb_display_present(&d);
	while (wb_display_waiting(&d)) {
		g.t += 200;
		(void)wb_display_pump(&d);
	}
	CHECK(g.frames == 2 && d.panel.te.seen);
	g.phase += 5000;	/* the edges move */
	draw(&d, 3);
	while (wb_display_present(&d) == S13C_LATER && d.panel.te.seen)
		g.t += 200;
	CHECK(!d.panel.te.seen || g.frames == 3);
	while (wb_display_waiting(&d)) {
		g.t += 200;
		(void)wb_display_pump(&d);
	}
	CHECK(g.frames == 3 && (g.start[2] - g.phase) % PERIOD == 2u);
}

/* S-13c.017: no TE at all: a frame goes out after the wait's bound. */
static void test_no_te(void)
{
	static struct wb_display d;
	uint64_t t0;

	up(&d);
	g.te_dead = true;
	(void)wb_display_twin(&d, true);
	draw(&d, 1);
	t0 = g.t;
	CHECK(wb_display_present(&d) == S13C_OK && g.frames == 1);
	CHECK(g.t - t0 >= S13C_TE_TIMEOUT_US && d.panel.te_misses == 1u);
}

/* A transfer that never ends is stopped after its bound, and the frame
 * waiting goes out. */
static void test_stuck(void)
{
	static struct wb_display d;
	unsigned passes = 0;

	up(&d);
	(void)wb_display_twin(&d, true);
	draw(&d, 1);
	(void)wb_display_present(&d);
	g.stuck = true;
	draw(&d, 2);
	(void)wb_display_present(&d);
	while (wb_display_waiting(&d) && passes++ < 1000u) {
		g.t += 1000;
		(void)wb_display_pump(&d);
	}
	CHECK(g.stops == 1u && g.frames == 2u);
	CHECK(g.start[1] - g.start[0] >= S13C_FRAME_TIMEOUT_US);
}

/* Twin off: the frame waiting goes out first and the drawing goes on on
 * the frame the panel shows; with one buffer, twin stays off. */
static void test_twin_off(void)
{
	static struct wb_display d;

	up(&d);
	(void)wb_display_twin(&d, true);
	draw(&d, 1);
	(void)wb_display_present(&d);
	draw(&d, 2);
	(void)wb_display_present(&d);
	CHECK(wb_display_waiting(&d) || g.frames == 2u);
	CHECK(!wb_display_twin(&d, false));
	CHECK(g.frames == 2u && !wb_display_waiting(&d));
	CHECK(d.fb == d.sent && d.sent == fb2);
	/* one buffer: as before, the drawing waits for the frame going out */
	draw(&d, 3);
	CHECK(wb_display_present(&d) == S13C_OK && g.frames == 3u && g.src[2] == fb2);
	/* dropped: nothing sent */
	(void)wb_display_twin(&d, true);
	draw(&d, 4);
	d.dirty = false;
	d.waiting = true;
	wb_display_drop(&d);
	CHECK(!wb_display_waiting(&d) && !d.twin && d.fb == d.sent);
	{
		static struct wb_display one;

		memset(&g, 0, sizeof g);
		wb_display_init(&one, fb1);
		CHECK(!wb_display_twin(&one, true));
	}
}

/* The lead: nothing to wait with no phase known, and never past the first
 * edge a drawing can make. */
static void test_lead(void)
{
	static struct wb_display d;
	uint32_t lead;

	up(&d);
	(void)wb_display_twin(&d, true);
	CHECK(wb_display_lead(&d) == 0u);
	draw(&d, 1);
	(void)wb_display_present(&d);
	draw(&d, 2);
	(void)wb_display_present(&d);
	while (wb_display_waiting(&d)) {
		g.t += 200;
		(void)wb_display_pump(&d);
	}
	wb_display_drew(&d, 5000);
	lead = wb_display_lead(&d);
	CHECK(lead < PERIOD);
	CHECK(next_edge(g.t + lead) - (g.t + lead) >= 5000u + WB_DISPLAY_DRAW_MIN_US);
	/* the peak falls slowly */
	wb_display_drew(&d, 1000);
	CHECK(d.draw_us == 5000u - 5000u / 16u);
}

int main(void)
{
	RUN(test_twin_edges);
	RUN(test_twin_loop);
	RUN(test_phase_lost);
	RUN(test_no_te);
	RUN(test_stuck);
	RUN(test_twin_off);
	RUN(test_lead);
	return check_summary("test_display_twin");
}
