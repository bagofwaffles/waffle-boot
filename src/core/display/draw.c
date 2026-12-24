/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15's draw interface on the frame buffer, and the display's calls of
 * S-13c in the order a run makes them.
 */
#include "waffle/display/display.h"

#include <string.h>

#include "waffle/ui/gfx.h"
#include "waffle/ui/lines.h"

/* S-15.002, S-15.003: 33 + 8 * 19 + 16 = 201 < 202; 205 + 16 =
 * 221 <= 222; 16 + 56 * 8 + 8 = 472 <= 480. Row 0 stands 9 pixels
 * below the title bar. */
const struct s15_geometry wb_display_geometry = {
	.width = WB_DISPLAY_W,
	.height = WB_DISPLAY_H,
	.edge = 8,
	.margin = 16,
	.top = 33,
	.pitch = 19,
	.glyph_w = WB_FONT_W,
	.glyph_h = WB_FONT_H,
	.bar_h = 24,
	.status_y = 202,
	.title_w = WB_TITLE_W,
	.title_h = WB_TITLE_H,
	.title_y = 4,
};

/* ---- the frame buffer ---- */

/*
 * S-13c.024: the frame in flight is read from the buffer, so the buffer is
 * written only once it has ended. A frame that has not ended within
 * S13C_FRAME_TIMEOUT_US is stopped first; false when it cannot be, and
 * the draw is dropped.
 */
static bool settle(struct wb_display *d)
{
	/* with two buffers the frame in flight may be the other one */
	if (d->fb != d->sent || !s13c_frame_busy(&d->panel) ||
	    s13c_frame_wait(&d->panel) == S13C_OK)
		return true;
	return s13c_frame_stop(&d->panel);
}

/* S-13c.023: screen (x, y), inside the visible area, is window row
 * 479 - x, column y; to its first byte. */
static uint8_t *pixel(const struct wb_display *d, unsigned x, unsigned y)
{
	unsigned r = WB_DISPLAY_W - 1u - x;

	return &d->fb[2u * ((size_t)r * S13C_FRAME_W + y)];
}

static void put(const struct wb_display *d, unsigned x, unsigned y,
		uint16_t rgb)
{
	uint8_t *p = pixel(d, x, y);

	p[0] = (uint8_t)(rgb >> 8);	/* S-13c.015: high byte first */
	p[1] = (uint8_t)rgb;
}

static void d_fill(void *ctx, uint16_t x, uint16_t y, uint16_t w,
		   uint16_t h, uint16_t rgb565)
{
	struct wb_display *d = ctx;
	unsigned x1 = (unsigned)x + w, y1 = (unsigned)y + h, i, j;
	uint8_t run[2u * WB_DISPLAY_H];

	if (!settle(d))
		return;
	d->dirty = true;
	if (x1 > WB_DISPLAY_W)
		x1 = WB_DISPLAY_W;
	if (y1 > WB_DISPLAY_H)
		y1 = WB_DISPLAY_H;
	if (y >= y1)
		return;
	/* a screen column is a run of bytes in the buffer: one run built,
	 * then copied into each column */
	for (j = 0; j < y1 - (unsigned)y; j++) {
		run[2u * j] = (uint8_t)(rgb565 >> 8);	/* S-13c.015: high byte first */
		run[2u * j + 1u] = (uint8_t)rgb565;
	}
	for (i = (unsigned)x; i < x1; i++)
		memcpy(pixel(d, i, y), run, 2u * (y1 - (unsigned)y));
}

/* n glyphs from (x, y) in fg; with clear, the pixels between the strokes
 * are left as they are, else drawn in bg. */
static void glyphs(struct wb_display *d, uint16_t x, uint16_t y,
		   const char *s, size_t n, uint16_t fg, uint16_t bg,
		   bool clear)
{
	size_t k;

	if (!settle(d))
		return;
	d->dirty = true;
	for (k = 0; k < n; k++) {
		unsigned ch = (unsigned char)s[k];
		unsigned gx = (unsigned)x + (unsigned)k * WB_FONT_W;
		const uint8_t *g;
		unsigned i, j;

		if (gx >= WB_DISPLAY_W)
			break;
		if (ch < WB_FONT_FIRST || ch >= WB_FONT_FIRST + WB_FONT_COUNT)
			ch = '?';
		g = wb_display_font[ch - WB_FONT_FIRST];
		for (j = 0; j < WB_FONT_H && (unsigned)y + j < WB_DISPLAY_H; j++)
			for (i = 0; i < WB_FONT_W && gx + i < WB_DISPLAY_W; i++) {
				bool on = (((unsigned)g[j] >>
					    (WB_FONT_W - 1u - i)) & 1u) != 0u;

				if (on || !clear)
					put(d, gx + i, (unsigned)y + j,
					    on ? fg : bg);
			}
	}
}

static void d_text(void *ctx, uint16_t x, uint16_t y, const char *s,
		   size_t n, uint16_t fg, uint16_t bg)
{
	glyphs(ctx, x, y, s, n, fg, bg, false);
}

static void d_ink(void *ctx, uint16_t x, uint16_t y, const char *s,
		  size_t n, uint16_t fg)
{
	glyphs(ctx, x, y, s, n, fg, 0, true);
}

/* The title bar's text: n glyphs of its font, over the bar's squares. */
static void d_bold(void *ctx, uint16_t x, uint16_t y, const char *s,
		   size_t n, uint16_t fg)
{
	struct wb_display *d = ctx;
	size_t k;

	if (!settle(d))
		return;
	d->dirty = true;
	for (k = 0; k < n; k++) {
		unsigned ch = (unsigned char)s[k];
		unsigned gx = (unsigned)x + (unsigned)k * WB_TITLE_W;
		const uint16_t *g;
		unsigned i, j;

		if (gx >= WB_DISPLAY_W)
			break;
		if (ch < WB_FONT_FIRST || ch >= WB_FONT_FIRST + WB_FONT_COUNT)
			ch = '?';
		g = wb_display_title_font[ch - WB_FONT_FIRST];
		for (j = 0; j < WB_TITLE_H && (unsigned)y + j < WB_DISPLAY_H; j++)
			for (i = 0; i < WB_TITLE_W && gx + i < WB_DISPLAY_W; i++)
				if (((unsigned)g[j] >> (WB_TITLE_W - 1u - i)) & 1u)
					put(d, gx + i, (unsigned)y + j, fg);
	}
}

/* rgb over the pixels at each one's alpha (waffle/ui/gfx.h). */
static void d_blend(void *ctx, uint16_t x, uint16_t y, uint16_t w,
		    uint16_t h, const uint8_t *alpha, uint16_t rgb565)
{
	struct wb_display *d = ctx;
	unsigned i, j;

	if (!settle(d))
		return;
	d->dirty = true;
	for (j = 0; j < h && (unsigned)y + j < WB_DISPLAY_H; j++)
		for (i = 0; i < w && (unsigned)x + i < WB_DISPLAY_W; i++) {
			unsigned a = alpha[(size_t)j * w + i];
			const uint8_t *p;

			if (a == 0u)
				continue;
			p = pixel(d, (unsigned)x + i, (unsigned)y + j);
			put(d, (unsigned)x + i, (unsigned)y + j,
			    ui_mix((uint16_t)(p[0] << 8 | p[1]), rgb565, a));
		}
}

void wb_display_init(struct wb_display *d, uint8_t *fb)
{
	memset(d, 0, sizeof *d);
	d->panel.state = S13C_IDLE;
	d->fb = fb;
	d->buf[0] = fb;
	d->sent = fb;
	d->draw.fill = d_fill;
	d->draw.text = d_text;
	d->draw.ink = d_ink;
	d->draw.bold = d_bold;
	d->draw.ctx = d;
	d->gfx.base = &d->draw;
	d->gfx.blend = d_blend;
	d->gfx.ctx = d;
	memset(fb, 0, S13C_FRAME_BYTES);
}

const struct s15_draw_ops *wb_display_draw(struct wb_display *d)
{
	return &d->draw;
}

const struct ui_draw_ops *wb_display_gfx(struct wb_display *d)
{
	return &d->gfx;
}

/* ---- the panel ---- */

void wb_display_begin(struct wb_display *d, const struct s13c_bus *bus,
		      const struct wb_device *dev, uint32_t xmod, uint32_t ymod,
		      unsigned pa8)
{
	s13c_begin(&d->panel, bus, dev, xmod, ymod, pa8);
}

void wb_display_adopt(struct wb_display *d, const struct s13c_bus *bus,
		      const struct wb_device *dev, uint32_t reset_ms)
{
	s13c_adopt(&d->panel, bus, dev, reset_ms);
}

int wb_display_start(struct wb_display *d, bool gamma)
{
	return s13c_start(&d->panel, gamma);
}

int wb_display_flush(struct wb_display *d)
{
	int rc;

	if (d->stopped)
		return S13C_ERR_STATE;
	d->dirty = false;
	d->waiting = false;
	rc = s13c_frame(&d->panel, d->fb, true);
	if (rc == S13C_OK)
		d->sent = d->fb;
	return rc;
}

int wb_display_flush_fatal(struct wb_display *d)
{
	int rc;

	if (d->stopped)
		return S13C_ERR_STATE;
	d->stopped = true;
	d->dirty = false;
	d->waiting = false;
	rc = s13c_frame(&d->panel, d->fb, false);
	if (rc != S13C_OK)
		return rc;
	d->sent = d->fb;
	return s13c_frame_wait(&d->panel);
}

bool wb_display_busy(struct wb_display *d)
{
	return s13c_frame_busy(&d->panel);
}

int wb_display_wait(struct wb_display *d)
{
	return s13c_frame_wait(&d->panel);
}

int wb_display_update(struct wb_display *d)
{
	if ((!d->dirty && !d->waiting) || d->panel.state != S13C_ON)
		return S13C_OK;
	return wb_display_flush(d);
}

/* ---- two frame buffers ---- */

void wb_display_second(struct wb_display *d, uint8_t *fb2)
{
	d->buf[1] = fb2;
	memset(fb2, 0, S13C_FRAME_BYTES);
}

bool wb_display_twin(struct wb_display *d, bool on)
{
	if (on) {
		d->twin = d->buf[1] != NULL;
		return d->twin;
	}
	if (d->waiting || (d->dirty && d->fb != d->sent))
		(void)wb_display_flush(d);
	d->twin = false;
	d->fb = d->sent;
	return false;
}

void wb_display_drop(struct wb_display *d)
{
	d->waiting = false;
	d->twin = false;
	d->fb = d->sent;
}

int wb_display_present(struct wb_display *d)
{
	if (!d->twin)
		return wb_display_update(d);
	if (d->dirty) {
		d->dirty = false;
		d->waiting = true;
	}
	return wb_display_pump(d);
}

int wb_display_pump(struct wb_display *d)
{
	int rc;

	if (!d->waiting)
		return S13C_OK;
	if (d->stopped) {
		d->waiting = false;
		return S13C_ERR_STATE;
	}
	rc = s13c_frame_edge(&d->panel, d->fb);
	if (rc == S13C_LATER)
		return rc;
	d->waiting = false;
	if (rc != S13C_OK)
		return rc;
	d->sent = d->fb;
	if (d->twin)
		d->fb = d->fb == d->buf[0] ? d->buf[1] : d->buf[0];
	return S13C_OK;
}

bool wb_display_waiting(const struct wb_display *d)
{
	return d->waiting;
}

unsigned wb_display_target(const struct wb_display *d)
{
	return d->buf[1] != NULL && d->fb == d->buf[1] ? 1u : 0u;
}

const uint8_t *wb_display_shown(const struct wb_display *d)
{
	return d->sent;
}

/* The peak falls by a sixteenth a frame, so one slow frame is not
 * planned for long. */
void wb_display_drew(struct wb_display *d, uint32_t us)
{
	const uint32_t decayed = d->draw_us - d->draw_us / 16u;

	d->draw_us = us > decayed ? us : decayed;
	if (d->draw_us > 2u * S13C_TE_PERIOD_MAX_US)
		d->draw_us = 2u * S13C_TE_PERIOD_MAX_US;
}

uint32_t wb_display_lead(struct wb_display *d)
{
	const struct s13c_bus *b = d->panel.bus;
	const uint32_t latest = d->draw_us + WB_DISPLAY_DRAW_MIN_US;
	const uint32_t want = d->draw_us + WB_DISPLAY_DRAW_MARGIN_US;
	uint64_t now, next;

	if (!d->twin || d->waiting || b == NULL)
		return 0;
	now = b->now_us(b->ctx);
	next = s13c_te_next(&d->panel, now);
	if (next == 0u)
		return 0;
	/* the first edge a drawing started now still makes */
	while (next - now < latest)
		next += d->panel.te.period_us;
	return next - now <= want ? 0u : (uint32_t)(next - now - want);
}

/* ---- S-15.132: the hand-over frame ---- */

struct handover {
	const uint16_t *logo;	/* the stored logo, window row by row */
	const uint8_t *data;	/* the image's records; NULL: the logo */
	size_t len, pos;
	unsigned run;		/* pixels left in the record */
	bool literal;
	uint16_t rgb;		/* a repeat record's pixel */
};

static void handover_init(struct handover *h, const struct wb_display_image *image)
{
	memset(h, 0, sizeof *h);
	if (image != NULL && image->logo != NULL) {
		h->logo = image->logo;
		return;
	}
	if (image != NULL && image->data != NULL) {
		h->data = image->data;
		h->len = image->len;
	}
}

/* The image's next two bytes as a pixel; black when they run out. */
static uint16_t image_word(struct handover *h)
{
	uint16_t v;

	if (h->len - h->pos < 2u) {
		h->pos = h->len;
		h->run = 0;
		return S15_BLACK;
	}
	v = (uint16_t)((unsigned)h->data[h->pos] << 8 | h->data[h->pos + 1u]);
	h->pos += 2u;
	return v;
}

/* The image's next pixel; black once its records run out. */
static uint16_t image_pixel(struct handover *h)
{
	if (h->run == 0u) {
		uint8_t b;

		if (h->pos >= h->len)
			return S15_BLACK;
		b = h->data[h->pos++];
		h->literal = b < 0x80u;
		h->run = h->literal ? b + 1u : b - 0x7Fu;
		if (!h->literal)
			h->rgb = image_word(h);
		if (h->run == 0u)
			return S15_BLACK;
	}
	h->run--;
	return h->literal ? image_word(h) : h->rgb;
}

/* Window row r: screen column 479 - r, from the top down (S-13c.023). */
static void handover_row(void *ctx, unsigned r, uint8_t *out)
{
	struct handover *h = ctx;
	unsigned x = WB_DISPLAY_W - 1u - r, c;

	for (c = 0; c < S13C_FRAME_W; c++) {
		uint16_t p = S15_BLACK;

		if (c < S15_HANDOVER_VISIBLE && h->logo != NULL)
			p = h->logo[(size_t)r * S15_HANDOVER_VISIBLE + c];
		else if (c < S15_HANDOVER_VISIBLE)
			p = h->data != NULL ? image_pixel(h) : s15_logo_pixel(x, c);
		out[2u * c] = (uint8_t)(p >> 8);
		out[2u * c + 1u] = (uint8_t)p;
	}
}

int wb_display_boot_logo(struct wb_display *d, const struct wb_display_image *image)
{
	struct handover h;
	int rc = s13c_start(&d->panel, true);

	if (rc != S13C_OK)
		return rc;
	handover_init(&h, image);
	return s13c_boot_frame(&d->panel, handover_row, &h);
}

/* The logo line's window row r: screen x 479 - r, its column from the top,
 * drawn through the drawing layer into the row's pixels. */
struct logo_line {
	const char *s;
	size_t n;
	int x0;
	uint16_t col[WB_LOGO_LINE_H];
};

static void line_fill(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t rgb565)
{
	struct logo_line *l = ctx;

	(void)x;
	(void)w;
	for (unsigned j = 0; j < h; j++)
		l->col[y - WB_LOGO_LINE_Y + j] = rgb565;
}

static void line_blend(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		       const uint8_t *alpha, uint16_t rgb565)
{
	struct logo_line *l = ctx;

	(void)x;
	(void)w;	/* 1: the clip's */
	for (unsigned j = 0; j < h; j++) {
		uint16_t *c = &l->col[y - WB_LOGO_LINE_Y + j];

		*c = ui_mix(*c, rgb565, alpha[j]);
	}
}

#define LINE_RISE 14

static void logo_line_gfx(struct ui_gfx *g, const struct ui_draw_ops *ops)
{
	ui_gfx_init(g, ops, WB_DISPLAY_W, WB_DISPLAY_H);
	ui_gfx_set_size(g, UI_SIZE_LARGE);	/* its body face: Medium 18 px */
}

static void logo_line_row(void *ctx, unsigned r, uint8_t *out)
{
	struct logo_line *l = ctx;
	const struct s15_draw_ops base = { line_fill, NULL, l, NULL, NULL };
	const struct ui_draw_ops ops = { &base, line_blend, l };
	struct ui_gfx g;

	memset(l->col, 0, sizeof l->col);
	logo_line_gfx(&g, &ops);
	ui_clip(&g, (int)(WB_DISPLAY_W - 1u - r), WB_LOGO_LINE_Y, 1, WB_LOGO_LINE_H);
	/* the ascenders' first row (LINE_RISE over the baseline) the window's,
	 * the descenders inside it */
	(void)ui_text(&g, l->x0,
		      (int)WB_LOGO_LINE_Y + LINE_RISE - ui_face_base(&g, UI_FACE_BODY),
		      UI_FACE_BODY, l->s, l->n, S15_DIM);
	for (unsigned j = 0; j < WB_LOGO_LINE_H; j++) {
		out[2u * j] = (uint8_t)(l->col[j] >> 8);
		out[2u * j + 1u] = (uint8_t)l->col[j];
	}
}

int wb_display_logo_line(struct wb_display *d, const char *s)
{
	struct logo_line l;
	struct ui_gfx g;

	l.s = s;
	l.n = strlen(s);
	logo_line_gfx(&g, NULL);
	l.x0 = ((int)WB_DISPLAY_W - ui_text_width(&g, UI_FACE_BODY, s, l.n)) / 2;
	return s13c_logo_line(&d->panel, WB_LOGO_LINE_Y, WB_LOGO_LINE_H, logo_line_row, &l);
}

void wb_display_handover_frame(const struct wb_display_image *image, uint8_t *frame)
{
	struct handover h;
	unsigned r;

	handover_init(&h, image);
	for (r = 0; r < S13C_ROWS; r++)
		handover_row(&h, r, frame + (size_t)r * S13C_ROW_BYTES);
}

int wb_display_handover(struct wb_display *d, uint8_t rec[S13C_RECORD_SIZE])
{
	return s13c_handover(&d->panel, rec);
}

int wb_display_record(struct wb_display *d, uint8_t rec[S13C_RECORD_SIZE])
{
	const struct s13c_panel *p = &d->panel;

	if (p->state != S13C_ON || !p->boot_frame || !s13c_gamma_ready(p))
		return S13C_ERR_STATE;
	s13c_record(p->reset_ms, rec);
	return S13C_OK;
}

int wb_display_poweroff(struct wb_display *d)
{
	return s13c_poweroff(&d->panel);
}
