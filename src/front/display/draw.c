/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The front's screens: the boot logo, with no text (S-15.132), the line
 * under it (S-13c.025), and recovery's in the boot menu's look
 * (wiki/Screen-Style-Guide.md). The drawing is a copy of the boot menu's
 * (src/core/ui/gfx.c, src/core/ui/view_draw.c) at its Large text and the
 * Amber scheme, trimmed: recovery reads no settings.
 */
#include "front/display/draw.h"

#include "front/display/panel.h"

_Static_assert(FR_FRAME_BYTES == FR_PANEL_FRAME_BYTES, "the panel's frame");
_Static_assert(FR_LINE_H == FR_PANEL_LINE_COLS && FR_LINE_BYTES == FR_PANEL_LINE_BYTES,
	       "the logo line's band");

#define FB_COLS 224u	/* FR_PANEL_COLS */
#define X_ICON  18u	/* from an icon's side to the text after it */
#define CHIP_H  18u
#define CHIP_PAD 5u	/* a chip's text from its side */

/* ---- colors ---- */

struct pal {
	uint16_t bg, panel, line, faint;
	uint16_t ink[FR_INK_COUNT];
};

/* RGB565, and the same mixed with black: 150 of 255 of it, as the boot
 * menu darkens what lies under a sheet. */
#define DARK1(v, m, s) (((((v) >> (s)) & (m)) * 105u + 127u) / 255u << (s))
#define DARK(v) ((uint16_t)(DARK1(v, 0x1Fu, 11) | DARK1(v, 0x3Fu, 5) | DARK1(v, 0x1Fu, 0)))
#define BLACK  0x0000u
#define WHITE  0xffffu
#define LOGO   0x5acbu		/* the logo's outlined squares */
#define PANEL  0x18e3u
#define LINE   0x39c7u
#define FAINT  0x4a49u
#define TEXT   0xef5du
#define DIM    0x8c71u
#define ACC    0xfd84u
#define OK     0x56ceu
#define DANGER 0xfa88u

static const struct pal pals[2] = {
	{ BLACK, PANEL, LINE, FAINT, { TEXT, DIM, ACC, OK, DANGER } },
	{ BLACK, DARK(PANEL), DARK(LINE), DARK(FAINT),
	  { DARK(TEXT), DARK(DIM), DARK(ACC), DARK(OK), DARK(DANGER) } },
};

/* ---- the screen's content ---- */

static void put_text(char *dst, size_t max, const char *src)
{
	size_t n = 0;

	for (; n < max && src[n] != '\0'; n++)
		dst[n] = src[n];
	dst[n] = '\0';
}

void fr_screen_logo(struct fr_screen *s)
{
	/* S-15.132: the logo alone, as the hand-over frame has it */
	fr_fill(s, 0, sizeof *s);
	s->kind = FR_SCREEN_LOGO;
}

void fr_screen_text(struct fr_screen *s, const char *head)
{
	fr_fill(s, 0, sizeof *s);
	s->kind = FR_SCREEN_TEXT;
	put_text(s->head, FR_HEAD_MAX, head);
}

bool fr_screen_row(struct fr_screen *s, unsigned y, unsigned h, enum fr_ink ink, const char *text)
{
	struct fr_row *r = &s->row[s->nrows];

	if (s->nrows >= FR_ROWS)
		return false;
	s->nrows++;
	r->y = (uint8_t)y;
	r->h = (uint8_t)h;
	r->ink = (uint8_t)ink;
	put_text(r->text, FR_ROW_MAX, text);
	return true;
}

void fr_screen_bar(struct fr_screen *s, unsigned pm)
{
	s->bar_row = s->nrows;
	s->bar_pm = (uint16_t)(pm > 1000u ? 1000u : pm);
}

void fr_screen_soft(struct fr_screen *s, unsigned k, enum fr_ink ink, const char *label)
{
	s->soft_ink[k & 3u] = (uint8_t)ink;
	put_text(s->soft[k & 3u], FR_SOFT_MAX, label);
}

void fr_screen_sheet(struct fr_screen *s, unsigned cell, unsigned pm, const char *title)
{
	s->sheet = 1;
	s->hold_cell = (uint8_t)(cell & 3u);
	s->hold_pm = (uint16_t)(pm > 1000u ? 1000u : pm);
	put_text(s->sheet_title, FR_SHEET_MAX, title);
}

void fr_screen_sheet_row(struct fr_screen *s, enum fr_ink ink, const char *text)
{
	const unsigned k = s->sheet - 1u;

	if (s->sheet == 0u || k >= FR_SHEET_ROWS)
		return;
	s->sheet++;
	s->sheet_ink[k] = (uint8_t)ink;
	put_text(s->sheet_text[k], FR_SHEET_MAX, text);
}

size_t fr_text_dec(char *out, uint32_t v)
{
	char t[10];
	size_t n = 0, i;

	do {
		t[n++] = (char)('0' + v % 10u);
		v /= 10u;
	} while (v != 0u);
	for (i = 0; i < n; i++)
		out[i] = t[n - 1u - i];
	return n;
}

/* S-10c.055's form, as s11_version_text() writes it, after a "v". */
size_t fr_text_version(char *out, const uint16_t v[4])
{
	size_t n = 0;

	out[n++] = 'v';
	n += fr_text_dec(out + n, v[0]);
	out[n++] = '.';
	n += fr_text_dec(out + n, v[1]);
	out[n++] = '.';
	n += fr_text_dec(out + n, v[2]);
	if (v[3] != 0u) {
		out[n++] = '+';
		n += fr_text_dec(out + n, v[3]);
	}
	return n;
}

/* ---- the painter ----
 *
 * Writes into the frame buffer window row by window row: screen (x, y) is
 * window row 479 - x, pixel y (S-13c.023), high byte first (S-13c.015).
 * It runs from L1 code, since the front runs with the caches off, divides
 * nothing for a pixel, and serves the link every few window rows and after
 * each glyph. */

/* A buffer of cols pixels a window row, and what of it may be drawn on. */
struct surface {
	uint8_t *buf;
	unsigned cols;
	int x0, x1, y0, y1;
};

FR_FAST static uint8_t *at(const struct surface *f, int x, int y)
{
	return f->buf + 2u * ((size_t)((int)FR_SCREEN_W - 1 - x) * f->cols + (size_t)y);
}

/* w x h pixels from (x, y) in color c. */
FR_FAST static void fill(const struct surface *f, int x, int y, int w, int h, uint16_t c)
{
	const uint8_t hi = (uint8_t)(c >> 8), lo = (uint8_t)c;
	int x1 = x + w, y1 = y + h;

	if (x < f->x0)
		x = f->x0;
	if (x1 > f->x1)
		x1 = f->x1;
	if (y < f->y0)
		y = f->y0;
	if (y1 > f->y1)
		y1 = f->y1;
	for (; x < x1; x++) {
		uint8_t *p = at(f, x, y);

		for (int k = y; k < y1; k++) {
			*p++ = hi;
			*p++ = lo;
		}
		if ((x & 3) == 0)
			fr_serve();
	}
}

/* A box's column c of w: how many pixels it leaves out at each end, for a
 * corner radius r of 0 to 2 (src/core/ui/gfx.c's inset()). */
FR_FAST static int inset(int c, int w, int r)
{
	const int k = c < w - 1 - c ? c : w - 1 - c;

	return k < r ? r - k : 0;
}

/* A filled box; with t not 0, its outline alone, t pixels wide. */
FR_FAST static void box(const struct surface *f, int x, int y, int w, int h, int t, int r,
			uint16_t color)
{
	for (int c = 0; c < w; c++) {
		const int in = inset(c, w, r);

		if (t == 0 || c < t || c >= w - t) {
			fill(f, x + c, y + in, 1, h - 2 * in, color);
		} else {
			fill(f, x + c, y + in, 1, t, color);
			fill(f, x + c, y + h - in - t, 1, t, color);
		}
	}
}

/* d and c mixed, n of 15 of c, each channel to the nearest: what
 * src/core/ui/gfx.c's ui_mix() gives for a coverage of n. 4370 / 65536 is
 * a fifteenth, exact for what a channel reaches. */
FR_FAST static uint16_t mix(uint16_t d, uint16_t c, unsigned n)
{
	const unsigned k = 15u - n;
	const unsigned r = ((c >> 11) * n + (d >> 11) * k + 7u) * 4370u >> 16;
	const unsigned g = (((c >> 5) & 0x3Fu) * n + ((d >> 5) & 0x3Fu) * k + 7u) * 4370u >> 16;
	const unsigned b = ((c & 0x1Fu) * n + (d & 0x1Fu) * k + 7u) * 4370u >> 16;

	return (uint16_t)(r << 11 | g << 5 | b);
}

/* A face in a color on the background it is mostly drawn on. */
struct pen {
	const struct fr_font *f;
	uint16_t fg, bg;
	uint16_t ramp[16];	/* bg to fg */
};

FR_FAST static void pen_set(struct pen *p, const struct fr_font *f, uint16_t fg, uint16_t bg)
{
	p->f = f;
	p->fg = fg;
	p->bg = bg;
	for (unsigned n = 0; n < 16u; n++)
		p->ramp[n] = mix(bg, fg, n);
}

FR_FAST static const struct fr_glyph *glyph_of(const struct fr_font *f, char ch)
{
	unsigned i = (uint8_t)ch;

	if (i < FR_GLYPH_FIRST || i >= FR_GLYPH_FIRST + FR_GLYPH_COUNT)
		i = '?';
	return &f->glyph[i - FR_GLYPH_FIRST];
}

/* A glyph over what is there, its pen at x and its baseline at row by:
 * returns its advance. */
FR_FAST static int glyph(const struct surface *f, const struct pen *p, int x, int by, char ch)
{
	const struct fr_glyph *g = glyph_of(p->f, ch);
	const uint8_t *bits = p->f->bits + g->off;
	const int y = by + g->y;
	int j0 = f->y0 - y, j1 = f->y1 - y;

	if (j0 < 0)
		j0 = 0;
	if (j1 > g->h)
		j1 = g->h;
	for (int i = 0; i < g->w; i++) {
		const int px = x + g->x + i;
		unsigned k = (unsigned)(j0 * g->w + i);
		uint8_t *o;

		if (px < f->x0 || px >= f->x1)
			continue;
		o = at(f, px, y + j0);
		for (int j = j0; j < j1; j++, k += g->w, o += 2) {
			const unsigned v = bits[k >> 1], n = (k & 1u) != 0u ? v & 15u : v >> 4;
			uint16_t c;

			if (n == 0u)
				continue;
			c = p->ramp[n];
			if (n != 15u) {
				/* the edge of the glyph before may be there */
				const uint16_t was = (uint16_t)((unsigned)o[0] << 8 | o[1]);

				if (was != p->bg)
					c = mix(was, p->fg, n);
			}
			o[0] = (uint8_t)(c >> 8);
			o[1] = (uint8_t)c;
		}
	}
	fr_serve();
	return g->adv;
}

/* The width of t up to its first control byte or its end. */
FR_FAST static int plain_w(const struct fr_font *f, const char *t)
{
	int w = 0;

	for (; (uint8_t)*t >= FR_GLYPH_FIRST; t++)
		w += glyph_of(f, *t)->adv;
	return w;
}

unsigned fr_text_width(const struct fr_font *f, const char *t)
{
	return (unsigned)plain_w(f, t);
}

/* The baseline's row of a text centered on row cy, by its capitals. */
FR_FAST static int base_at(const struct fr_font *f, int cy)
{
	return cy + f->cap / 2;
}

/* The plain part of t, its baseline for a center on row cy. */
FR_FAST static int text(const struct surface *f, const struct pen *p, int x, int cy, const char *t)
{
	const int by = base_at(p->f, cy);

	for (; (uint8_t)*t >= FR_GLYPH_FIRST; t++)
		x += glyph(f, p, x, by, *t);
	return x;
}

/* The boot menu's icons of the same names (src/core/ui/icons.c): 12 rows of
 * 12 pixels, bit 11 the leftmost. */
static const uint16_t icons[2][12] = {
	{ 0x060, 0x060, 0x090, 0x090, 0x168, 0x168, 0x264, 0x264, 0x402, 0x462, 0x801, 0xFFF },
	{ 0x000, 0x000, 0x003, 0x006, 0x00C, 0x018, 0x830, 0xC60, 0x6C0, 0x380, 0x100, 0x000 },
};

FR_FAST static void icon(const struct surface *f, unsigned i, int x, int cy, uint16_t c)
{
	if (i == 2u) {
		box(f, x + 3, cy - 3, 6, 6, 0, 1, c);	/* a step under way */
		return;
	}
	for (int dy = 0; i < 2u && dy < 12; dy++)
		for (int dx = 0; dx < 12; dx++)
			if (((unsigned)icons[i][dy] << dx & 0x800u) != 0u)
				fill(f, x + dx, cy - 6 + dy, 1, 1, c);
}

/* A text with its control bytes, from x and centered on row cy, on bg. */
FR_FAST static void rich(const struct surface *f, const struct pal *p, int x, int cy, uint16_t bg,
			 const struct fr_font *face, unsigned ink, const char *t)
{
	struct pen pen;

	pen_set(&pen, face, p->ink[ink < FR_INK_COUNT ? ink : 0u], bg);
	while (*t != '\0') {
		const uint8_t b = (uint8_t)*t;
		const uint8_t a = b == 0x01u || b == 0x07u || b == 0x0bu ? (uint8_t)t[1] : 1u;

		if (b >= FR_GLYPH_FIRST) {
			x = text(f, &pen, x, cy, t);
			while ((uint8_t)*t >= FR_GLYPH_FIRST)
				t++;
			continue;
		}
		if (a == 0u)
			return;		/* its argument is missing */
		t += b == 0x01u || b == 0x07u || b == 0x0bu ? 2 : 1;
		switch (b) {
		case 0x01u:
			pen_set(&pen, pen.f, p->ink[a <= FR_INK_COUNT ? a - 1u : 0u], bg);
			break;
		case 0x02u:
			pen.f = &fr_font_small;
			break;
		case 0x03u:
			pen.f = &fr_font_body;
			break;
		case 0x04u:
		case 0x05u: {
			const int w = plain_w(&fr_font_small, t) + 2 * (int)CHIP_PAD;
			const uint16_t on = b == 0x04u ? p->panel : bg;
			struct pen in;

			box(f, x, cy - (int)CHIP_H / 2, w, CHIP_H, b == 0x04u ? 0 : 1, 2,
			    b == 0x04u ? p->panel : pen.fg);
			pen_set(&in, &fr_font_small, pen.fg, on);
			(void)text(f, &in, x + (int)CHIP_PAD, cy, t);
			while ((uint8_t)*t >= FR_GLYPH_FIRST)
				t++;
			x += w;
			break;
		}
		case 0x07u:
			icon(f, a - 1u, x, cy, pen.fg);
			x += (int)X_ICON;
			break;
		case 0x0bu:
			x += glyph_of(pen.f, ' ')->adv;
			if (x < 4 * (int)a)
				x = 4 * (int)a;
			break;
		case 0x0cu:
			x = (int)FR_X_RIGHT - plain_w(pen.f, t);
			break;
		default:
			break;		/* FR_C_END: the chip took it in */
		}
	}
}

/* ---- the parts ---- */

FR_FAST static struct surface whole(uint8_t *buf)
{
	struct surface f;

	f.buf = buf;
	f.cols = FB_COLS;
	f.x0 = 0;
	f.x1 = (int)FR_SCREEN_W;
	f.y0 = 0;
	f.y1 = (int)FR_SCREEN_H;
	return f;
}

/* The heading and its rule: uv_heading()'s, in the danger ink. */
FR_FAST static void paint_head(const struct surface *f, const struct pal *p,
			       const struct fr_screen *s)
{
	const int cy = (int)FR_HEAD_H / 2 + 2;
	struct pen pen;
	int x;

	pen_set(&pen, &fr_font_small, p->ink[FR_INK_ERROR], p->bg);
	x = text(f, &pen, (int)FR_X_TEXT, cy, s->head) + 8;
	fill(f, x, cy, (int)FR_X_RIGHT - x, 1, p->line);
}

/* A row's text, cut to its band, and the step's bar on it. */
FR_FAST static void paint_row(const struct surface *f, const struct pal *p,
			      const struct fr_screen *s, unsigned i)
{
	const struct fr_row *r = &s->row[i];
	const int cy = r->y + r->h / 2;
	struct surface b = *f;

	b.y0 = r->y;
	b.y1 = r->y + r->h;
	b.x1 = (int)FR_X_END;
	rich(&b, p, (int)FR_X_TEXT, cy, p->bg, &fr_font_body, r->ink, r->text);
	if (s->bar_row == i + 1u) {
		const int w = (int)(FR_BAR_W * s->bar_pm / 1000u);

		box(&b, (int)FR_X_BAR, cy - 4, (int)FR_BAR_W, 8, 0, 1, p->faint);
		box(&b, (int)FR_X_BAR, cy - 4, w, 8, 0, 1, p->ink[FR_INK_ACC]);
	}
}

/* M1 to M4's cell k (soft_bar()): on a sheet, the held key's fills. */
FR_FAST static void paint_soft(const struct surface *f, const struct fr_screen *s, unsigned k)
{
	const struct pal *p = &pals[0];
	const int x = 120 * (int)k, cy = (int)(FR_BAR_Y + (FR_SCREEN_H - FR_BAR_Y) / 2u) + 1;
	const int h = (int)(FR_SCREEN_H - FR_BAR_Y);
	const int tx = x + (120 - plain_w(&fr_font_small, s->soft[k])) / 2;
	const int full = s->sheet != 0u && s->hold_cell == k ? (int)(119u * s->hold_pm / 1000u) : 0;
	struct surface c = *f;
	struct pen pen;

	fill(f, x, (int)FR_BAR_Y, 120, h, p->panel);
	if (k != 0u)
		fill(f, x, (int)FR_BAR_Y + 5, 1, h - 10, p->line);
	c.y0 = (int)FR_BAR_Y;
	c.x0 = x + 2;
	c.x1 = x + 118;
	pen_set(&pen, &fr_font_small, p->ink[s->soft_ink[k] < FR_INK_COUNT ? s->soft_ink[k] : 0u],
		p->panel);
	(void)text(&c, &pen, tx, cy, s->soft[k]);
	if (full == 0)
		return;
	/* the filled part, its text over it in black */
	c.x0 = x + 1;
	c.x1 = x + 1 + full;
	fill(&c, x + 1, (int)FR_BAR_Y, full, h, p->ink[FR_INK_ERROR]);
	pen_set(&pen, &fr_font_small, BLACK, p->ink[FR_INK_ERROR]);
	(void)text(&c, &pen, tx, cy, s->soft[k]);
}

#define SHEET_X 20
#define SHEET_W 440
#define SHEET_LINE 21

/* The sheet's top: uv_sheet()'s, 128 rows high, or a line more for a third
 * row, and 6 over the soft keys. */
FR_FAST static int sheet_y(const struct fr_screen *s)
{
	return (int)FR_BAR_Y - 6 - 128 - (s->sheet > 3u ? SHEET_LINE : 0);
}

/* The hold's bar on the sheet. */
FR_FAST static void paint_hold(const struct surface *f, const struct fr_screen *s)
{
	const struct pal *p = &pals[0];
	const int y = (int)FR_BAR_Y - 6 - 42, w = SHEET_W - 40;

	box(f, SHEET_X + 20, y, w, 10, 0, 2, p->faint);
	box(f, SHEET_X + 20, y, (int)((unsigned)w * s->hold_pm / 1000u), 10, 0, 2,
	    p->ink[FR_INK_ERROR]);
}

/* uv_sheet(), its title in the body face. */
FR_FAST static void paint_sheet(const struct surface *f, const struct fr_screen *s)
{
	static const char keep[] = "Keep holding to confirm.";
	const struct pal *p = &pals[0];
	const int y = sheet_y(s), h = (int)FR_BAR_Y - 6 - y;
	struct surface b = *f;
	struct pen pen;

	fill(f, SHEET_X + 1, y + 1, SHEET_W - 2, h - 2, p->bg);
	box(f, SHEET_X, y, SHEET_W, h, 2, 2, p->ink[FR_INK_ERROR]);
	b.x1 = SHEET_X + SHEET_W - 4;
	icon(&b, 0, SHEET_X + 20, y + 24, p->ink[FR_INK_ERROR]);
	rich(&b, p, SHEET_X + 42, y + 24, p->bg, &fr_font_body, FR_INK_TEXT, s->sheet_title);
	for (unsigned i = 0; i + 1u < s->sheet && i < FR_SHEET_ROWS; i++)
		rich(&b, p, SHEET_X + 42, y + 47 + (int)i * SHEET_LINE, p->bg, &fr_font_small,
		     s->sheet_ink[i], s->sheet_text[i]);
	paint_hold(f, s);
	pen_set(&pen, &fr_font_small, p->ink[FR_INK_DIM], p->bg);
	(void)text(&b, &pen, SHEET_X + (SHEET_W - plain_w(&fr_font_small, keep)) / 2, y + h - 18,
		   keep);
}

/* S-15.132's step row: white, or faint outlined squares. */
FR_FAST static void paint_logo(const struct surface *f)
{
	for (int i = 0; i < 16; i++) {
		const int left = 59 + 22 * i + 6 * (i >> 2);

		if ((i & 3) == 0)
			box(f, left, 104, 14, 14, 0, 0, WHITE);
		else
			box(f, left, 104, 14, 14, 2, 0, LOGO);
	}
}

FR_FAST void fr_paint(uint8_t *buf, const struct fr_screen *s)
{
	const struct pal *p = &pals[s->sheet != 0u ? 1 : 0];
	struct surface f = whole(buf);

	/* S-13c.014: the window's columns past the visible 222 black as well */
	f.y1 = (int)FB_COLS;
	fill(&f, 0, 0, (int)FR_SCREEN_W, (int)FB_COLS, BLACK);
	f.y1 = (int)FR_SCREEN_H;
	if (s->kind == FR_SCREEN_LOGO) {
		paint_logo(&f);
		return;
	}
	paint_head(&f, p, s);
	/* the rows the sheet would cover or cut are left out */
	for (unsigned i = 0; i < s->nrows && i < FR_ROWS; i++)
		if (s->sheet == 0u || s->row[i].y + s->row[i].h <= sheet_y(s))
			paint_row(&f, p, s, i);
	for (unsigned k = 0; k < 4u; k++)
		paint_soft(&f, s, k);
	if (s->sheet != 0u)
		paint_sheet(&f, s);
}

/* Whether row i, its band and its bar's place apart, is as it was. */
static bool same_row(const struct fr_screen *a, const struct fr_screen *b, unsigned i)
{
	return fr_same(&a->row[i], &b->row[i], sizeof a->row[i]) &&
	       (a->bar_row != i + 1u || a->bar_pm == b->bar_pm);
}

/* b differs from a, both text screens, only in what fr_paint_rows() paints
 * again by itself. */
static bool same_form(const struct fr_screen *a, const struct fr_screen *b)
{
	if (a->kind != FR_SCREEN_TEXT || b->kind != a->kind || a->nrows != b->nrows ||
	    a->bar_row != b->bar_row || a->sheet != b->sheet ||
	    !fr_same(a->head, b->head, sizeof a->head))
		return false;
	for (unsigned i = 0; i < a->nrows; i++) {
		if (a->row[i].y != b->row[i].y || a->row[i].h != b->row[i].h)
			return false;
		/* nothing changes under a sheet */
		if (a->sheet != 0u && !same_row(a, b, i))
			return false;
	}
	return a->sheet == 0u ||
	       (a->hold_cell == b->hold_cell &&
		fr_same(a->sheet_ink, b->sheet_ink, sizeof a->sheet_ink) &&
		fr_same(a->sheet_title, b->sheet_title, sizeof a->sheet_title) &&
		fr_same(a->sheet_text, b->sheet_text, sizeof a->sheet_text));
}

FR_FAST void fr_paint_rows(uint8_t *buf, const struct fr_screen *s, const struct fr_screen *prev)
{
	const struct surface f = whole(buf);

	if (prev == NULL || !same_form(s, prev)) {
		fr_paint(buf, s);
		return;
	}
	for (unsigned i = 0; i < s->nrows; i++)
		if (!same_row(s, prev, i)) {
			fill(&f, 0, s->row[i].y, (int)FR_SCREEN_W, s->row[i].h, BLACK);
			paint_row(&f, &pals[0], s, i);
		}
	if (s->sheet != 0u && s->hold_pm != prev->hold_pm)
		paint_hold(&f, s);
	for (unsigned k = 0; k < 4u; k++)
		if (s->soft_ink[k] != prev->soft_ink[k] ||
		    !fr_same(s->soft[k], prev->soft[k], sizeof s->soft[k]) ||
		    (s->sheet != 0u && k == s->hold_cell && s->hold_pm != prev->hold_pm))
			paint_soft(&f, s, k);
}

FR_FAST void fr_paint_line(uint8_t *band, const char *t)
{
	const struct surface f = { band, FR_LINE_H, 0, (int)FR_SCREEN_W, 0, (int)FR_LINE_H };
	struct pen pen;

	fill(&f, 0, 0, (int)FR_SCREEN_W, (int)FR_LINE_H, BLACK);
	pen_set(&pen, &fr_font_body, DIM, BLACK);
	(void)text(&f, &pen, ((int)FR_SCREEN_W - plain_w(&fr_font_body, t)) / 2,
		   (int)FR_LINE_BASE - fr_font_body.cap / 2, t);
}
