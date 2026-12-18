/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's view, drawn (waffle/ui/view.h): the header, the rows,
 * the tab bar or the soft keys, and a hold's sheet, through the drawing
 * layer (waffle/ui/gfx.h).
 */
#include "waffle/ui/view.h"

#include "waffle/util/bytes.h"

#define FULL 1024

#define HEAD_H 24
#define Y0 28			/* the rows' top */
#define BAR_Y 198		/* the tab bar's or the soft keys' top */
#define Y1 196			/* the rows' bottom over a bar */
#define Y1_BARE 218		/* and with none */
#define XR 462			/* a row's right edge: values end here */
#define X_TEXT 22		/* content rows and headings */
#define X_ICON 26
#define X_LABEL 46
#define X_STATUS 200		/* a step's bar or result */
#define MARKS_X 392		/* the header's four squares */
#define MARK 14
#define MARK_GAP 22
#define STATUS_R 382		/* the header's small text ends here */

/* Row heights: Spleen's on its 19-pixel grid. */
struct metrics {
	int row;		/* an item, closed */
	int line;		/* a help line's pitch */
	int pad;		/* under an open item's help */
	int help0;		/* the first help line's middle, from the row's top */
	int sec;		/* a section heading */
	int text;		/* a content row */
	int gap;		/* a blank row */
};

static const struct metrics smooth_m = { 24, 15, 7, 34, 20, 18, 6 };
static const struct metrics spleen_m = { 19, 19, 0, 28, 19, 19, 6 };

static const struct metrics *metrics_of(enum ui_font f)
{
	return f == UI_FONT_SMOOTH ? &smooth_m : &spleen_m;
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

/* How many help lines an item shows open, 0 to 2. */
static unsigned help_lines(const struct ui_gfx *g, const struct ui_row *r)
{
	size_t cut[4];
	const size_t n = wb_strlen(r->help);

	return n == 0u ? 0u : wrap(g, UI_FACE_SMALL, r->help, n, XR - X_LABEL, cut, 2);
}

static int open_h(const struct ui_gfx *g, const struct metrics *mt, const struct ui_row *r)
{
	const unsigned k = help_lines(g, r);

	return k == 0u ? mt->row : mt->row + (int)k * mt->line + mt->pad;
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
 * one before) and height; u: the selection's motion, 0 to FULL. Returns
 * the list's height. */
static int layout(const struct ui_view *v, const struct ui_gfx *g, unsigned u, int top[],
		  int h[], int item_top[])
{
	const struct metrics *mt = metrics_of(g->font);
	int y = 0;
	unsigned j = 0;

	for (unsigned i = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];

		if (r->kind == UI_ROW_ITEM && r->section != NULL)
			y += mt->sec;
		top[i] = y;
		h[i] = row_h(mt, r);
		if (r->kind == UI_ROW_ITEM) {
			const int d = open_h(g, mt, r) - mt->row;

			if (item_top != NULL)
				item_top[j] = y - (r->section != NULL ? mt->sec : 0);
			if (!v->no_keys && j == v->sel)
				h[i] += d * (int)u / FULL;
			else if (!v->no_keys && j == v->sel_from)
				h[i] += d - d * (int)u / FULL;
			j++;
		}
		y += h[i];
	}
	return y;
}

/* ---- the parts ---- */

static void header(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		   const struct s15_frame *f)
{
	const uint16_t bar = f->option_on ? p->danger : p->acc;
	const uint16_t ink = f->option_on ? ink_on(bar) : p->ink;
	const uint16_t soft = ui_mix(bar, ink, 190);
	const char *title = v->top ? ui_tab_names[v->tab] : f->title != NULL ? f->title : "";
	char words[3][24];
	size_t nw = 0;
	int end, x;

	ui_fill(g, 0, 0, g->width, HEAD_H, bar);
	end = text_at(g, 10, 12, UI_FACE_TITLE, title, wb_strlen(title), ink);
	for (int i = 0; i < 4; i++) {
		const int mx = MARKS_X + MARK_GAP * i;
		const uint16_t c = ui_mix(bar, ink, 150);

		if (i == (int)v->tab)
			ui_fill(g, mx, 5, MARK, MARK, c);
		else
			ui_frame(g, mx, 5, MARK, MARK, 2, 0, c);
	}
	/* the running slot, USB and the version; with protected writes on, that
	 * alone; what does not fit beside the title is left out */
	if (f->option_on) {
		wb_copy((uint8_t *)words[nw++], (const uint8_t *)"Protected writes on", 20);
	} else {
		const char *ver = f->version != NULL ? f->version : "";
		size_t n = wb_strlen(ver);

		if (f->slot == S15_SLOT_UNKNOWN) {
			wb_copy((uint8_t *)words[nw++], (const uint8_t *)"SLOT", 5);
		} else {
			wb_copy((uint8_t *)words[nw], (const uint8_t *)"SLOT1", 6);
			words[nw++][4] = (char)('0' + s15_slot_number(f->slot) % 10u);
		}
		if ((f->status & S15_STATUS_USB) != 0u)
			wb_copy((uint8_t *)words[nw++], (const uint8_t *)"USB", 4);
		if (n > sizeof words[0] - 2u)
			n = sizeof words[0] - 2u;
		words[nw][0] = 'v';
		wb_copy((uint8_t *)words[nw] + 1, (const uint8_t *)ver, n);
		words[nw++][n + 1u] = '\0';
	}
	while (nw > 0u) {
		int w = 0;

		for (size_t i = 0; i < nw; i++)
			w += ui_text_width(g, UI_FACE_SMALL_BOLD, words[i], wb_strlen(words[i])) +
			     (i != 0u ? 10 : 0);
		if (STATUS_R - w >= end + 12)
			break;
		/* the version goes first, then USB */
		nw = nw >= 2u ? nw - 1u : 0u;
		if (nw == 1u && f->option_on)
			nw = 0;
	}
	x = STATUS_R;
	for (size_t i = nw; i > 0u; i--) {
		x = text_right(g, x, 12, UI_FACE_SMALL_BOLD, words[i - 1u],
			       wb_strlen(words[i - 1u]), soft) - 10;
	}
}

/* The switch, its knob at the right while on. */
static void toggle(struct ui_gfx *g, const struct ui_palette *p, int xr, int cy, bool on,
		   bool care)
{
	ui_box(g, xr - 30, cy - 8, 30, 16, 2, on ? (care ? p->danger : p->acc) : p->faint);
	ui_box(g, xr - 27 + (on ? 14 : 0), cy - 5, 10, 10, 1, p->bg);
}

/* An item's value at its right; returns where it begins. */
static int value(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		 const struct ui_row *r, int xr, int cy)
{
	const size_t n = wb_strlen(r->text), ln = part(r->text, n, 0);
	const char *hint = ln < n ? r->text + ln + 1u : "";
	const size_t hn = ln < n ? n - ln - 1u : 0u;
	uint16_t c = r->care ? p->danger : p->dim;

	if (r->digit == v->flash_digit) {
		const int32_t e = ui_tween_at(&v->t_flash, v->now);

		if (e > 0)
			c = ui_mix(c, p->acc, (unsigned)(e * 255 / FULL));
	}
	switch (r->value) {
	case UI_VAL_SWITCH:
		toggle(g, p, xr, cy, r->on, r->care);
		return text_right(g, xr - 38, cy, UI_FACE_SMALL_BOLD, hint, hn, c);
	case UI_VAL_HOLD: {
		const bool held = r->style == S15_ST_ARMED;

		if (held)
			ui_box(g, xr - 46, cy - 8, 46, 16, 2, p->danger);
		else
			ui_frame(g, xr - 46, cy - 8, 46, 16, 1, 2, p->danger);
		text_center(g, xr - 46, xr, cy, UI_FACE_SMALL_BOLD, "Hold", 4,
			    held ? ink_on(p->danger) : p->danger);
		return xr - 46;
	}
	case UI_VAL_NEXT:
		ui_icon(g, UI_ICON_NEXT, xr - 10, cy - 6, p->dim);
		return hn != 0u ? text_right(g, xr - 16, cy, UI_FACE_SMALL_BOLD, hint, hn, c) :
				  xr - 12;
	case UI_VAL_TEXT:
		return text_right(g, xr, cy, UI_FACE_SMALL_BOLD, hint, hn, c);
	case UI_VAL_PICK: {
		const int x = xr - 36;

		if (r->on) {
			ui_box(g, x, cy - 8, 36, 16, 2, p->acc);
			text_center(g, x, xr, cy, UI_FACE_SMALL_BOLD, "Yes", 3, p->ink);
		} else {
			ui_frame(g, x, cy - 8, 36, 16, 1, 2, p->faint);
			text_center(g, x, xr, cy, UI_FACE_SMALL_BOLD, "No", 2, p->dim);
		}
		return hn != 0u ? text_right(g, x - 10, cy, UI_FACE_SMALL, hint, hn, p->dim) : x;
	}
	default:
		return xr;
	}
}

static void heading(struct ui_gfx *g, const struct ui_palette *p, const char *s, int y, int ox,
		    int h)
{
	char up[32];
	size_t n = wb_strlen(s);
	int cy = y + h / 2 + 2, end;

	if (n > sizeof up)
		n = sizeof up;
	for (size_t i = 0; i < n; i++)
		up[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 'a' + 'A') : s[i];
	end = text_at(g, X_TEXT + ox, cy, UI_FACE_SMALL_BOLD, up, n, p->dim);
	ui_fill(g, end + 8, cy, XR + ox - end - 8, 1, p->line);
}

static void item(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		 const struct ui_row *r, int y, int h, bool sel, int ox)
{
	const struct metrics *mt = metrics_of(g->font);
	const int cy = y + mt->row / 2;
	const enum ui_face face = sel ? UI_FACE_BODY_BOLD : UI_FACE_BODY;
	const size_t ln = part(r->text, wb_strlen(r->text), 0);
	int left;
	struct ui_rect was;

	if (r->icon != UI_NO_ICON)
		ui_icon(g, (enum ui_icon)r->icon, X_ICON + ox, cy - 6,
			r->icon == UI_ICON_WARNING ? p->danger : sel ? p->acc : p->dim);
	left = value(v, g, p, r, XR + ox, cy);
	was = clip_in(g, 0, y, left - 8, mt->row);
	(void)text_at(g, X_LABEL + ox, cy, face, r->text, ln, p->text);
	g->clip = was;
	/* the help, while the row is open far enough */
	if (h > mt->row + mt->line / 2 && r->help[0] != '\0') {
		size_t cut[4];
		const size_t n = wb_strlen(r->help);
		const unsigned k = wrap(g, UI_FACE_SMALL, r->help, n, XR - X_LABEL, cut, 2);

		was = clip_in(g, 0, y + mt->row, XR + ox, h - mt->row);
		for (unsigned i = 0; i < k; i++)
			(void)text_at(g, X_LABEL + ox, y + mt->help0 + (int)i * mt->line,
				      UI_FACE_SMALL, r->help + cut[i], line_len(r->help, cut, i),
				      p->dim);
		g->clip = was;
	}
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
		 int ox)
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
		ui_icon(g, UI_ICON_CHECK, X_TEXT + ox, cy - 6, p->ok);
		c = p->ok;
		break;
	case S15_ST_STEP_FAIL:
		ui_icon(g, UI_ICON_CROSS, X_TEXT + ox, cy - 6, p->danger);
		c = p->danger;
		break;
	case S15_ST_STEP_SKIP:
		ui_fill(g, X_TEXT + 2 + ox, cy, 8, 2, p->dim);
		c = p->dim;
		break;
	default:
		ui_box(g, X_TEXT + 3 + ox, cy - 3, 6, 6, 1, p->acc);
		c = p->acc;
		break;
	}
	was = clip_in(g, 0, cy - 10, X_STATUS - 6 + ox, 20);
	(void)text_at(g, X_TEXT + 18 + ox, cy, UI_FACE_BODY, s, l0,
		      r->style == S15_ST_STEP_SKIP ? p->dim : p->text);
	g->clip = was;
	if (sn == 0u)
		return;
	if (r->style == S15_ST_STEP_RUN && percent(st, sn, &pc)) {
		const int w = XR - 52 - X_STATUS;
		const char *t = ex != NULL ? ex : st;
		const size_t tn = ex != NULL ? wb_strlen(ex) : sn;

		ui_box(g, X_STATUS + ox, cy - 4, w, 8, 1, p->faint);
		if (pc != 0u)
			ui_box(g, X_STATUS + ox, cy - 4, w * (int)pc / 100, 8, 1, p->acc);
		(void)text_right(g, XR + ox, cy, UI_FACE_SMALL_BOLD, t, tn, p->acc);
		return;
	}
	(void)text_at(g, X_STATUS + ox, cy, UI_FACE_BODY, st, n - l0 - 1u, c);
}

static void kv(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int cy,
	       int ox)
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
		const struct ui_rect was = clip_in(g, col[k] + ox, cy - 10, right - col[k], 20);

		(void)text_at(g, col[k] + ox, cy, k % 2u == 0u ? UI_FACE_SMALL : UI_FACE_BODY,
			      s + at, pn, k % 2u == 0u ? p->dim : p->text);
		g->clip = was;
		at += pn + 1u;
		k++;
	}
}

static void content(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int y,
		    int h, int ox)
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
		(void)text_at(g, X_TEXT + ox, cy, UI_FACE_SMALL, s, n, p->dim);
		break;
	case S15_ST_HEAD:
		(void)text_at(g, X_TEXT + ox, cy, UI_FACE_BODY_BOLD, s, n, p->text);
		break;
	case S15_ST_OK:
		ui_icon(g, UI_ICON_CHECK, X_TEXT + ox, cy - 6, p->ok);
		(void)text_at(g, X_TEXT + 18 + ox, cy, UI_FACE_BODY, s, n, p->ok);
		break;
	case S15_ST_WARN:
		ui_icon(g, UI_ICON_WARNING, X_TEXT + ox, cy - 6, p->acc);
		(void)text_at(g, X_TEXT + 18 + ox, cy, UI_FACE_BODY, s, n, p->acc);
		break;
	case S15_ST_ERROR:
		ui_icon(g, UI_ICON_WARNING, X_TEXT + ox, cy - 6, p->danger);
		(void)text_at(g, X_TEXT + 18 + ox, cy, UI_FACE_BODY, s, n, p->danger);
		break;
	case S15_ST_KV:
		kv(g, p, r, cy, ox);
		break;
	case S15_ST_STEP_RUN:
	case S15_ST_STEP_OK:
	case S15_ST_STEP_SKIP:
	case S15_ST_STEP_FAIL:
		step(g, p, r, cy, ox);
		break;
	case S15_ST_PICK_OFF: {
		const size_t l0 = part(s, n, 0);

		(void)text_at(g, X_LABEL + ox, cy, UI_FACE_BODY, s, l0, p->dim);
		if (l0 < n)
			(void)text_right(g, XR + ox, cy, UI_FACE_SMALL, s + l0 + 1u, n - l0 - 1u,
					 p->dim);
		break;
	}
	default:
		(void)text_at(g, X_TEXT + ox, cy, UI_FACE_BODY, s, n, p->text);
		break;
	}
}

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

/* The rows under the header: the highlight, then each row; a thin bar at
 * the right when they do not fit. */
static void rows(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const struct metrics *mt = metrics_of(g->font);
	const int y1 = has_bar(v) ? Y1 : Y1_BARE, view = y1 - Y0;
	const int u = ui_tween_at(&v->t_sel, v->now);
	const int ox = ui_tween_at(&v->t_slide, v->now);
	int top[UI_VIEW_ROWS], h[UI_VIEW_ROWS], ftop[UI_VIEW_ROWS], fh[UI_VIEW_ROWS];
	int itop[UI_VIEW_ROWS];
	int total, target, scroll, base;
	struct ui_rect was;

	/* where the scroll goes: the selection whole in view; content alone
	 * shows its newest rows on the screens that add them as they go */
	total = layout(v, g, FULL, ftop, fh, itop);
	target = v->scroll_to > 0 ? v->scroll_to : 0;
	if (v->nitems != 0u && !v->no_keys) {
		const unsigned r = v->item[v->sel];
		const int a = itop[v->sel], b = ftop[r] + fh[r];

		if (a < target)
			target = a;
		if (b > target + view) {
			target = b - view;
			/* a whole row at the top */
			for (unsigned i = 0; i < v->nrows; i++) {
				const int t = ftop[i] - (v->row[i].kind == UI_ROW_ITEM &&
							 v->row[i].section != NULL ?
							 metrics_of(g->font)->sec : 0);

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
	scroll = ui_view_scroll(v, target);
	(void)layout(v, g, (unsigned)u, top, h, NULL);
	base = Y0 - scroll;

	was = clip_in(g, 0, Y0, g->width, view);
	if (v->nitems != 0u && !v->no_keys) {
		const unsigned a = v->item[v->sel_from < v->nitems ? v->sel_from : v->sel];
		const unsigned b = v->item[v->sel];
		const int hy = base + top[a] + (top[b] - top[a]) * u / FULL;
		const int hh = h[a] + (h[b] - h[a]) * u / FULL;

		ui_box(g, 8 + ox, hy + 1, 464, hh - 2, 2, p->panel);
		ui_box(g, 8 + ox, hy + 5, 3, hh - 10, 1, p->acc);
	}
	for (unsigned i = 0, j = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];
		const int y = base + top[i];

		if (y > y1 || y + h[i] < Y0 - mt->sec) {
			if (r->kind == UI_ROW_ITEM)
				j++;
			continue;
		}
		if (r->kind == UI_ROW_ITEM) {
			if (r->section != NULL)
				heading(g, p, r->section, y - mt->sec, ox, mt->sec);
			item(v, g, p, r, y, h[i], j == v->sel && !v->no_keys, ox);
			j++;
		} else if (r->kind == UI_ROW_TEXT) {
			content(g, p, r, y, h[i], ox);
		}
	}
	g->clip = was;
	if (total > view) {
		const int bh = view * view / total, room = view - 4;

		ui_fill(g, 475, Y0 + 2, 2, room, p->line);
		ui_fill(g, 475, Y0 + 2 + (room - bh) * scroll / (total - view), 2, bh, p->dim);
	}
}

static void tab_bar(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const int x = ui_tween_at(&v->t_tab, v->now);

	ui_fill(g, 0, BAR_Y, g->width, g->height - BAR_Y, p->panel);
	for (int i = 0; i < UI_TAB_COUNT; i++)
		text_center(g, 120 * i, 120 * i + 120, BAR_Y + 13, UI_FACE_SMALL_BOLD,
			    ui_tab_names[i], wb_strlen(ui_tab_names[i]),
			    i == (int)v->tab ? p->acc : p->dim);
	ui_fill(g, x + 28, BAR_Y, 64, 3, p->acc);
}

/* M1 to M4's cells; a hold's cell fills as the hold runs. */
static void soft_bar(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		     const struct ui_soft k[4])
{
	const unsigned fill = ui_view_hold_fill(v);

	ui_fill(g, 0, BAR_Y, g->width, g->height - BAR_Y, p->panel);
	for (int i = 0; i < 4; i++) {
		const int x = 120 * i;
		const bool hold = k[i].kind == UI_SOFT_HOLD;
		const bool running = hold && v->held_key != WB_KEY_NONE &&
				     v->held_m == (unsigned)i && fill > 0u;
		const char *s = running ? "Keep holding" : k[i].label;
		uint16_t c = hold ? p->danger : v->pressed[i] ? p->acc : p->text;

		if (i != 0)
			ui_fill(g, x, BAR_Y + 5, 1, 14, p->line);
		if (k[i].kind == UI_SOFT_NONE)
			continue;
		text_center(g, x, x + 120, BAR_Y + 13, UI_FACE_SMALL_BOLD, s, wb_strlen(s), c);
		if (running) {
			/* the filled part, its text over it in the ink that reads */
			const int w = 119 * (int)fill / 100;
			const struct ui_rect was = clip_in(g, x + 1, BAR_Y, w, g->height - BAR_Y);

			ui_fill(g, x + 1, BAR_Y, w, g->height - BAR_Y, p->danger);
			text_center(g, x, x + 120, BAR_Y + 13, UI_FACE_SMALL_BOLD, s, wb_strlen(s),
				    ink_on(p->danger));
			g->clip = was;
		}
	}
}

#define SHEET_H 128
#define SHEET_Y (BAR_Y - 6 - SHEET_H)

static void sheet(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p, int e)
{
	const struct metrics *mt = metrics_of(g->font);
	const int y = BAR_Y + (SHEET_Y - BAR_Y) * e / FULL;
	const unsigned fill = v->sheet != 0u ? ui_view_hold_fill(v) : 0u;
	const char *t = fill > 0u ? "Keep holding. Release to cancel." :
				    "Hold M4 for 5 s to confirm.";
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
		(void)text_at(g, 62, y + 46 + (int)i * (mt->line + 1), UI_FACE_SMALL,
			      v->sheet_help + cut[i], line_len(v->sheet_help, cut, i), p->dim);
	ui_box(g, 40, y + 84, 400, 10, 2, p->faint);
	if (fill != 0u)
		ui_box(g, 40, y + 84, 4 * (int)fill, 10, 2, p->danger);
	text_center(g, 20, 460, y + 108, UI_FACE_SMALL_BOLD, t, wb_strlen(t), p->dim);
	g->clip = was;
}

void ui_view_render(struct ui_view *v, const struct ui_draw_ops *ops,
		    const struct s15_geometry *g15)
{
	struct ui_gfx g;
	struct s15_frame f;
	struct ui_palette p, pd;
	int e;

	ui_view_sync(v);
	if (v->passthrough) {
		s15_menu_render(v->menu, g15, ops->base);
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
	ui_gfx_init(&g, ops, v->font, g15->width, g15->height);
	ui_fill(&g, 0, 0, g.width, g.height, pd.bg);
	rows(v, &g, &pd);
	header(v, &g, &pd, &f);
	if (e > 0) {
		struct ui_soft k[4];

		wb_fill((uint8_t *)k, 0, sizeof k);
		k[0].kind = UI_SOFT_CANCEL;
		wb_copy((uint8_t *)k[0].label, (const uint8_t *)"Cancel", 7);
		k[3].kind = UI_SOFT_HOLD;
		wb_copy((uint8_t *)k[3].label, (const uint8_t *)"Hold 5 s", 9);
		soft_bar(v, &g, &p, k);
		sheet(v, &g, &p, e);
	} else if (v->top) {
		tab_bar(v, &g, &p);
	} else if (has_bar(v)) {
		soft_bar(v, &g, &p, v->soft);
	}
}
