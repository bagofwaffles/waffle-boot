/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's view, drawn (waffle/ui/view.h): the protected-writes
 * notice and a lower screen's title, the rows, the tab bar or the soft
 * keys, and a hold's sheet, through the drawing layer (waffle/ui/gfx.h).
 */
#include "waffle/ui/view.h"

#include "waffle/util/bytes.h"

#define FULL 1024

#define BAR_Y 198		/* the tab bar's or the soft keys' top */
#define TOP_PAD 4		/* over a tab page's rows */
#define XR 462			/* a row's right edge: values end here */
#define X_TEXT 22		/* content rows and headings */
#define X_ICON 26
#define X_LABEL 46
#define X_STATUS 200		/* a step's bar or result */

/* Heights, from the faces, with room for their descenders. */
struct metrics {
	int row;		/* an item */
	int text;		/* a content row */
	int sec;		/* a section heading, and a lower screen's title */
	int gap;		/* a blank row */
	int chip;		/* a value's chip or switch */
	int line;		/* a sheet's help lines' pitch */
	int notice;		/* the protected-writes notice */
};

static void metrics_of(const struct ui_gfx *g, bool compact, struct metrics *m)
{
	const int body = ui_face_height(g, UI_FACE_BODY);
	const int small = ui_face_height(g, UI_FACE_SMALL_BOLD);

	if (compact) {
		/* S-15.221: 3 pixels over the body's line box, the others as
		 * much tighter; 22, 23 and 26 pixels at Small, Normal and
		 * Large, and the letters still clear of a row's edges */
		m->row = body + 3;
		m->text = body - 2;
		m->sec = small + 3;
	} else {
		/* rows of 24, 26 and 29 pixels at Small, Normal and Large */
		m->row = body + (g->size == UI_SIZE_SMALL ? 5 : 6);
		m->text = body + 1;
		m->sec = small + 5;
	}
	m->gap = 6;
	m->chip = small + 2;
	if (compact && m->chip > m->row - 6)
		m->chip = m->row - 6;	/* 3 pixels inside the row */
	m->line = ui_face_height(g, UI_FACE_SMALL) + 1;
	m->notice = small + 7;
}

/* ---- text ---- */

static int mid(const struct ui_gfx *g, enum ui_face f, int cy)
{
	return cy - ui_face_base(g, f) + ui_face_cap(g, f) / 2;
}

static int text_at(struct ui_gfx *g, int x, int cy, enum ui_face f, const char *s, size_t n,
		   uint16_t c)
{
	return ui_text(g, x, mid(g, f, cy), f, s, n, c);
}

static int text_right(struct ui_gfx *g, int r, int cy, enum ui_face f, const char *s, size_t n,
		      uint16_t c)
{
	const int x = r - ui_text_width(g, f, s, n);

	(void)ui_text(g, x, mid(g, f, cy), f, s, n, c);
	return x;
}

/* Text in w pixels from x: the longest start of it that fits with "..."
 * after it, where the whole does not. */
static int text_fit(struct ui_gfx *g, int x, int cy, enum ui_face f, const char *s, size_t n,
		    int w, uint16_t c)
{
	const int dots = ui_text_width(g, f, "...", 3);

	if (ui_text_width(g, f, s, n) <= w)
		return text_at(g, x, cy, f, s, n, c);
	while (n > 0u && ui_text_width(g, f, s, n) + dots > w)
		n--;
	while (n > 0u && s[n - 1u] == ' ')
		n--;
	x = text_at(g, x, cy, f, s, n, c);
	return text_at(g, x, cy, f, "...", 3, c);
}

static void text_center(struct ui_gfx *g, int a, int b, int cy, enum ui_face f, const char *s,
			size_t n, uint16_t c)
{
	(void)ui_text(g, a + (b - a - ui_text_width(g, f, s, n)) / 2, mid(g, f, cy), f, s, n, c);
}

/* The clip narrowed to (x, y, w, h); returns the one before. */
static struct ui_rect clip_in(struct ui_gfx *g, int x, int y, int w, int h)
{
	const struct ui_rect was = g->clip;
	int x1 = x + w, y1 = y + h;

	if (x < was.x)
		x = was.x;
	if (y < was.y)
		y = was.y;
	if (x1 > was.x + was.w)
		x1 = was.x + was.w;
	if (y1 > was.y + was.h)
		y1 = was.y + was.h;
	g->clip.x = x;
	g->clip.y = y;
	g->clip.w = x1 > x && y1 > y ? x1 - x : 0;
	g->clip.h = x1 > x && y1 > y ? y1 - y : 0;
	return was;
}

/* The length of s's part from `from` up to a tab. */
static size_t part(const char *s, size_t n, size_t from)
{
	size_t i = from;

	while (i < n && s[i] != '\t')
		i++;
	return i - from;
}

/*
 * Up to max lines of s that fit w pixels, broken at spaces (inside a word
 * too long for a line): line k is [cut[k], cut[k + 1]), its spaces at the
 * break left out by the drawing. The last line takes the rest.
 */
static unsigned wrap(const struct ui_gfx *g, enum ui_face f, const char *s, size_t n, int w,
		     size_t cut[4], unsigned max)
{
	unsigned k = 0;
	size_t a = 0;

	while (a < n && s[a] == ' ')
		a++;
	while (a < n && k < max) {
		size_t b = a, good = 0;

		cut[k++] = a;
		if (k == max)
			break;
		while (b < n && ui_text_width(g, f, s + a, b + 1u - a) <= w) {
			b++;
			if (b == n || s[b] == ' ')
				good = b;
		}
		if (b >= n)
			break;
		a = good > a ? good : (b > a ? b : a + 1u);
		while (a < n && s[a] == ' ')
			a++;
	}
	cut[k] = n;
	return k;
}

static size_t line_len(const char *s, const size_t cut[4], unsigned k)
{
	size_t n = cut[k + 1u] - cut[k];

	while (n > 0u && s[cut[k] + n - 1u] == ' ')
		n--;
	return n;
}

/* ---- colors ---- */

static void pal_map(struct ui_palette *p, uint16_t (*fn)(uint16_t c, unsigned a), unsigned a)
{
	p->bg = fn(p->bg, a);
	p->panel = fn(p->panel, a);
	p->line = fn(p->line, a);
	p->text = fn(p->text, a);
	p->dim = fn(p->dim, a);
	p->faint = fn(p->faint, a);
	p->acc = fn(p->acc, a);
	p->ink = fn(p->ink, a);
	p->danger = fn(p->danger, a);
	p->ok = fn(p->ok, a);
}

static uint16_t gray_of(uint16_t c, unsigned a)
{
	(void)a;
	return s15_gray(c);
}

static uint16_t darker(uint16_t c, unsigned a)
{
	return ui_mix(c, 0x0000u, a);
}

/* Black or white, whichever reads on c. */
static uint16_t ink_on(uint16_t c)
{
	const unsigned r = (unsigned)c >> 11, gr = ((unsigned)c >> 5) & 0x3Fu;
	const unsigned b = (unsigned)c & 0x1Fu;

	return r * 2u * 299u + gr * 587u + b * 2u * 114u > 32u * 1000u ? 0x0000u : 0xFFFFu;
}

/* ---- the layout ---- */

/* Whether the screen has a bar under its rows: the tabs or a soft key. */
static bool has_bar(const struct ui_view *v)
{
	if (v->top)
		return true;
	for (unsigned i = 0; !v->no_keys && i < 4u; i++)
		if (v->soft[i].kind != UI_SOFT_NONE)
			return true;
	return false;
}

/* Where the rows begin: under the notice and a lower screen's title. */
static int rows_top(const struct ui_view *v, const struct metrics *mt, const struct s15_frame *f)
{
	return (f->option_on ? mt->notice : 0) + (v->top ? TOP_PAD : mt->sec);
}

/* And where they end. */
static int rows_bottom(const struct ui_view *v, const struct ui_gfx *g)
{
	return has_bar(v) ? BAR_Y - 2 : g->height - 4;
}

static int row_h(const struct metrics *mt, const struct ui_row *r)
{
	if (r->kind == UI_ROW_GAP)
		return mt->gap;
	if (r->kind == UI_ROW_ITEM)
		return mt->row;
	return mt->text;
}

/* Each row's top (from the list's top, a heading over it included in the
 * one before) and height, and each item's top with its heading. Returns
 * the list's height. */
static int layout(const struct ui_view *v, const struct metrics *mt, int top[], int h[],
		  int item_top[])
{
	int y = 0;
	unsigned j = 0;

	for (unsigned i = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];

		if (r->section != NULL)
			y += mt->sec;
		top[i] = y;
		h[i] = row_h(mt, r);
		if (r->kind == UI_ROW_ITEM)
			item_top[j++] = y - (r->section != NULL ? mt->sec : 0);
		y += h[i];
	}
	return y;
}

/* ---- the parts ---- */

/* While protected writes is on, on every screen. */
static void notice(struct ui_gfx *g, const struct ui_palette *p, const struct metrics *mt)
{
	static const char s[] = "Protected writes on";
	const int cy = mt->notice / 2;
	const uint16_t ink = ink_on(p->danger);

	ui_box(g, 8, 2, 464, mt->notice - 4, 2, p->danger);
	ui_icon(g, UI_ICON_LOCK, 16, cy - 6, ink);
	(void)text_at(g, 34, cy, UI_FACE_SMALL_BOLD, s, sizeof s - 1u, ink);
}

/* The switch, its knob at the right while on. */
static void toggle(struct ui_gfx *g, const struct ui_palette *p, const struct metrics *mt, int xr,
		   int cy, bool on, bool care)
{
	const int h = mt->chip, w = 2 * h - 2, k = h - 6;

	ui_box(g, xr - w, cy - h / 2, w, h, 2, on ? (care ? p->danger : p->acc) : p->faint);
	ui_box(g, xr - w + 3 + (on ? w - k - 6 : 0), cy - k / 2, k, k, 1, p->bg);
}

/* A chip's width for s: at least min. */
static int chip_w(const struct ui_gfx *g, const char *s, size_t n, int min)
{
	const int w = ui_text_width(g, UI_FACE_SMALL_BOLD, s, n) + 16;

	return w > min ? w : min;
}

/* An item's value at its right; returns where it begins. */
static int value(struct ui_gfx *g, const struct ui_palette *p, const struct metrics *mt,
		 const struct ui_row *r, int xr, int cy)
{
	const size_t n = wb_strlen(r->text), ln = part(r->text, n, 0);
	const char *hint = ln < n ? r->text + ln + 1u : "";
	const size_t hn = ln < n ? n - ln - 1u : 0u;
	const uint16_t c = r->care ? p->danger : p->dim;
	const int ch = mt->chip;

	switch (r->value) {
	case UI_VAL_SWITCH:
		toggle(g, p, mt, xr, cy, r->on, r->care);
		return text_right(g, xr - 2 * ch - 6, cy, UI_FACE_SMALL_BOLD, hint, hn, c);
	case UI_VAL_HOLD: {
		const bool held = r->style == S15_ST_ARMED;
		const int w = chip_w(g, "Hold", 4, 46);

		if (held)
			ui_box(g, xr - w, cy - ch / 2, w, ch, 2, p->danger);
		else
			ui_frame(g, xr - w, cy - ch / 2, w, ch, 1, 2, p->danger);
		text_center(g, xr - w, xr, cy, UI_FACE_SMALL_BOLD, "Hold", 4,
			    held ? ink_on(p->danger) : p->danger);
		return xr - w;
	}
	case UI_VAL_NEXT:
		ui_icon(g, UI_ICON_NEXT, xr - 10, cy - 6, p->dim);
		return hn != 0u ? text_right(g, xr - 16, cy, UI_FACE_SMALL_BOLD, hint, hn, c) :
				  xr - 12;
	case UI_VAL_TEXT:
		return text_right(g, xr, cy, UI_FACE_SMALL_BOLD, hint, hn, c);
	case UI_VAL_PICK: {
		const int w = chip_w(g, "Yes", 3, 36), x = xr - w;

		if (r->on) {
			ui_box(g, x, cy - ch / 2, w, ch, 2, p->acc);
			text_center(g, x, xr, cy, UI_FACE_SMALL_BOLD, "Yes", 3, p->ink);
		} else {
			ui_frame(g, x, cy - ch / 2, w, ch, 1, 2, p->faint);
			text_center(g, x, xr, cy, UI_FACE_SMALL_BOLD, "No", 2, p->dim);
		}
		return hn != 0u ? text_right(g, x - 10, cy, UI_FACE_SMALL, hint, hn, p->dim) : x;
	}
	default:
		return xr;
	}
}

/* A section's heading, and a lower screen's title: capitals, a rule after. */
static void heading(struct ui_gfx *g, const struct ui_palette *p, const char *s, int y, int h)
{
	char up[32];
	size_t n = wb_strlen(s);
	int cy = y + h / 2 + 2, end;

	if (n > sizeof up)
		n = sizeof up;
	for (size_t i = 0; i < n; i++)
		up[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 'a' + 'A') : s[i];
	end = text_at(g, X_TEXT, cy, UI_FACE_SMALL_BOLD, up, n, p->dim);
	ui_fill(g, end + 8, cy, XR - end - 8, 1, p->line);
}

static void item(struct ui_gfx *g, const struct ui_palette *p, const struct metrics *mt,
		 const struct ui_row *r, int y, bool sel, bool digits)
{
	const int cy = y + mt->row / 2;
	const size_t ln = part(r->text, wb_strlen(r->text), 0);
	const uint16_t ink = r->icon == UI_ICON_WARNING ? p->danger : sel ? p->acc : p->dim;
	int left;
	struct ui_rect was;

	if (digits && r->key >= 1u && r->key <= 8u) {
		/* S-15.219: its number key in the icon's place */
		const char d = (char)('0' + r->key);

		text_center(g, X_ICON, X_ICON + 12, cy, UI_FACE_SMALL_BOLD, &d, 1, ink);
	} else if (r->icon != UI_NO_ICON) {
		ui_icon(g, (enum ui_icon)r->icon, X_ICON, cy - 6, ink);
	}
	left = value(g, p, mt, r, XR, cy);
	was = clip_in(g, 0, y, left - 8, mt->row);
	(void)text_fit(g, X_LABEL, cy, UI_FACE_BODY, r->text, ln, left - 8 - X_LABEL, p->text);
	g->clip = was;
}

/* "<p>%" with p 0..100. */
static bool percent(const char *s, size_t n, unsigned *p)
{
	unsigned x = 0;

	if (n < 2u || n > 4u || s[n - 1u] != '%')
		return false;
	for (size_t i = 0; i + 1u < n; i++) {
		if (s[i] < '0' || s[i] > '9')
			return false;
		x = x * 10u + (unsigned)(s[i] - '0');
	}
	*p = x > 100u ? 100u : x;
	return true;
}

static void step(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int cy,
		 int h)
{
	const char *s = r->text;
	const size_t n = wb_strlen(s), l0 = part(s, n, 0);
	const char *st = l0 < n ? s + l0 + 1u : "";
	const size_t sn = l0 < n ? part(s, n, l0 + 1u) : 0u;
	const char *ex = l0 + 1u + sn < n ? st + sn + 1u : NULL;
	uint16_t c;
	unsigned pc;
	struct ui_rect was;

	switch (r->style) {
	case S15_ST_STEP_OK:
		ui_icon(g, UI_ICON_CHECK, X_TEXT, cy - 6, p->ok);
		c = p->ok;
		break;
	case S15_ST_STEP_FAIL:
		ui_icon(g, UI_ICON_CROSS, X_TEXT, cy - 6, p->danger);
		c = p->danger;
		break;
	case S15_ST_STEP_SKIP:
		ui_fill(g, X_TEXT + 2, cy, 8, 2, p->dim);
		c = p->dim;
		break;
	default:
		ui_box(g, X_TEXT + 3, cy - 3, 6, 6, 1, p->acc);
		c = p->acc;
		break;
	}
	was = clip_in(g, 0, cy - h / 2, X_STATUS - 6, h);
	(void)text_fit(g, X_TEXT + 18, cy, UI_FACE_BODY, s, l0, X_STATUS - 6 - X_TEXT - 18,
		       r->style == S15_ST_STEP_SKIP ? p->dim : p->text);
	g->clip = was;
	if (sn == 0u)
		return;
	if (r->style == S15_ST_STEP_RUN && percent(st, sn, &pc)) {
		const int w = XR - 52 - X_STATUS;
		const char *t = ex != NULL ? ex : st;
		const size_t tn = ex != NULL ? wb_strlen(ex) : sn;

		ui_box(g, X_STATUS, cy - 4, w, 8, 1, p->faint);
		if (pc != 0u)
			ui_box(g, X_STATUS, cy - 4, w * (int)pc / 100, 8, 1, p->acc);
		(void)text_right(g, XR, cy, UI_FACE_SMALL_BOLD, t, tn, p->acc);
		return;
	}
	(void)text_fit(g, X_STATUS, cy, UI_FACE_BODY, st, n - l0 - 1u, XR + 10 - X_STATUS, c);
}

static void kv(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int cy, int h)
{
	static const int col[5] = { X_TEXT, X_TEXT + 112, X_TEXT + 256, X_TEXT + 344, XR + 10 };
	const char *s = r->text;
	const size_t n = wb_strlen(s);
	size_t at = 0;
	unsigned k = 0, parts = 1;

	for (size_t i = 0; i < n; i++)
		if (s[i] == '\t')
			parts++;
	while (at <= n && k < 4u) {
		const size_t pn = part(s, n, at);
		/* a value alone on its row runs to the right edge */
		const int right = k == 1u && parts <= 2u ? col[4] : col[k + 1u] - 8;
		const struct ui_rect was = clip_in(g, col[k], cy - h / 2, right - col[k], h);

		(void)text_fit(g, col[k], cy, k % 2u == 0u ? UI_FACE_SMALL : UI_FACE_BODY,
			       s + at, pn, right - col[k], k % 2u == 0u ? p->dim : p->text);
		g->clip = was;
		at += pn + 1u;
		k++;
	}
}

static void content(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int y,
		    int h)
{
	const int cy = y + h / 2;
	const char *s = r->text;
	size_t n = wb_strlen(s);

	switch (r->style) {
	case S15_ST_DIM:
		while (n > 0u && *s == ' ') {
			s++;
			n--;
		}
		(void)text_at(g, X_TEXT, cy, UI_FACE_SMALL, s, n, p->dim);
		break;
	case S15_ST_HEAD:
		(void)text_at(g, X_TEXT, cy, UI_FACE_BODY_BOLD, s, n, p->text);
		break;
	case S15_ST_OK:
		ui_icon(g, UI_ICON_CHECK, X_TEXT, cy - 6, p->ok);
		(void)text_at(g, X_TEXT + 18, cy, UI_FACE_BODY, s, n, p->ok);
		break;
	case S15_ST_WARN:
		ui_icon(g, UI_ICON_WARNING, X_TEXT, cy - 6, p->acc);
		(void)text_at(g, X_TEXT + 18, cy, UI_FACE_BODY, s, n, p->acc);
		break;
	case S15_ST_ERROR:
		ui_icon(g, UI_ICON_WARNING, X_TEXT, cy - 6, p->danger);
		(void)text_at(g, X_TEXT + 18, cy, UI_FACE_BODY, s, n, p->danger);
		break;
	case S15_ST_KV:
		kv(g, p, r, cy, h);
		break;
	case S15_ST_STEP_RUN:
	case S15_ST_STEP_OK:
	case S15_ST_STEP_SKIP:
	case S15_ST_STEP_FAIL:
		step(g, p, r, cy, h);
		break;
	case S15_ST_PICK_OFF: {
		const size_t l0 = part(s, n, 0);

		(void)text_at(g, X_LABEL, cy, UI_FACE_BODY, s, l0, p->dim);
		if (l0 < n)
			(void)text_right(g, XR, cy, UI_FACE_SMALL, s + l0 + 1u, n - l0 - 1u,
					 p->dim);
		break;
	}
	default:
		(void)text_at(g, X_TEXT, cy, UI_FACE_BODY, s, n, p->text);
		break;
	}
}

/* The highlight's top in the list: between two items' tops while it glides. */
static int highlight_y(const struct ui_view *v, const int top[], int t)
{
	unsigned i = t > 0 ? (unsigned)(t / FULL) : 0u;
	int fr = t > 0 ? t % FULL : 0;

	if (i + 1u >= v->nitems) {
		i = v->nitems - 1u;
		fr = 0;
	}
	if (fr == 0)
		return top[v->item[i]];
	return top[v->item[i]] + (top[v->item[i + 1u]] - top[v->item[i]]) * fr / FULL;
}

/* The rows between y0 and y1: the highlight, then each row; a thin bar at
 * the right when they do not fit. */
static void rows(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		 const struct metrics *mt, int y0, int y1)
{
	const int view = y1 - y0;
	const unsigned n = v->nrows;
	int top[UI_VIEW_ROWS] = { 0 }, h[UI_VIEW_ROWS] = { 0 }, itop[UI_VIEW_ROWS] = { 0 };
	int total, target, scroll, base;
	struct ui_rect was;

	/* where the scroll goes: the selection whole in view; content alone
	 * shows its newest rows on the screens that add them as they go */
	total = layout(v, mt, top, h, itop);
	v->lay_ok = true;
	v->lay_page = v->page;
	v->lay_n = n;
	v->lay_total = total;
	v->lay_view = view;
	v->lay_step = mt->text;
	for (unsigned i = 0; i < n; i++) {
		v->lay_top[i] = (int16_t)top[i];
		v->lay_h[i] = (int16_t)h[i];
	}
	target = v->scroll_to > 0 ? v->scroll_to : 0;
	if (v->scroll_free && !v->no_keys) {
		/* a knob scrolled over rows that are no item */
		target = v->scroll_req;
	} else if (v->nitems != 0u && !v->no_keys) {
		const unsigned r = v->item[v->sel];
		/* the first item brings what is before it into view as well, the
		 * last what follows it, when that fits with it */
		const int a = v->sel == 0u && top[r] + h[r] <= view ? 0 : itop[v->sel];
		const int b = v->sel + 1u == v->nitems && total - itop[v->sel] <= view ?
				      total : top[r] + h[r];

		if (a < target)
			target = a;
		if (b > target + view) {
			target = b - view;
			/* a whole row at the top */
			for (unsigned i = 0; i < v->nrows; i++) {
				const int t = top[i] - (v->row[i].section != NULL ? mt->sec : 0);

				if (t >= target) {
					if (t <= a)
						target = t;
					break;
				}
			}
		}
	} else if (v->menu->screen == S15_SCR_UPGRADE || v->menu->screen == S15_SCR_FACTORY ||
		   v->no_keys) {
		target = total - view;
	}
	if (target > total - view)
		target = total - view;
	if (target < 0)
		target = 0;
	/* a spring may pass its target a little: never past either end */
	scroll = ui_view_scroll(v, target);
	if (scroll > total - view)
		scroll = total - view;
	if (scroll < 0)
		scroll = 0;
	base = y0 - scroll;
	/* a list longer than the room ends at the last row whole there at
	 * rest: no row shows cut against the bar */
	if (total > view) {
		int cut = 0;

		for (unsigned i = 0; i < n; i++)
			if (top[i] + h[i] - target <= view && top[i] + h[i] > cut)
				cut = top[i] + h[i];
		y1 = y0 + cut - target;
	}

	was = clip_in(g, 0, y0, g->width, y1 - y0);
	if (v->nitems != 0u && !v->no_keys) {
		const int hy = base + highlight_y(v, top, ui_tween_at(&v->t_sel, v->now));

		ui_box(g, 8, hy + 1, 464, mt->row - 2, 2, p->panel);
		ui_box(g, 8, hy + 5, 3, mt->row - 10, 1, p->acc);
	}
	for (unsigned i = 0, j = 0; i < n; i++) {
		const struct ui_row *r = &v->row[i];
		const int y = base + top[i];

		if (y > y1 || y + h[i] < y0 - mt->sec) {
			if (r->kind == UI_ROW_ITEM)
				j++;
			continue;
		}
		if (r->section != NULL)
			heading(g, p, r->section, y - mt->sec, mt->sec);
		if (r->kind == UI_ROW_ITEM) {
			item(g, p, mt, r, y, j == v->sel && !v->no_keys, v->digits);
			j++;
		} else if (r->kind == UI_ROW_TEXT) {
			content(g, p, r, y, h[i]);
		}
	}
	g->clip = was;
	if (total > view && view > 0) {
		const int bh = view * view / total, room = view - 4;

		ui_fill(g, 475, y0 + 2, 2, room, p->line);
		ui_fill(g, 475, y0 + 2 + (room - bh) * scroll / (total - view), 2, bh, p->dim);
	}
}

static void tab_bar(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const int x = ui_tween_at(&v->t_tab, v->now);
	const int cy = BAR_Y + (g->height - BAR_Y) / 2 + 1;

	ui_fill(g, 0, BAR_Y, g->width, g->height - BAR_Y, p->panel);
	for (int i = 0; i < UI_TAB_COUNT; i++) {
		/* a name wider than its cell is cut at the cell's edges */
		const struct ui_rect was = clip_in(g, 120 * i + 2, BAR_Y, 116, g->height - BAR_Y);

		text_center(g, 120 * i, 120 * i + 120, cy, UI_FACE_SMALL_BOLD,
			    ui_tab_names[i], wb_strlen(ui_tab_names[i]),
			    i == (int)v->tab ? p->acc : p->dim);
		g->clip = was;
	}
	ui_fill(g, x + 28, BAR_Y, 64, 3, p->acc);
}

/* M1 to M4's cells; a hold's cell fills as the hold runs. */
static void soft_bar(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		     const struct ui_soft k[4])
{
	const unsigned fill = ui_view_hold_fill(v);
	const int cy = BAR_Y + (g->height - BAR_Y) / 2 + 1;

	ui_fill(g, 0, BAR_Y, g->width, g->height - BAR_Y, p->panel);
	for (int i = 0; i < 4; i++) {
		const int x = 120 * i;
		const bool hold = k[i].kind == UI_SOFT_HOLD;
		/* the sheet's hold cell fills whichever key holds it */
		const bool running = hold && fill > 0u &&
				     (v->sheet != 0u ||
				      (v->held_key != WB_KEY_NONE && v->held_m == (unsigned)i));
		const char *s = running ? "Keep holding" : k[i].label;
		uint16_t c = hold ? p->danger : v->pressed[i] ? p->acc : p->text;

		if (i != 0)
			ui_fill(g, x, BAR_Y + 5, 1, g->height - BAR_Y - 10, p->line);
		if (k[i].kind == UI_SOFT_NONE)
			continue;
		{
			/* a label wider than its cell is cut at the cell's edges */
			const struct ui_rect was = clip_in(g, x + 2, BAR_Y, 116, g->height - BAR_Y);

			text_center(g, x, x + 120, cy, UI_FACE_SMALL_BOLD, s, wb_strlen(s), c);
			g->clip = was;
		}
		if (running) {
			/* the filled part, its text over it in the ink that reads */
			const int w = 119 * (int)fill / 100;
			const struct ui_rect was = clip_in(g, x + 1, BAR_Y, w, g->height - BAR_Y);

			ui_fill(g, x + 1, BAR_Y, w, g->height - BAR_Y, p->danger);
			text_center(g, x, x + 120, cy, UI_FACE_SMALL_BOLD, s, wb_strlen(s),
				    ink_on(p->danger));
			g->clip = was;
		}
	}
}

#define SHEET_H 128
#define SHEET_Y (BAR_Y - 6 - SHEET_H)

static void sheet(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		  const struct metrics *mt, int e)
{
	const int y = BAR_Y + (SHEET_Y - BAR_Y) * e / FULL;
	const unsigned fill = v->sheet != 0u ? ui_view_hold_fill(v) : 0u;
	const char *t = fill > 0u ? "Keep holding. Release to cancel." :
				    "Keep holding to confirm.";
	size_t cut[4];
	const size_t hn = wb_strlen(v->sheet_help);
	const unsigned k = wrap(g, UI_FACE_SMALL, v->sheet_help, hn, 370, cut, 2);
	const struct ui_rect was = clip_in(g, 0, 0, g->width, BAR_Y);
	struct ui_rect w2;

	ui_box(g, 20, y, 440, SHEET_H, 2, p->bg);
	ui_frame(g, 20, y, 440, SHEET_H, 2, 2, p->danger);
	ui_icon(g, UI_ICON_WARNING, 40, y + 18, p->danger);
	w2 = clip_in(g, 24, y, 432, 40);
	(void)text_at(g, 62, y + 24, UI_FACE_TITLE, v->sheet_title, wb_strlen(v->sheet_title),
		      p->text);
	g->clip = w2;
	for (unsigned i = 0; i < k; i++)
		(void)text_at(g, 62, y + 47 + (int)i * mt->line, UI_FACE_SMALL,
			      v->sheet_help + cut[i], line_len(v->sheet_help, cut, i), p->dim);
	ui_box(g, 40, y + 86, 400, 10, 2, p->faint);
	if (fill != 0u)
		ui_box(g, 40, y + 86, 4 * (int)fill, 10, 2, p->danger);
	text_center(g, 20, 460, y + 110, UI_FACE_SMALL_BOLD, t, wb_strlen(t), p->dim);
	g->clip = was;
}

/* Whether a motion still moved after the frame at `since`. */
static bool moved(const struct ui_tween *t, uint32_t since)
{
	return t->dur != 0u && (int32_t)(t->t0 + t->dur - since) > 0;
}

/*
 * The band [*y0, *y1) a frame must draw again, or false for the whole
 * frame: only a motion changed since the frame the target buffer holds (the
 * last one drawn with one buffer, the one before it with two), so what lies
 * outside every part that moved since is as it was there.
 */
static bool band(const struct ui_view *v, const struct ui_gfx *g, int *y0, int *y1)
{
	const struct ui_view_held *h = &v->held[v->target & 1u];
	const uint32_t t = h->at;
	int a = g->height, b = 0;

	if (!h->ok || h->epoch != v->epoch || h->menu != s15_menu_changes(v->menu) ||
	    moved(&v->t_sheet, t))
		return false;
	if (moved(&v->t_sel, t) || moved(&v->t_scroll, t)) {
		a = 0;
		b = has_bar(v) ? BAR_Y : g->height;
	}
	if (moved(&v->t_tab, t)) {
		a = a < BAR_Y ? a : BAR_Y;
		b = g->height;
	}
	if (v->sheet != 0u) {
		/* the hold's fill, on the sheet and in M4's cell */
		a = a < SHEET_Y ? a : SHEET_Y;
		b = g->height;
	}
	*y0 = a;
	*y1 = b;
	return a < b;
}

void ui_view_render(struct ui_view *v, const struct ui_draw_ops *ops,
		    const struct s15_geometry *g15)
{
	struct ui_gfx g;
	struct s15_frame f;
	struct ui_palette p, pd;
	struct metrics mt;
	int e, y0, y1;

	ui_view_sync(v);
	if (v->passthrough) {
		s15_menu_render(v->menu, g15, ops->base);
		ui_view_repaint(v);
		return;
	}
	s15_menu_frame(v->menu, &f);
	p = *ui_palette(v->scheme);
	if (f.gray)
		pal_map(&p, gray_of, 0);
	e = ui_tween_at(&v->t_sheet, v->now);
	pd = p;
	if (e > 0)
		pal_map(&pd, darker, (unsigned)(150 * e / FULL));
	ui_gfx_init(&g, ops, g15->width, g15->height);
	ui_gfx_set_size(&g, (enum ui_text_size)v->menu->text_size);	/* S-15.220 */
	metrics_of(&g, v->menu->compact, &mt);	/* S-15.221 */
	if (band(v, &g, &y0, &y1))
		ui_clip(&g, 0, y0, g.width, y1 - y0);
	ui_fill(&g, 0, 0, g.width, g.height, pd.bg);
	rows(v, &g, &pd, &mt, rows_top(v, &mt, &f), rows_bottom(v, &g));
	if (!v->top)
		heading(&g, &pd, v->pick ? "Color scheme" : f.title != NULL ? f.title : "",
			f.option_on ? mt.notice : 0, mt.sec);
	if (f.option_on)
		notice(&g, &pd, &mt);
	if (e > 0) {
		struct ui_soft k[4];

		wb_fill((uint8_t *)k, 0, sizeof k);
		k[0].kind = UI_SOFT_CANCEL;
		wb_copy((uint8_t *)k[0].label, (const uint8_t *)"Cancel", 7);
		k[3].kind = UI_SOFT_HOLD;
		wb_copy((uint8_t *)k[3].label, (const uint8_t *)"Keep holding", 13);
		soft_bar(v, &g, &p, k);
		sheet(v, &g, &p, &mt, e);
	} else if (v->top) {
		tab_bar(v, &g, &p);
	} else if (has_bar(v)) {
		soft_bar(v, &g, &p, v->soft);
	}
	ui_view_drawn(v);
}
