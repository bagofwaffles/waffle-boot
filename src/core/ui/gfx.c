/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's drawing layer (waffle/ui/gfx.h). Glyphs and icons go
 * out as alpha masks through ops->blend, clipped here; rectangles through
 * ops->base->fill.
 */
#include "waffle/ui/gfx.h"

#include <stdbool.h>

#include "waffle/display/display.h"
#include "waffle/ui/fonts.h"

/* An sRGB color 0xRRGGBB in RGB565, as the style guide converts them. */
#define C565(v) ((uint16_t)((((v) >> 19) & 0x1Fu) << 11 | \
			    (((v) >> 10) & 0x3Fu) << 5 | (((v) >> 3) & 0x1Fu)))

static const struct ui_palette palettes[UI_SCHEME_COUNT] = {
	[UI_SCHEME_AMBER] = {
		.bg = S15_BLACK, .panel = C565(0x1C1C1Cu), .line = S15_RULE,
		.text = S15_TEXT, .dim = S15_DIM, .faint = S15_UNLIT,
		.acc = S15_AMBER, .ink = S15_BLACK, .danger = S15_RED,
		.ok = S15_GREEN,
	},
	[UI_SCHEME_MONO] = {
		.bg = C565(0x000000u), .panel = C565(0x1E1E1Eu),
		.line = C565(0x3A3A3Au), .text = C565(0xF0F0F0u),
		.dim = C565(0x909090u), .faint = C565(0x4A4A4Au),
		.acc = C565(0xE8E8E8u), .ink = C565(0x000000u),
		.danger = C565(0xBDBDBDu), .ok = C565(0xA5A5A5u),
	},
	[UI_SCHEME_PAPER] = {
		.bg = C565(0xE9E6DCu), .panel = C565(0xDAD6C8u),
		.line = C565(0xB9B4A4u), .text = C565(0x16150Fu),
		.dim = C565(0x6A675Bu), .faint = C565(0xA8A493u),
		.acc = C565(0xE2571Cu), .ink = C565(0xFFFFFFu),
		.danger = C565(0xC81E1Eu), .ok = C565(0x1F8A4Cu),
	},
	[UI_SCHEME_NIGHT] = {
		.bg = C565(0x0B1020u), .panel = C565(0x151C36u),
		.line = C565(0x27325Au), .text = C565(0xE6ECFFu),
		.dim = C565(0x8794C4u), .faint = C565(0x3D4877u),
		.acc = C565(0x6EE7C8u), .ink = C565(0x06231Cu),
		.danger = C565(0xFF6B7Du), .ok = C565(0x6EE7C8u),
	},
};

static const char *const scheme_names[UI_SCHEME_COUNT] = {
	"Amber", "Mono", "Paper", "Night",
};

static const char *const font_names[UI_FONT_COUNT] = { "Spleen", "Smooth" };

const struct ui_palette *ui_palette(enum ui_scheme s)
{
	return &palettes[(unsigned)s < UI_SCHEME_COUNT ? s : UI_SCHEME_AMBER];
}

const char *ui_scheme_name(enum ui_scheme s)
{
	return scheme_names[(unsigned)s < UI_SCHEME_COUNT ? s : UI_SCHEME_AMBER];
}

const char *ui_font_name(enum ui_font f)
{
	return font_names[(unsigned)f < UI_FONT_COUNT ? f : UI_FONT_SPLEEN];
}

static unsigned mix_channel(unsigned d, unsigned c, unsigned a)
{
	return (c * a + d * (255u - a) + 127u) / 255u;
}

uint16_t ui_mix(uint16_t dst, uint16_t color, unsigned a)
{
	unsigned r, gr, b;

	if (a >= 255u)
		return color;
	r = mix_channel((unsigned)dst >> 11, (unsigned)color >> 11, a);
	gr = mix_channel(((unsigned)dst >> 5) & 0x3Fu,
			 ((unsigned)color >> 5) & 0x3Fu, a);
	b = mix_channel((unsigned)dst & 0x1Fu, (unsigned)color & 0x1Fu, a);
	return (uint16_t)(r << 11 | gr << 5 | b);
}

/* ---- the context and the clip ---- */

void ui_gfx_init(struct ui_gfx *g, const struct ui_draw_ops *ops,
		 enum ui_font font, int width, int height)
{
	g->ops = ops;
	g->font = (unsigned)font < UI_FONT_COUNT ? font : UI_FONT_SPLEEN;
	g->width = width > 0 ? width : 0;
	g->height = height > 0 ? height : 0;
	ui_clip_clear(g);
}

void ui_clip_clear(struct ui_gfx *g)
{
	g->clip.x = 0;
	g->clip.y = 0;
	g->clip.w = g->width;
	g->clip.h = g->height;
}

/* [*a, *a + *n) cut to [lo, hi); false when nothing is left. */
static bool cut(int *a, int *n, int lo, int hi)
{
	long b = (long)*a + *n;

	if (*n <= 0 || b <= lo || *a >= hi)
		return false;
	if (*a < lo)
		*a = lo;
	if (b > hi)
		b = hi;
	*n = (int)(b - *a);
	return true;
}

void ui_clip(struct ui_gfx *g, int x, int y, int w, int h)
{
	if (!cut(&x, &w, 0, g->width) || !cut(&y, &h, 0, g->height)) {
		x = y = w = h = 0;
	}
	g->clip.x = x;
	g->clip.y = y;
	g->clip.w = w;
	g->clip.h = h;
}

/* The rectangle cut to the clip; false when nothing is left. */
static bool clipped(const struct ui_gfx *g, int *x, int *y, int *w, int *h)
{
	return cut(x, w, g->clip.x, g->clip.x + g->clip.w) &&
	       cut(y, h, g->clip.y, g->clip.y + g->clip.h);
}

/* ---- rectangles ---- */

void ui_fill(struct ui_gfx *g, int x, int y, int w, int h, uint16_t color)
{
	const struct s15_draw_ops *d = g->ops->base;

	if (clipped(g, &x, &y, &w, &h))
		d->fill(d->ctx, (uint16_t)x, (uint16_t)y, (uint16_t)w,
			(uint16_t)h, color);
}

/* The pixels a row of a box leaves out at each end: row j of h, corner
 * radius r (0..2). */
static int inset(int j, int h, unsigned r)
{
	int k = j < h - 1 - j ? j : h - 1 - j;

	if (r >= 2u)
		return k == 0 ? 2 : k == 1 ? 1 : 0;
	if (r == 1u)
		return k == 0 ? 1 : 0;
	return 0;
}

/* How many rows from row j on share its inset, and its side of the edge
 * between an outline's top or bottom t rows and the rows between them. */
static int run(int j, int h, unsigned r, int t)
{
	int in = inset(j, h, r), n = 1;
	bool band = j < t || j >= h - t;

	while (j + n < h && inset(j + n, h, r) == in &&
	       (j + n < t || j + n >= h - t) == band)
		n++;
	return n;
}

void ui_box(struct ui_gfx *g, int x, int y, int w, int h, unsigned r,
	    uint16_t color)
{
	int j = 0;

	while (j < h) {
		int in = inset(j, h, r), n = run(j, h, r, h);

		ui_fill(g, x + in, y + j, w - 2 * in, n, color);
		j += n;
	}
}

void ui_frame(struct ui_gfx *g, int x, int y, int w, int h, unsigned t,
	      unsigned r, uint16_t color)
{
	int j = 0, th = (int)(t < 0x7FFFu ? t : 0x7FFFu);

	if (th == 0)
		return;
	while (j < h) {
		int in = inset(j, h, r), n = run(j, h, r, th);

		if (j < th || j >= h - th) {
			ui_fill(g, x + in, y + j, w - 2 * in, n, color);
		} else {
			ui_fill(g, x + in, y + j, th, n, color);
			ui_fill(g, x + w - in - th, y + j, th, n, color);
		}
		j += n;
	}
}

/* ---- masks: glyphs and icons ---- */

enum mask_kind { MASK_GRAY, MASK_SPLEEN, MASK_SPLEEN_BOLD, MASK_TITLE, MASK_ICON };

/* A mask w x h pixels wide, its rows in one of the forms above. */
struct mask {
	enum mask_kind kind;
	const uint8_t *b8;	/* gray: the nibbles; Spleen: a byte a row */
	const uint16_t *b16;	/* title, icon: a word a row */
	int w, h;
};

/* Pixel (i, j) of the mask as an alpha, 0..255. */
static unsigned alpha_at(const struct mask *m, int i, int j)
{
	switch (m->kind) {
	case MASK_GRAY: {
		unsigned k = (unsigned)(j * m->w + i);
		unsigned v = m->b8[k / 2u];

		return ((k & 1u) ? v & 0xFu : v >> 4) * 17u;
	}
	case MASK_SPLEEN_BOLD: {
		/* the glyph drawn at i and again at i + 1: 9 columns */
		unsigned row = (unsigned)m->b8[j] << 1 | m->b8[j];

		return ((row >> (WB_FONT_W - (unsigned)i)) & 1u) * 255u;
	}
	case MASK_SPLEEN:
		return (((unsigned)m->b8[j] >> (WB_FONT_W - 1u - (unsigned)i)) & 1u) *
		       255u;
	case MASK_TITLE:
		return (((unsigned)m->b16[j] >> (WB_TITLE_W - 1u - (unsigned)i)) &
			1u) * 255u;
	case MASK_ICON:
		return (((unsigned)m->b16[j] >> (unsigned)(UI_ICON_SIZE - 1 - i)) &
			1u) * 255u;
	default:
		return 0;
	}
}

/* The masks go out in bands of rows of at most this many pixels; no mask
 * is wider (tools/gray2c.py keeps glyphs under 64 pixels wide). */
#define MASK_BUF 96

static void draw_mask(struct ui_gfx *g, int x, int y, const struct mask *m,
		      uint16_t color)
{
	uint8_t buf[MASK_BUF];
	int cx = x, cy = y, cw = m->w, ch = m->h, band, j0;

	if (!clipped(g, &cx, &cy, &cw, &ch))
		return;
	if (cw > MASK_BUF)
		cw = MASK_BUF;
	band = MASK_BUF / cw;
	for (j0 = 0; j0 < ch; j0 += band) {
		int ph = ch - j0 < band ? ch - j0 : band, i, j;
		bool any = false;

		for (j = 0; j < ph; j++)
			for (i = 0; i < cw; i++) {
				unsigned a = alpha_at(m, cx - x + i, cy - y + j0 + j);

				buf[j * cw + i] = (uint8_t)a;
				if (a != 0u)
					any = true;
			}
		if (any)
			g->ops->blend(g->ops->ctx, (uint16_t)cx,
				      (uint16_t)(cy + j0), (uint16_t)cw,
				      (uint16_t)ph, buf, color);
	}
}

/* ---- text ---- */

static const struct ui_gray_font *const smooth[UI_FACE_COUNT] = {
	&ui_inter_body, &ui_inter_body_bold, &ui_inter_small,
	&ui_inter_small_bold, &ui_inter_title,
};

static bool smooth_face(const struct ui_gfx *g, enum ui_face face)
{
	return g->font == UI_FONT_SMOOTH && (unsigned)face < UI_FACE_COUNT;
}

/* A character's index in the fonts: '?' for one they do not hold. */
static unsigned glyph_index(char c)
{
	unsigned ch = (unsigned char)c;

	if (ch < UI_GLYPH_FIRST || ch >= UI_GLYPH_FIRST + UI_GLYPH_COUNT)
		ch = '?';
	return ch - UI_GLYPH_FIRST;
}

static int advance(const struct ui_gfx *g, enum ui_face face, unsigned k)
{
	if (smooth_face(g, face))
		return smooth[face]->glyph[k].adv;
	return face == UI_FACE_TITLE ? (int)WB_TITLE_W : (int)WB_FONT_W;
}

int ui_text_width(const struct ui_gfx *g, enum ui_face face, const char *s,
		  size_t n)
{
	int w = 0;
	size_t k;

	for (k = 0; k < n; k++)
		w += advance(g, face, glyph_index(s[k]));
	return w;
}

int ui_face_height(const struct ui_gfx *g, enum ui_face face)
{
	if (smooth_face(g, face))
		return smooth[face]->height;
	return face == UI_FACE_TITLE ? (int)WB_TITLE_H : (int)WB_FONT_H;
}

/* Spleen's baseline is under row 11 of its 16; the title cut's under
 * row 13 of its 17, its capitals 14 tall. */
int ui_face_base(const struct ui_gfx *g, enum ui_face face)
{
	if (smooth_face(g, face))
		return smooth[face]->base;
	return face == UI_FACE_TITLE ? 14 : 12;
}

int ui_face_cap(const struct ui_gfx *g, enum ui_face face)
{
	if (smooth_face(g, face))
		return smooth[face]->cap;
	return face == UI_FACE_TITLE ? 14 : 10;
}

/* Glyph i of a face, with the pen at x and the line box's top at y. */
static void glyph(struct ui_gfx *g, enum ui_face face, unsigned i, int x,
		  int y, uint16_t color)
{
	struct mask m = { MASK_GRAY, NULL, NULL, 0, 0 };

	if (smooth_face(g, face)) {
		const struct ui_gray_font *f = smooth[face];
		const struct ui_glyph *gl = &f->glyph[i];

		m.b8 = f->bits + gl->off;
		m.w = gl->w;
		m.h = gl->h;
		x += gl->x;
		y += f->base + gl->y;
	} else if (face == UI_FACE_TITLE) {
		m.kind = MASK_TITLE;
		m.b16 = wb_display_title_font[i];
		m.w = (int)WB_TITLE_W;
		m.h = (int)WB_TITLE_H;
	} else {
		bool bold = face == UI_FACE_BODY_BOLD ||
			    face == UI_FACE_SMALL_BOLD;

		m.kind = bold ? MASK_SPLEEN_BOLD : MASK_SPLEEN;
		m.b8 = wb_display_font[i];
		m.w = (int)WB_FONT_W + (bold ? 1 : 0);
		m.h = (int)WB_FONT_H;
	}
	if (m.w > 0 && m.h > 0)
		draw_mask(g, x, y, &m, color);
}

int ui_text(struct ui_gfx *g, int x, int y, enum ui_face face,
	    const char *s, size_t n, uint16_t color)
{
	size_t k;

	for (k = 0; k < n; k++) {
		unsigned i = glyph_index(s[k]);

		glyph(g, face, i, x, y, color);
		x += advance(g, face, i);
	}
	return x;
}

/* ---- icons ---- */

void ui_icon(struct ui_gfx *g, enum ui_icon id, int x, int y,
	     uint16_t color)
{
	struct mask m;

	m.b16 = ui_icon_rows(id);
	if (m.b16 == NULL)
		return;
	m.kind = MASK_ICON;
	m.b8 = NULL;
	m.w = UI_ICON_SIZE;
	m.h = UI_ICON_SIZE;
	draw_mask(g, x, y, &m, color);
}
