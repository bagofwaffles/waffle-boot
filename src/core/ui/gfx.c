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
	[UI_SCHEME_EMBER] = {
		.bg = C565(0x140C08u), .panel = C565(0x2A1A12u),
		.line = C565(0x3E2A20u), .text = C565(0xF4E8E0u),
		.dim = C565(0xA89080u), .faint = C565(0x543E32u),
		.acc = C565(0xFF7A1Fu), .ink = C565(0x180800u),
		.danger = C565(0xFF3366u), .ok = C565(0x8FD870u),
	},
	[UI_SCHEME_MOSS] = {
		.bg = C565(0x141A15u), .panel = C565(0x223024u),
		.line = C565(0x344238u), .text = C565(0xE4EDE5u),
		.dim = C565(0x92A696u), .faint = C565(0x48584Cu),
		.acc = C565(0x8FD694u), .ink = C565(0x0E1F10u),
		.danger = C565(0xFF6B5Eu), .ok = C565(0xD2E870u),
	},
	[UI_SCHEME_GLACIER] = {
		.bg = C565(0x0A1424u), .panel = C565(0x16263Eu),
		.line = C565(0x243852u), .text = C565(0xE6F2FFu),
		.dim = C565(0x8AA2BEu), .faint = C565(0x364A62u),
		.acc = C565(0x8CD8FFu), .ink = C565(0x04223Au),
		.danger = C565(0xFF6F7Au), .ok = C565(0x7FE3B0u),
	},
	[UI_SCHEME_PHOSPHOR] = {
		.bg = C565(0x000000u), .panel = C565(0x0C240Cu),
		.line = C565(0x144014u), .text = C565(0x66FF66u),
		.dim = C565(0x2FA82Fu), .faint = C565(0x1E501Eu),
		.acc = C565(0xA8FFA8u), .ink = C565(0x002000u),
		.danger = C565(0xFF5533u), .ok = C565(0x66FF66u),
	},
	[UI_SCHEME_GRAPE] = {
		.bg = C565(0x1A1024u), .panel = C565(0x2C1E3Eu),
		.line = C565(0x3E2E54u), .text = C565(0xF0E8FAu),
		.dim = C565(0xA694BEu), .faint = C565(0x504068u),
		.acc = C565(0xC9A2FFu), .ink = C565(0x1E0A36u),
		.danger = C565(0xFF6B8Au), .ok = C565(0x7FE0A6u),
	},
	[UI_SCHEME_COBALT] = {
		.bg = C565(0x101722u), .panel = C565(0x1E2A3Cu),
		.line = C565(0x2D3C54u), .text = C565(0xFFFFFFu),
		.dim = C565(0x96A4BAu), .faint = C565(0x3D4D66u),
		.acc = C565(0x3D8BFFu), .ink = C565(0x000A1Fu),
		.danger = C565(0xFF5C5Cu), .ok = C565(0x5CD6A0u),
	},
	[UI_SCHEME_COPPER] = {
		.bg = C565(0x1C130Eu), .panel = C565(0x2E2018u),
		.line = C565(0x453226u), .text = C565(0xF5E9DEu),
		.dim = C565(0xB29C8Au), .faint = C565(0x5A463Cu),
		.acc = C565(0xDB8E50u), .ink = C565(0x1C0E04u),
		.danger = C565(0xFF4A6Au), .ok = C565(0x9FD68Au),
	},
	[UI_SCHEME_NEON] = {
		.bg = C565(0x050308u), .panel = C565(0x1C1026u),
		.line = C565(0x301C3Eu), .text = C565(0xF5F0FFu),
		.dim = C565(0x6FCFDCu), .faint = C565(0x402E50u),
		.acc = C565(0xFF2BD6u), .ink = C565(0x1A0014u),
		.danger = C565(0xFF5A2Bu), .ok = C565(0x2BF0FFu),
	},
	[UI_SCHEME_SLATE] = {
		.bg = C565(0x2B3138u), .panel = C565(0x3B444Eu),
		.line = C565(0x4E5864u), .text = C565(0xEEF2F5u),
		.dim = C565(0xAEB8C2u), .faint = C565(0x606B77u),
		.acc = C565(0x5FB3A8u), .ink = C565(0x0F2522u),
		.danger = C565(0xFF7A70u), .ok = C565(0x9BD88Eu),
	},
	[UI_SCHEME_DUNE] = {
		.bg = C565(0xEFE3CCu), .panel = C565(0xE0CFAEu),
		.line = C565(0xC9B795u), .text = C565(0x3A2616u),
		.dim = C565(0x76604Cu), .faint = C565(0xBFAE8Eu),
		.acc = C565(0xB84F2Au), .ink = C565(0xFFFFFFu),
		.danger = C565(0x9E1240u), .ok = C565(0x2E7D4Au),
	},
	[UI_SCHEME_SAKURA] = {
		.bg = C565(0xFBF1F3u), .panel = C565(0xF0DCE3u),
		.line = C565(0xDDC2CBu), .text = C565(0x3A1730u),
		.dim = C565(0x7E5E78u), .faint = C565(0xD2B4C0u),
		.acc = C565(0xBF3385u), .ink = C565(0xFFFFFFu),
		.danger = C565(0xB71C1Cu), .ok = C565(0x2F7D5Bu),
	},
	[UI_SCHEME_MINT] = {
		.bg = C565(0xE6F5EEu), .panel = C565(0xD1EADDu),
		.line = C565(0xB5D6C6u), .text = C565(0x1F302Au),
		.dim = C565(0x566C64u), .faint = C565(0xA9CBBBu),
		.acc = C565(0x0B7A72u), .ink = C565(0xFFFFFFu),
		.danger = C565(0xC62828u), .ok = C565(0x2E7D32u),
	},
};

static const char *const scheme_names[UI_SCHEME_COUNT] = {
	"Amber", "Mono", "Paper", "Night", "Ember", "Moss", "Glacier", "Phosphor",
	"Grape", "Cobalt", "Copper", "Neon", "Slate", "Dune", "Sakura", "Mint",
};

const struct ui_palette *ui_palette(enum ui_scheme s)
{
	return &palettes[(unsigned)s < UI_SCHEME_COUNT ? s : UI_SCHEME_AMBER];
}

const char *ui_scheme_name(enum ui_scheme s)
{
	return scheme_names[(unsigned)s < UI_SCHEME_COUNT ? s : UI_SCHEME_AMBER];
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

void ui_gfx_init(struct ui_gfx *g, const struct ui_draw_ops *ops, int width, int height)
{
	g->ops = ops;
	g->width = width > 0 ? width : 0;
	g->height = height > 0 ? height : 0;
	g->size = UI_SIZE_NORMAL;
	ui_clip_clear(g);
}

void ui_gfx_set_size(struct ui_gfx *g, enum ui_text_size size)
{
	g->size = (uint8_t)((unsigned)size <= UI_SIZE_CONSOLE ? size : UI_SIZE_NORMAL);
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

enum mask_kind { MASK_GRAY, MASK_BITS, MASK_ICON };

/* A mask w x h pixels wide, its rows in one of the forms above. */
struct mask {
	enum mask_kind kind;
	const uint8_t *b8;	/* gray: the nibbles; bits: a byte a row, or NULL */
	const uint16_t *b16;	/* bits, icon: a word a row */
	int w, h;
	int bold;		/* bits: 1 draws them again a pixel to the right */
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
	case MASK_BITS: {
		/* w counts the bold pixel past the row's bits */
		const unsigned row = m->b8 != NULL ? m->b8[j] : m->b16[j];
		const unsigned r = m->bold != 0 ? row << 1 | row : row;

		return ((r >> (unsigned)(m->w - 1 - i)) & 1u) * 255u;
	}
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

/* Each size's faces; Large shares Bold 18 and Bold 16 with Normal. */
static const struct ui_gray_font *const faces[UI_SIZE_COUNT][UI_FACE_COUNT] = {
	{ &ui_inter_body, &ui_inter_body_bold, &ui_inter_small,
	  &ui_inter_small_bold, &ui_inter_title },
	{ &ui_inter_s_body, &ui_inter_s_body_bold, &ui_inter_s_small,
	  &ui_inter_s_small_bold, &ui_inter_s_title },
	{ &ui_inter_l_body, &ui_inter_title, &ui_inter_l_small,
	  &ui_inter_body_bold, &ui_inter_l_title },
};

/* The console look's faces: each character's cell, the baseline's row and
 * a capital's height. */
struct cell {
	uint8_t w, h, base, cap;
};

static const struct cell *cell_of(const struct ui_gfx *g, enum ui_face face)
{
	static const struct cell body = { WB_FONT_W, WB_FONT_H, 12, 10 };
	static const struct cell title = { WB_TITLE_W, WB_TITLE_H, 14, 14 };

	return g->size != UI_SIZE_CONSOLE ? NULL : face == UI_FACE_TITLE ? &title : &body;
}

/* A face's glyphs at g's size; out of range: the body's. */
static const struct ui_gray_font *face_of(const struct ui_gfx *g, enum ui_face face)
{
	const unsigned s = g->size < UI_SIZE_COUNT ? g->size : UI_SIZE_NORMAL;

	return faces[s][(unsigned)face < UI_FACE_COUNT ? face : UI_FACE_BODY];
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
	const struct cell *c = cell_of(g, face);

	return c != NULL ? c->w : face_of(g, face)->glyph[k].adv;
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
	const struct cell *c = cell_of(g, face);

	return c != NULL ? c->h : face_of(g, face)->height;
}

int ui_face_base(const struct ui_gfx *g, enum ui_face face)
{
	const struct cell *c = cell_of(g, face);

	return c != NULL ? c->base : face_of(g, face)->base;
}

int ui_face_cap(const struct ui_gfx *g, enum ui_face face)
{
	const struct cell *c = cell_of(g, face);

	return c != NULL ? c->cap : face_of(g, face)->cap;
}

/* Glyph i of a face, with the pen at x and the line box's top at y. */
static void glyph(struct ui_gfx *g, enum ui_face face, unsigned i, int x,
		  int y, uint16_t color)
{
	const struct cell *c = cell_of(g, face);
	const struct ui_gray_font *f = face_of(g, face);
	const struct ui_glyph *gl = &f->glyph[i];
	struct mask m = { MASK_GRAY, NULL, NULL, 0, 0, 0 };

	if (c != NULL) {
		m.kind = MASK_BITS;
		if (face == UI_FACE_TITLE)
			m.b16 = wb_display_title_font[i];
		else
			m.b8 = wb_display_font[i];
		m.bold = face == UI_FACE_BODY_BOLD;
		m.w = c->w + m.bold;
		m.h = c->h;
		draw_mask(g, x, y, &m, color);
		return;
	}
	m.b8 = f->bits + gl->off;
	m.w = gl->w;
	m.h = gl->h;
	x += gl->x;
	y += f->base + gl->y;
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
	m.bold = 0;
	draw_mask(g, x, y, &m, color);
}
