/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Recovery's soft keys and sheet (src/front/display/draw.c) against the
 * boot menu's own frames (src/core/ui/view_draw.c) at the Large text and
 * the Amber scheme, pixel by pixel: the bar of a lower screen, the bar and
 * the sheet of a hold at its start and under way. A sheet's texts are
 * recovery's own; test_front_draw.c has them.
 */
#include <string.h>

#include "front/display/draw.h"
#include "ui_unit.h"
#include "waffle/display/display.h"
#include "waffle/ui/gfx.h"
#include "waffle/ui/view.h"

static uint16_t px[222][480];
static uint8_t frame[FR_FRAME_BYTES];

static void f_fill(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c)
{
	(void)ctx;
	for (unsigned j = y; j < y + (unsigned)h; j++)
		for (unsigned i = x; i < x + (unsigned)w; i++)
			px[j][i] = c;
}

static void f_blend(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		    const uint8_t *alpha, uint16_t c)
{
	(void)ctx;
	for (unsigned j = 0; j < h; j++)
		for (unsigned i = 0; i < w; i++)
			px[y + j][x + i] = ui_mix(px[y + j][x + i], c, alpha[j * w + i]);
}

static const struct s15_draw_ops base = { f_fill, NULL, NULL, NULL, NULL };
static const struct ui_draw_ops ops = { &base, f_blend, NULL };

/* Pixels of w x h from (x, y) that differ. */
static unsigned differ(unsigned x, unsigned y, unsigned w, unsigned h)
{
	unsigned bad = 0;

	for (unsigned i = x; i < x + w; i++)
		for (unsigned j = y; j < y + h; j++) {
			const uint8_t *p = frame + 2u * ((size_t)(479u - i) * 224u + j);

			bad += (uint16_t)(p[0] << 8 | p[1]) != px[j][i];
		}
	return bad;
}

static void draw_view(struct unit *u)
{
	memset(px, 0x5A, sizeof px);
	ui_view_repaint(&u->v);
	ui_view_render(&u->v, &ops, &wb_display_geometry);
}

/* The view's soft keys on a front screen, painted. */
static void same_keys(const struct unit *u, struct fr_screen *s)
{
	unsigned n = 0;

	fr_screen_text(s, "RECOVERY");
	for (unsigned k = 0; k < 4u; k++) {
		if (u->v.soft[k].kind == UI_SOFT_NONE)
			continue;
		CHECK(u->v.soft[k].kind != UI_SOFT_HOLD, "a hold on M%u", k + 1u);
		fr_screen_soft(s, k, FR_INK_TEXT, u->v.soft[k].label);
		n++;
	}
	CHECK(n >= 2u, "%u soft keys", n);
	fr_paint(frame, s);
}

static void test_soft_keys(void)
{
	static struct unit u;
	struct fr_screen s;

	setup(&u, 0);
	u.v.motion = false;
	start(&u);
	u.m.scheme = UI_SCHEME_AMBER;
	press(&u, M3);
	CHECK(to(&u, 3), "Display");
	press(&u, K1);
	draw_view(&u);
	CHECK(!u.v.top && !u.v.passthrough, "not on a lower screen");
	same_keys(&u, &s);
	CHECK(differ(0, 198, 480, 24) == 0u, "the soft keys: %u", differ(0, 198, 480, 24));
}

/* The factory reset's hold, at its start and halfway. */
static void test_sheet(void)
{
	static struct unit u;
	struct fr_screen s;

	setup(&u, 0);
	u.v.motion = false;
	start(&u);
	u.m.scheme = UI_SCHEME_AMBER;
	press(&u, M4);
	CHECK(to(&u, 7), "Factory reset");
	key(&u, K1, true);
	for (unsigned half = 0; half < 2u; half++) {
		if (half != 0u)
			later(&u, S15_HOLD_MS / 2u);
		draw_view(&u);
		CHECK(ui_view_sheet(&u.v) == 7u, "no sheet");
		CHECK(ui_view_hold_fill(&u.v) == 50u * half, "fill %u", ui_view_hold_fill(&u.v));
		fr_screen_text(&s, "RECOVERY");
		fr_screen_soft(&s, 0, FR_INK_TEXT, "Cancel");
		fr_screen_soft(&s, 3, FR_INK_ERROR, "Keep holding");
		fr_screen_sheet(&s, 3, 500u * half, "");
		fr_paint(frame, &s);
		CHECK(differ(0, 198, 480, 24) == 0u, "the soft keys: %u", differ(0, 198, 480, 24));
		/* its left side with the icon, its edges, the bar */
		CHECK(differ(20, 64, 42, 128) == 0u, "left: %u", differ(20, 64, 42, 128));
		CHECK(differ(456, 64, 4, 128) == 0u, "right: %u", differ(456, 64, 4, 128));
		CHECK(differ(20, 64, 440, 10) == 0u, "top: %u", differ(20, 64, 440, 10));
		CHECK(differ(20, 148, 440, 14) == 0u, "bar: %u", differ(20, 148, 440, 14));
		CHECK(differ(20, 186, 440, 12) == 0u, "bottom: %u", differ(20, 186, 440, 12));
		if (half == 0u)		/* the same words under the bar */
			CHECK(differ(20, 148, 440, 50) == 0u, "words: %u", differ(20, 148, 440, 50));
	}
}

int main(void)
{
	size_now = UI_SIZE_LARGE;
	test_soft_keys();
	test_sheet();
	return check_done("test_front_view");
}
