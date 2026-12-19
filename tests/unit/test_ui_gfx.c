/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's drawing layer (src/core/ui/gfx.c, src/core/ui/icons.c,
 * src/core/display/font_inter.c) and the display's blend
 * (src/core/display/draw.c): the palettes, the blend's arithmetic, boxes
 * and outlines, text in both fonts, icons, and the clip at every edge.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "support/check.h"
#include "waffle/display/display.h"
#include "waffle/ui/fonts.h"
#include "waffle/ui/gfx.h"

#define W 480
#define H 222
#define BG 0x0841u

/* ---- a frame buffer of screen pixels behind the draw ops ---- */

static uint16_t px[H][W];
static unsigned bad_calls;	/* a fill or blend off the screen, or empty */

static void f_fill(void *ctx, uint16_t x, uint16_t y, uint16_t w,
		   uint16_t h, uint16_t c)
{
	(void)ctx;
	if (w == 0u || h == 0u || x + w > W || y + h > H) {
		bad_calls++;
		return;
	}
	for (unsigned j = y; j < (unsigned)y + h; j++)
		for (unsigned i = x; i < (unsigned)x + w; i++)
			px[j][i] = c;
}

static void f_text(void *ctx, uint16_t x, uint16_t y, const char *s,
		   size_t n, uint16_t fg, uint16_t bg)
{
	(void)ctx; (void)x; (void)y; (void)s; (void)n; (void)fg; (void)bg;
	bad_calls++;	/* the layer draws its own glyphs */
}

static void f_blend(void *ctx, uint16_t x, uint16_t y, uint16_t w,
		    uint16_t h, const uint8_t *a, uint16_t c)
{
	(void)ctx;
	if (w == 0u || h == 0u || x + w > W || y + h > H) {
		bad_calls++;
		return;
	}
	for (unsigned j = 0; j < h; j++)
		for (unsigned i = 0; i < w; i++)
			px[y + j][x + i] = ui_mix(px[y + j][x + i], c, a[j * w + i]);
}

static const struct s15_draw_ops base = { f_fill, f_text, NULL, NULL, NULL };
static const struct ui_draw_ops ops = { &base, f_blend, NULL };

static void clear(void)
{
	for (unsigned j = 0; j < H; j++)
		for (unsigned i = 0; i < W; i++)
			px[j][i] = BG;
}

static uint16_t shot[H][W];

static void keep(void)
{
	memcpy(shot, px, sizeof px);
}

/* The frame buffer equals the kept one inside (cx, cy, cw, ch) and is
 * BG outside it. */
static bool same_clipped(int cx, int cy, int cw, int ch)
{
	for (int j = 0; j < H; j++)
		for (int i = 0; i < W; i++) {
			bool in = i >= cx && i < cx + cw && j >= cy && j < cy + ch;

			if (px[j][i] != (in ? shot[j][i] : BG))
				return false;
		}
	return true;
}

static unsigned count(uint16_t c)
{
	unsigned n = 0;

	for (unsigned j = 0; j < H; j++)
		for (unsigned i = 0; i < W; i++)
			n += px[j][i] == c;
	return n;
}

/* ---- palettes ---- */

static uint16_t rgb565(uint32_t v)
{
	return (uint16_t)(((v >> 19) & 0x1Fu) << 11 | ((v >> 10) & 0x3Fu) << 5 |
			  ((v >> 3) & 0x1Fu));
}

static void test_palettes(void)
{
	static const uint32_t hex[UI_SCHEME_COUNT][10] = {
		{ 0x000000, 0x1c1c1c, 0x383838, 0xe8e8e8, 0x8c8c8c, 0x4a4a4a, 0xffb020, 0x000000, 0xff5040, 0x50d870 },
		{ 0x000000, 0x1e1e1e, 0x3a3a3a, 0xf0f0f0, 0x909090, 0x4a4a4a, 0xe8e8e8, 0x000000, 0xbdbdbd, 0xa5a5a5 },
		{ 0xe9e6dc, 0xdad6c8, 0xb9b4a4, 0x16150f, 0x6a675b, 0xa8a493, 0xe2571c, 0xffffff, 0xc81e1e, 0x1f8a4c },
		{ 0x0b1020, 0x151c36, 0x27325a, 0xe6ecff, 0x8794c4, 0x3d4877, 0x6ee7c8, 0x06231c, 0xff6b7d, 0x6ee7c8 },
		{ 0x140c08, 0x2a1a12, 0x3e2a20, 0xf4e8e0, 0xa89080, 0x543e32, 0xff7a1f, 0x180800, 0xff3366, 0x8fd870 },
		{ 0x141a15, 0x223024, 0x344238, 0xe4ede5, 0x92a696, 0x48584c, 0x8fd694, 0x0e1f10, 0xff6b5e, 0xd2e870 },
		{ 0x0a1424, 0x16263e, 0x243852, 0xe6f2ff, 0x8aa2be, 0x364a62, 0x8cd8ff, 0x04223a, 0xff6f7a, 0x7fe3b0 },
		{ 0x000000, 0x0c240c, 0x144014, 0x66ff66, 0x2fa82f, 0x1e501e, 0xa8ffa8, 0x002000, 0xff5533, 0x66ff66 },
		{ 0x1a1024, 0x2c1e3e, 0x3e2e54, 0xf0e8fa, 0xa694be, 0x504068, 0xc9a2ff, 0x1e0a36, 0xff6b8a, 0x7fe0a6 },
		{ 0x101722, 0x1e2a3c, 0x2d3c54, 0xffffff, 0x96a4ba, 0x3d4d66, 0x3d8bff, 0x000a1f, 0xff5c5c, 0x5cd6a0 },
		{ 0x1c130e, 0x2e2018, 0x453226, 0xf5e9de, 0xb29c8a, 0x5a463c, 0xdb8e50, 0x1c0e04, 0xff4a6a, 0x9fd68a },
		{ 0x050308, 0x1c1026, 0x301c3e, 0xf5f0ff, 0x6fcfdc, 0x402e50, 0xff2bd6, 0x1a0014, 0xff5a2b, 0x2bf0ff },
		{ 0x2b3138, 0x3b444e, 0x4e5864, 0xeef2f5, 0xaeb8c2, 0x606b77, 0x5fb3a8, 0x0f2522, 0xff7a70, 0x9bd88e },
		{ 0xefe3cc, 0xe0cfae, 0xc9b795, 0x3a2616, 0x76604c, 0xbfae8e, 0xb84f2a, 0xffffff, 0x9e1240, 0x2e7d4a },
		{ 0xfbf1f3, 0xf0dce3, 0xddc2cb, 0x3a1730, 0x7e5e78, 0xd2b4c0, 0xbf3385, 0xffffff, 0xb71c1c, 0x2f7d5b },
		{ 0xe6f5ee, 0xd1eadd, 0xb5d6c6, 0x1f302a, 0x566c64, 0xa9cbbb, 0x0b7a72, 0xffffff, 0xc62828, 0x2e7d32 },
	};
	static const char *const names[UI_SCHEME_COUNT] = {
		"Amber", "Mono", "Paper", "Night", "Ember", "Moss", "Glacier", "Phosphor",
		"Grape", "Cobalt", "Copper", "Neon", "Slate", "Dune", "Sakura", "Mint",
	};

	for (unsigned s = 0; s < UI_SCHEME_COUNT; s++) {
		const struct ui_palette *p = ui_palette((enum ui_scheme)s);
		const uint16_t got[10] = { p->bg, p->panel, p->line, p->text, p->dim,
					   p->faint, p->acc, p->ink, p->danger, p->ok };

		for (unsigned k = 0; k < 10u; k++)
			CHECK(got[k] == rgb565(hex[s][k]));
		CHECK(strcmp(ui_scheme_name((enum ui_scheme)s), names[s]) == 0);
	}
	/* Amber's colors are the console's */
	const struct ui_palette *a = ui_palette(UI_SCHEME_AMBER);
	CHECK(a->text == S15_TEXT && a->dim == S15_DIM && a->line == S15_RULE &&
	      a->faint == S15_UNLIT && a->acc == S15_AMBER && a->danger == S15_RED &&
	      a->ok == S15_GREEN && a->bg == S15_BLACK && a->ink == S15_BLACK);
	CHECK(ui_palette(UI_SCHEME_COUNT) == a);
	CHECK(ui_palette((enum ui_scheme)99) == a);
	CHECK(strcmp(ui_scheme_name(UI_SCHEME_COUNT), "Amber") == 0);
}

/* Linear light of each 5-bit and 6-bit level, the level scaled to 0 to 255
 * and taken through the sRGB curve. */
static const double lin5[32] = {
	0.000000, 0.002497, 0.005371, 0.009529, 0.015134, 0.022299, 0.031130, 0.041723, 0.054165,
	0.068538, 0.084921, 0.103387, 0.124004, 0.146839, 0.171956, 0.199415, 0.229275, 0.261592,
	0.296421, 0.333816, 0.373826, 0.416503, 0.461894, 0.510046, 0.561007, 0.614820, 0.671530,
	0.731180, 0.793811, 0.859464, 0.928181, 1.000000,
};
static const double lin6[64] = {
	0.000000, 0.001229, 0.002457, 0.003725, 0.005261, 0.007113, 0.009300, 0.011835, 0.014732,
	0.018007, 0.021671, 0.025736, 0.030215, 0.035118, 0.040456, 0.046240, 0.052479, 0.059184,
	0.066364, 0.074027, 0.082184, 0.090842, 0.100010, 0.109696, 0.119908, 0.130654, 0.141942,
	0.153780, 0.166174, 0.179132, 0.192661, 0.206769, 0.221461, 0.236744, 0.252626, 0.269113,
	0.286211, 0.303926, 0.322265, 0.341233, 0.360838, 0.381084, 0.401978, 0.423525, 0.445731,
	0.468602, 0.492144, 0.516361, 0.541259, 0.566845, 0.593122, 0.620096, 0.647772, 0.676156,
	0.705253, 0.735067, 0.765604, 0.796868, 0.828865, 0.861599, 0.895074, 0.929297, 0.964270,
	1.000000,
};

/* WCAG's relative luminance of an RGB565 color, as the panel shows it. */
static double lum(uint16_t c)
{
	return 0.2126 * lin5[c >> 11] + 0.7152 * lin6[(c >> 5) & 0x3Fu] + 0.0722 * lin5[c & 0x1Fu];
}

static double ratio(uint16_t a, uint16_t b)
{
	const double la = lum(a), lb = lum(b);

	return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

/* The squared distance of two RGB565 colors, each channel scaled to 0 to 255. */
static unsigned rgb_dist2(uint16_t a, uint16_t b)
{
	const int d[3] = {
		(int)((a >> 11) * 255u / 31u) - (int)((b >> 11) * 255u / 31u),
		(int)(((a >> 5) & 0x3Fu) * 255u / 63u) - (int)(((b >> 5) & 0x3Fu) * 255u / 63u),
		(int)((a & 0x1Fu) * 255u / 31u) - (int)((b & 0x1Fu) * 255u / 31u),
	};

	return (unsigned)(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

/*
 * Every scheme reads, as RGB565 shows it: text on the background and on
 * the selected row's panel at 4.5:1 at least, the dim text on the
 * background at 3:1, the ink on the accent (a Yes chip, bold) at 3:1, and
 * the danger color at least 60 apart from the accent in RGB, so that a
 * hold's red is not taken for a selection.
 */
static void test_contrast(void)
{
	for (unsigned s = 0; s < UI_SCHEME_COUNT; s++) {
		const struct ui_palette *p = ui_palette((enum ui_scheme)s);
		const double t = ratio(p->text, p->bg), sel = ratio(p->text, p->panel);
		const double d = ratio(p->dim, p->bg), i = ratio(p->ink, p->acc);
		const bool ok = t >= 4.5 && sel >= 4.5 && d >= 3.0 && i >= 3.0 &&
				rgb_dist2(p->danger, p->acc) >= 60u * 60u;

		if (!ok)
			printf("  %s: text %.2f, on the selection %.2f, dim %.2f, ink %.2f\n",
			       ui_scheme_name((enum ui_scheme)s), t, sel, d, i);
		CHECK(ok);
	}
}

/* ---- the blend ---- */

static unsigned ref_ch(unsigned d, unsigned c, unsigned a)
{
	return (c * a + d * (255u - a) + 127u) / 255u;
}

static uint16_t ref_mix(uint16_t d, uint16_t c, unsigned a)
{
	return (uint16_t)(ref_ch(d >> 11, c >> 11, a) << 11 |
			  ref_ch((d >> 5) & 0x3Fu, (c >> 5) & 0x3Fu, a) << 5 |
			  ref_ch(d & 0x1Fu, c & 0x1Fu, a));
}

static void test_mix(void)
{
	static const uint16_t colors[] = { 0x0000, 0xFFFF, S15_AMBER, 0x1234, 0x8410, 0xF81F };

	CHECK(ui_mix(0x0000, 0xFFFF, 128) == 0x8410);	/* 16, 32, 16 */
	CHECK(ui_mix(0xFFFF, 0x0000, 128) == 0x7BEF);	/* 15, 31, 15 */
	CHECK(ui_mix(0x0000, 0xFFFF, 255) == 0xFFFF);
	CHECK(ui_mix(0x1234, 0xFFFF, 0) == 0x1234);
	CHECK(ui_mix(0x0000, S15_AMBER, 300) == S15_AMBER);
	for (unsigned i = 0; i < ARRAY_LEN(colors); i++)
		for (unsigned j = 0; j < ARRAY_LEN(colors); j++)
			for (unsigned a = 0; a < 256u; a++)
				CHECK(ui_mix(colors[i], colors[j], a) ==
				      ref_mix(colors[i], colors[j], a));
}

/* The display's blend, on its frame buffer. */
static void test_display_blend(void)
{
	static uint8_t fb[S13C_FRAME_BYTES];
	static struct wb_display d;
	const struct ui_draw_ops *o;
	static const uint8_t alpha[6] = { 0, 255, 128, 0, 255, 128 };
	struct ui_gfx g;

	wb_display_init(&d, fb);
	o = wb_display_gfx(&d);
	CHECK(o->base == wb_display_draw(&d));
	CHECK(o->blend != NULL && o->ctx == &d);
	o->base->fill(o->base->ctx, 10, 20, 3, 2, 0xFFFF);
	o->blend(o->ctx, 10, 20, 3, 2, alpha, 0x0000);
	for (unsigned j = 0; j < 2u; j++)
		for (unsigned i = 0; i < 3u; i++) {
			unsigned r = WB_DISPLAY_W - 1u - (10u + i);
			const uint8_t *p = &fb[2u * (r * S13C_FRAME_W + 20u + j)];
			uint16_t v = (uint16_t)(p[0] << 8 | p[1]);

			CHECK(v == ref_mix(0xFFFF, 0x0000, alpha[j * 3u + i]));
		}
	/* past the screen's edges, nothing is written and nothing breaks */
	o->blend(o->ctx, WB_DISPLAY_W - 1u, WB_DISPLAY_H - 1u, 3, 2, alpha + 1, 0xFFFF);
	CHECK(fb[2u * (0u * S13C_FRAME_W + WB_DISPLAY_H - 1u)] == 0xFFu);
	CHECK(fb[2u * (0u * S13C_FRAME_W + WB_DISPLAY_H)] == 0x00u);

	/* the layer on the display draws as on the fake */
	ui_gfx_init(&g, o, WB_DISPLAY_W, WB_DISPLAY_H);
	o->base->fill(o->base->ctx, 0, 0, WB_DISPLAY_W, WB_DISPLAY_H, BG);
	ui_text(&g, 3, 4, UI_FACE_BODY, "Smooth Ag", 9, S15_AMBER);
	ui_icon(&g, UI_ICON_INFO, 100, 4, S15_TEXT);
	ui_gfx_init(&g, &ops, W, H);
	clear();
	ui_text(&g, 3, 4, UI_FACE_BODY, "Smooth Ag", 9, S15_AMBER);
	ui_icon(&g, UI_ICON_INFO, 100, 4, S15_TEXT);
	bool same = true;
	for (unsigned y = 0; y < 30u; y++)
		for (unsigned x = 0; x < 120u; x++) {
			const uint8_t *p = &fb[2u * ((WB_DISPLAY_W - 1u - x) * S13C_FRAME_W + y)];

			same &= (uint16_t)(p[0] << 8 | p[1]) == px[y][x];
		}
	CHECK(same);
}

/* ---- boxes and outlines ---- */

/* Whether (i, j) of a w x h box with corner radius r is drawn. */
static bool ref_in_box(int i, int j, int w, int h, unsigned r)
{
	int ki = i < w - 1 - i ? i : w - 1 - i, kj = j < h - 1 - j ? j : h - 1 - j;

	if (i < 0 || j < 0 || i >= w || j >= h)
		return false;
	if (r >= 2u && ki + kj < 2)
		return false;
	if (r == 1u && ki == 0 && kj == 0)
		return false;
	return true;
}

static bool ref_in_frame(int i, int j, int w, int h, int t, unsigned r)
{
	int in;

	if (!ref_in_box(i, j, w, h, r))
		return false;
	if (j < t || j >= h - t)
		return true;
	/* the row's ends, from its first drawn pixel */
	in = 0;
	while (in < w && !ref_in_box(in, j, w, h, r))
		in++;
	return i < in + t || i >= w - in - t;
}

static bool box_matches(int x, int y, int w, int h, int t, unsigned r, uint16_t c)
{
	for (int j = 0; j < H; j++)
		for (int i = 0; i < W; i++) {
			bool on = t > 0 ? ref_in_frame(i - x, j - y, w, h, t, r) :
					  ref_in_box(i - x, j - y, w, h, r);

			if (px[j][i] != (on ? c : BG))
				return false;
		}
	return true;
}

static void test_boxes(void)
{
	struct ui_gfx g;

	ui_gfx_init(&g, &ops, W, H);
	for (unsigned r = 0; r <= 3u; r++) {
		clear();
		ui_box(&g, 10, 10, 30, 16, r, 0xFFFF);
		CHECK(box_matches(10, 10, 30, 16, 0, r, 0xFFFF));
		CHECK(count(0xFFFF) == 30u * 16u - (r == 0u ? 0u : r == 1u ? 4u : 12u));
		for (int t = 1; t <= 3; t++) {
			clear();
			ui_frame(&g, 20, 30, 40, 18, (unsigned)t, r, 0xF800);
			CHECK(box_matches(20, 30, 40, 18, t, r, 0xF800));
		}
	}
	/* a radius 2 outline one pixel thick: the corner's diagonal */
	clear();
	ui_frame(&g, 0, 0, 8, 6, 1, 2, 0xFFFF);
	CHECK(px[0][0] == BG && px[0][1] == BG && px[0][2] == 0xFFFF);
	CHECK(px[1][0] == BG && px[1][1] == 0xFFFF && px[1][2] == BG);
	CHECK(px[2][0] == 0xFFFF && px[2][1] == BG);
	/* small and empty boxes */
	clear();
	ui_box(&g, 5, 5, 2, 2, 2, 0xFFFF);
	ui_box(&g, 5, 5, 0, 9, 0, 0xFFFF);
	ui_frame(&g, 5, 5, 9, 9, 0, 0, 0xFFFF);
	ui_fill(&g, 5, 5, -3, 4, 0xFFFF);
	CHECK(count(0xFFFF) == 0u);
	CHECK(bad_calls == 0u);
}

/* Fills, boxes and outlines across each edge of a clip and of the screen. */
static void test_clip_rects(void)
{
	static const int clips[][4] = {
		{ 0, 0, W, H }, { 30, 25, 50, 40 }, { 33, 0, 7, H }, { 0, 31, W, 3 },
	};
	struct ui_gfx g;

	ui_gfx_init(&g, &ops, W, H);
	for (unsigned c = 0; c < ARRAY_LEN(clips); c++)
		for (int dx = -20; dx <= 20; dx += 5)
			for (int dy = -12; dy <= 12; dy += 4)
				for (unsigned r = 0; r <= 2u; r++) {
					int x = clips[c][0] + dx, y = clips[c][1] + dy;
					int x2 = clips[c][0] + clips[c][2] - 25 + dx;
					int y2 = clips[c][1] + clips[c][3] - 14 + dy;

					ui_clip_clear(&g);
					clear();
					ui_box(&g, x, y, 25, 14, r, 0xFFFF);
					ui_frame(&g, x2, y2, 25, 14, 2, r, 0x07E0);
					keep();
					ui_clip(&g, clips[c][0], clips[c][1], clips[c][2], clips[c][3]);
					clear();
					ui_box(&g, x, y, 25, 14, r, 0xFFFF);
					ui_frame(&g, x2, y2, 25, 14, 2, r, 0x07E0);
					CHECK(same_clipped(clips[c][0], clips[c][1],
							   clips[c][2], clips[c][3]));
				}
	/* the clip keeps to the screen */
	ui_clip(&g, -10, -10, 30, 20);
	CHECK(g.clip.x == 0 && g.clip.y == 0 && g.clip.w == 20 && g.clip.h == 10);
	ui_clip(&g, W - 5, H - 5, 30, 20);
	CHECK(g.clip.x == W - 5 && g.clip.y == H - 5 && g.clip.w == 5 && g.clip.h == 5);
	ui_clip(&g, W + 5, 0, 30, 20);
	CHECK(g.clip.w == 0 && g.clip.h == 0);
	clear();
	ui_fill(&g, 0, 0, W, H, 0xFFFF);
	CHECK(count(0xFFFF) == 0u);
	ui_clip_clear(&g);
	CHECK(g.clip.x == 0 && g.clip.y == 0 && g.clip.w == W && g.clip.h == H);
	ui_fill(&g, -100, -100, 2000, 2000, 0xFFFF);
	CHECK(count(0xFFFF) == (unsigned)(W * H));
	CHECK(bad_calls == 0u);
}

/* ---- text ---- */

static const struct ui_gray_font *const smooth[UI_FACE_COUNT] = {
	&ui_inter_body, &ui_inter_body_bold, &ui_inter_small,
	&ui_inter_small_bold, &ui_inter_title,
};

static void test_font_data(void)
{
	for (unsigned f = 0; f < UI_FACE_COUNT; f++) {
		const struct ui_gray_font *t = smooth[f];
		const struct ui_glyph *hh = &t->glyph['H' - UI_GLYPH_FIRST];
		unsigned off = 0;

		CHECK(t->base < t->height && t->cap <= t->base);
		CHECK(-hh->y == t->cap && hh->y + hh->h == 0);
		for (unsigned k = 0; k < UI_GLYPH_COUNT; k++) {
			const struct ui_glyph *gl = &t->glyph[k];

			CHECK(gl->off == off);
			off += ((unsigned)gl->w * gl->h + 1u) / 2u;
			CHECK(gl->adv > 0u && gl->adv < 24u);
		}
		/* the space has no ink */
		CHECK(t->glyph[0].w == 0u && t->glyph[0].h == 0u);
	}
	/* the faces differ as they should */
	CHECK(ui_inter_body_bold.glyph['m' - UI_GLYPH_FIRST].adv >=
	      ui_inter_body.glyph['m' - UI_GLYPH_FIRST].adv);
	CHECK(ui_inter_title.height > ui_inter_body.height);
	CHECK(ui_inter_small.height < ui_inter_body.height);
}

static void test_metrics(void)
{
	struct ui_gfx g;
	static const char s[] = "Settings 42";
	const size_t n = sizeof s - 1u;

	ui_gfx_init(&g, &ops, W, H);
	for (unsigned f = 0; f < UI_FACE_COUNT; f++) {
		const struct ui_gray_font *t = smooth[f];
		int w = 0;

		for (size_t k = 0; k < n; k++)
			w += t->glyph[(unsigned char)s[k] - UI_GLYPH_FIRST].adv;
		CHECK(ui_text_width(&g, (enum ui_face)f, s, n) == w);
		CHECK(ui_face_height(&g, (enum ui_face)f) == t->height);
		CHECK(ui_face_base(&g, (enum ui_face)f) == t->base);
		CHECK(ui_face_cap(&g, (enum ui_face)f) == t->cap);
		/* the pen past the text */
		CHECK(ui_text(&g, 7, 9, (enum ui_face)f, s, n, 0xFFFF) == 7 + w);
		CHECK(ui_text(&g, -700, 9, (enum ui_face)f, s, n, 0xFFFF) == -700 + w);
		CHECK(ui_text_width(&g, (enum ui_face)f, s, 0) == 0);
	}
	CHECK(bad_calls == 0u);
}

/* Characters outside 0x20..0x7E draw, and measure, as '?'. */
static void test_unknown(void)
{
	static const char odd[] = "\x01\x7f\x80\xff\t\n";
	struct ui_gfx g;

	ui_gfx_init(&g, &ops, W, H);
	for (unsigned f = 0; f < UI_FACE_COUNT; f++) {
		clear();
		ui_text(&g, 10, 10, (enum ui_face)f, "??????", 6, 0xFFFF);
		keep();
		clear();
		ui_text(&g, 10, 10, (enum ui_face)f, odd, 6, 0xFFFF);
		CHECK(memcmp(px, shot, sizeof px) == 0);
		CHECK(count(0xFFFF) > 0u);
		CHECK(ui_text_width(&g, (enum ui_face)f, odd, 6) ==
		      ui_text_width(&g, (enum ui_face)f, "??????", 6));
	}
}

/* A smooth glyph is its coverage, blended. */
static void test_smooth_glyphs(void)
{
	struct ui_gfx g;
	const struct ui_glyph *gl = &ui_inter_body.glyph['g' - UI_GLYPH_FIRST];
	bool ok = true;
	unsigned partial = 0;

	ui_gfx_init(&g, &ops, W, H);
	clear();
	ui_text(&g, 40, 50, UI_FACE_BODY, "g", 1, 0xFFFF);
	for (int j = -4; j < 24; j++)
		for (int i = -4; i < 20; i++) {
			int gi = i - gl->x, gj = j - (ui_inter_body.base + gl->y);
			unsigned cov = 0;

			if (gi >= 0 && gj >= 0 && gi < gl->w && gj < gl->h) {
				unsigned k = (unsigned)(gj * gl->w + gi);
				unsigned v = ui_inter_body.bits[gl->off + k / 2u];

				cov = (k & 1u) ? v & 0xFu : v >> 4;
			}
			ok &= px[50 + j][40 + i] == ref_mix(BG, 0xFFFF, cov * 17u);
			partial += cov != 0u && cov != 15u;
		}
	CHECK(ok);
	CHECK(partial > 0u);	/* anti-aliased */
	CHECK(gl->y + gl->h > 0);	/* a descender */
}

/* Text clipped at each edge of a clip and of the screen draws exactly the
 * unclipped text's pixels inside the clip, in every face. */
static void test_clip_text(void)
{
	static const char s[] = "Wgjy|Q@ Hold 5 s";
	static const int clips[][4] = {
		{ 0, 0, W, H }, { 23, 21, 61, 9 }, { 50, 0, 3, H }, { 0, 26, W, 1 },
	};
	struct ui_gfx g;
	bool ok = true;

	{
		ui_gfx_init(&g, &ops, W, H);
		for (unsigned f = 0; f < UI_FACE_COUNT; f++)
			for (unsigned c = 0; c < ARRAY_LEN(clips); c++)
				for (int dx = -30; dx <= 30; dx += 7)
					for (int dy = -14; dy <= 14; dy += 3) {
						int x = clips[c][0] + dx, y = clips[c][1] + dy;

						ui_clip_clear(&g);
						clear();
						ui_text(&g, x, y, (enum ui_face)f, s, sizeof s - 1u, 0xFFFF);
						ui_text(&g, x + 40, y + 2, (enum ui_face)f, s, sizeof s - 1u, 0xF800);
						keep();
						ui_clip(&g, clips[c][0], clips[c][1], clips[c][2], clips[c][3]);
						clear();
						ui_text(&g, x, y, (enum ui_face)f, s, sizeof s - 1u, 0xFFFF);
						ui_text(&g, x + 40, y + 2, (enum ui_face)f, s, sizeof s - 1u, 0xF800);
						ok &= same_clipped(clips[c][0], clips[c][1],
								   clips[c][2], clips[c][3]);
					}
	}
	CHECK(ok);
	/* at the screen's right and bottom edges */
	ui_gfx_init(&g, &ops, W, H);
	clear();
	ui_text(&g, W - 20, H - 6, UI_FACE_TITLE, s, sizeof s - 1u, 0xFFFF);
	ui_text(&g, -9, -7, UI_FACE_TITLE, s, sizeof s - 1u, 0xFFFF);
	CHECK(count(0xFFFF) > 0u);
	CHECK(bad_calls == 0u);
}

/* ---- icons ---- */

static void test_icons(void)
{
	struct ui_gfx g;
	bool ok = true, inked = true;

	ui_gfx_init(&g, &ops, W, H);
	clear();
	for (unsigned k = 0; k < UI_ICON_COUNT; k++)
		ui_icon(&g, (enum ui_icon)k, (int)(4u + 16u * k), 7, 0xFFFF);
	for (unsigned k = 0; k < UI_ICON_COUNT; k++) {
		const uint16_t *rows = ui_icon_rows((enum ui_icon)k);
		unsigned n = 0;

		for (unsigned j = 0; j < UI_ICON_SIZE; j++) {
			ok &= rows[j] < 0x1000u;
			for (unsigned i = 0; i < UI_ICON_SIZE; i++) {
				bool on = (rows[j] >> (11u - i)) & 1u;

				ok &= (px[7 + j][4 + 16 * k + i] == 0xFFFF) == on;
				n += on;
			}
		}
		inked &= n > 8u;
	}
	CHECK(ok);
	CHECK(inked);
	CHECK(ui_icon_rows(UI_ICON_COUNT) == NULL);
	clear();
	ui_icon(&g, UI_ICON_COUNT, 0, 0, 0xFFFF);
	CHECK(count(0xFFFF) == 0u);

	/* clipped at each edge */
	ok = true;
	for (unsigned k = 0; k < UI_ICON_COUNT; k++)
		for (int dx = -13; dx <= 13; dx++)
			for (int dy = -13; dy <= 13; dy += 2) {
				ui_clip_clear(&g);
				clear();
				ui_icon(&g, (enum ui_icon)k, 100 + dx, 60 + dy, 0xFFFF);
				ui_icon(&g, (enum ui_icon)k, 106 + dx, 64 + dy, 0x001F);
				keep();
				ui_clip(&g, 100, 60, 12, 12);
				clear();
				ui_icon(&g, (enum ui_icon)k, 100 + dx, 60 + dy, 0xFFFF);
				ui_icon(&g, (enum ui_icon)k, 106 + dx, 64 + dy, 0x001F);
				ok &= same_clipped(100, 60, 12, 12);
			}
	CHECK(ok);
	ui_clip_clear(&g);
	clear();
	ui_icon(&g, UI_ICON_WARNING, -6, -6, 0xFFFF);
	ui_icon(&g, UI_ICON_WARNING, W - 6, H - 6, 0xFFFF);
	CHECK(count(0xFFFF) > 0u);
	CHECK(bad_calls == 0u);
}

int main(void)
{
	RUN(test_palettes);
	RUN(test_contrast);
	RUN(test_mix);
	RUN(test_display_blend);
	RUN(test_boxes);
	RUN(test_clip_rects);
	RUN(test_font_data);
	RUN(test_metrics);
	RUN(test_unknown);
	RUN(test_smooth_glyphs);
	RUN(test_clip_text);
	RUN(test_icons);
	return check_summary("test_ui_gfx");
}
