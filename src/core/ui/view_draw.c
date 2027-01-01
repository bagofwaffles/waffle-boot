/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's view, drawn (waffle/ui/view.h): the protected-writes
 * notice and a lower screen's title, the rows, the tab bar or the soft
 * keys, and a hold's sheet, through the drawing layer (waffle/ui/gfx.h).
 */
#include "view_priv.h"

#include "waffle/ui/form.h"
#include "waffle/util/bytes.h"

#define FULL UV_FULL
#define BAR_Y UV_BAR_Y
#define TOP_PAD 4		/* over a tab page's rows */
#define XR 462			/* a row's right edge: values end here */
#define X_TEXT 22		/* content rows and headings */
#define X_ICON 26
#define X_LABEL 46
#define X_STATUS 200		/* a step's bar or result */
#define KV_GAP 8		/* between the columns of keys and values */

static void metrics_of(const struct ui_gfx *g, bool compact, struct uv_metrics *m)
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

int uv_text_at(struct ui_gfx *g, int x, int cy, enum ui_face f, const char *s, size_t n,
		   uint16_t c)
{
	return ui_text(g, x, mid(g, f, cy), f, s, n, c);
}

int uv_text_right(struct ui_gfx *g, int r, int cy, enum ui_face f, const char *s, size_t n,
		      uint16_t c)
{
	const int x = r - ui_text_width(g, f, s, n);

	(void)ui_text(g, x, mid(g, f, cy), f, s, n, c);
	return x;
}

/* Text in w pixels from x: the longest start of it that fits with "..."
 * after it, where the whole does not. */
int uv_text_fit(struct ui_gfx *g, int x, int cy, enum ui_face f, const char *s, size_t n,
		    int w, uint16_t c)
{
	const int dots = ui_text_width(g, f, "...", 3);

	if (ui_text_width(g, f, s, n) <= w)
		return uv_text_at(g, x, cy, f, s, n, c);
	while (n > 0u && ui_text_width(g, f, s, n) + dots > w)
		n--;
	while (n > 0u && s[n - 1u] == ' ')
		n--;
	x = uv_text_at(g, x, cy, f, s, n, c);
	return uv_text_at(g, x, cy, f, "...", 3, c);
}

void uv_text_center(struct ui_gfx *g, int a, int b, int cy, enum ui_face f, const char *s,
			size_t n, uint16_t c)
{
	(void)ui_text(g, a + (b - a - ui_text_width(g, f, s, n)) / 2, mid(g, f, cy), f, s, n, c);
}

/* The clip narrowed to (x, y, w, h); returns the one before. */
struct ui_rect uv_clip_in(struct ui_gfx *g, int x, int y, int w, int h)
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
uint16_t uv_ink_on(uint16_t c)
{
	const unsigned r = (unsigned)c >> 11, gr = ((unsigned)c >> 5) & 0x3Fu;
	const unsigned b = (unsigned)c & 0x1Fu;

	return r * 2u * 299u + gr * 587u + b * 2u * 114u > 32u * 1000u ? 0x0000u : 0xFFFFu;
}

void uv_fade(struct ui_palette *p, uint16_t c, unsigned a)
{
	const struct ui_palette was = *p;

	p->panel = ui_mix(was.panel, c, a);
	p->line = ui_mix(was.line, c, a);
	p->text = ui_mix(was.text, c, a);
	p->dim = ui_mix(was.dim, c, a);
	p->faint = ui_mix(was.faint, c, a);
	p->acc = ui_mix(was.acc, c, a);
	p->danger = ui_mix(was.danger, c, a);
	p->ok = ui_mix(was.ok, c, a);
}

struct ui_palette uv_on_bar(const struct ui_palette *p, uint16_t c, uint16_t ink)
{
	struct ui_palette o = *p;

	o.bg = c;
	o.panel = c;
	o.line = o.faint = ui_mix(c, ink, 96u);
	o.text = o.dim = o.acc = o.danger = o.ok = ink;
	o.ink = c;
	return o;
}

/* ---- the layout ---- */

/* Whether the screen has a bar under its rows: the tabs or a soft key. */
static bool has_bar(const struct ui_view *v)
{
	if (v->style != NULL)
		return v->style->bar;
	if (v->top)
		return true;
	for (unsigned i = 0; !v->no_keys && i < 4u; i++)
		if (v->soft[i].kind != UI_SOFT_NONE)
			return true;
	return false;
}

/* Where the rows begin: under the notice and a lower screen's title. */
static int rows_top(const struct ui_view *v, const struct uv_metrics *mt, const struct s15_frame *f)
{
	return (f->option_on ? mt->notice : 0) + (v->top ? TOP_PAD : mt->sec);
}

/* And where they end. */
static int rows_bottom(const struct ui_view *v, const struct ui_gfx *g)
{
	return has_bar(v) ? BAR_Y - 2 : g->height - 4;
}

/* The face and the left edge of a content row's text, and its length, less
 * the spaces it begins with: a dim row's are the console's indent, the
 * others' put the text under that of a row with an icon. False for a row in
 * columns. */
static bool prose(const struct uv_list *l, const struct ui_row *r, enum ui_face *f, int *x,
		  const char **s, size_t *n)
{
	*f = UI_FACE_BODY;
	*x = l->x_text + r->in;
	*s = r->text;
	*n = wb_strlen(r->text);
	if (r->style != S15_ST_DIM && **s == ' ')
		*x += 18;
	while (*n > 0u && **s == ' ') {
		(*s)++;
		(*n)--;
	}
	switch (r->style) {
	case S15_ST_DIM:
		*f = UI_FACE_SMALL;
		return true;
	case S15_ST_HEAD:
		*f = l->head;
		return true;
	case S15_ST_OK:
	case S15_ST_WARN:
	case S15_ST_ERROR:
		*x += 18;		/* after its icon */
		return true;
	case S15_ST_KV:
	case S15_ST_STEP_RUN:
	case S15_ST_STEP_OK:
	case S15_ST_STEP_SKIP:
	case S15_ST_STEP_FAIL:
	case S15_ST_PICK_OFF:
		return false;
	default:
		return true;
	}
}

int uv_text_h(const struct ui_gfx *g, const struct uv_list *l, const struct ui_row *r)
{
	enum ui_face f;
	const char *s;
	size_t n;
	int x;

	if (prose(l, r, &f, &x, &s, &n) && n != 0u) {
		size_t cut[4];

		return l->m.text * (int)wrap(g, f, s, n, l->xe - x, cut, 3);
	}
	return l->m.text;
}

static int row_h(const struct ui_gfx *g, const struct uv_list *l, const struct ui_row *r)
{
	if (r->kind == UI_ROW_GAP)
		return l->m.gap;
	if (r->kind == UI_ROW_ITEM)
		return l->m.row;
	return uv_text_h(g, l, r);
}

/* Each row's top (from the list's top, a heading over it included in the
 * one before) and height. Returns the list's height. */
static int layout(const struct ui_view *v, const struct ui_gfx *g, const struct uv_list *l,
		  int top[], int h[])
{
	int y = 0;

	for (unsigned i = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];

		if (r->section != NULL)
			y += l->m.sec;
		top[i] = y;
		h[i] = row_h(g, l, r);
		y += h[i];
	}
	return y;
}

/* ---- the parts ---- */

/* While protected writes is on, on every screen. */
void uv_notice(struct ui_gfx *g, const struct ui_palette *p, const struct uv_metrics *mt, int x,
	       int w)
{
	static const char s[] = "Protected writes on";
	const int cy = mt->notice / 2;
	const uint16_t ink = uv_ink_on(p->danger);

	ui_box(g, x, 2, w, mt->notice - 4, 2, p->danger);
	ui_icon(g, UI_ICON_LOCK, x + 8, cy - 6, ink);
	(void)uv_text_at(g, x + 26, cy, UI_FACE_SMALL_BOLD, s, sizeof s - 1u, ink);
}

/* The switch, its knob at the right while on. */
static void toggle(struct ui_gfx *g, const struct ui_palette *p, const struct uv_metrics *mt, int xr,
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
static int value(struct ui_gfx *g, const struct ui_palette *p, const struct uv_metrics *mt,
		 const struct ui_row *r, int xr, int cy)
{
	const size_t n = wb_strlen(r->text), ln = uv_part(r->text, n, 0);
	const char *hint = ln < n ? r->text + ln + 1u : "";
	const size_t hn = ln < n ? n - ln - 1u : 0u;
	const uint16_t c = r->care ? p->danger : p->dim;
	const int ch = mt->chip;

	switch (r->value) {
	case UI_VAL_SWITCH:
		toggle(g, p, mt, xr, cy, r->on, r->care);
		return uv_text_right(g, xr - 2 * ch - 6, cy, UI_FACE_SMALL_BOLD, hint, hn, c);
	case UI_VAL_HOLD: {
		const bool held = r->style == S15_ST_ARMED;
		const int w = chip_w(g, "Hold", 4, 46);

		if (held)
			ui_box(g, xr - w, cy - ch / 2, w, ch, 2, p->danger);
		else
			ui_frame(g, xr - w, cy - ch / 2, w, ch, 1, 2, p->danger);
		uv_text_center(g, xr - w, xr, cy, UI_FACE_SMALL_BOLD, "Hold", 4,
			    held ? uv_ink_on(p->danger) : p->danger);
		return xr - w;
	}
	case UI_VAL_NEXT:
		ui_icon(g, UI_ICON_NEXT, xr - 10, cy - 6, p->dim);
		return hn != 0u ? uv_text_right(g, xr - 16, cy, UI_FACE_SMALL_BOLD, hint, hn, c) :
				  xr - 12;
	case UI_VAL_TEXT:
		return uv_text_right(g, xr, cy, UI_FACE_SMALL_BOLD, hint, hn, c);
	case UI_VAL_PICK: {
		const int w = chip_w(g, "Yes", 3, 36), x = xr - w;

		if (r->on) {
			ui_box(g, x, cy - ch / 2, w, ch, 2, p->acc);
			uv_text_center(g, x, xr, cy, UI_FACE_SMALL_BOLD, "Yes", 3, p->ink);
		} else {
			ui_frame(g, x, cy - ch / 2, w, ch, 1, 2, p->faint);
			uv_text_center(g, x, xr, cy, UI_FACE_SMALL_BOLD, "No", 2, p->dim);
		}
		return hn != 0u ? uv_text_right(g, x - 10, cy, UI_FACE_SMALL, hint, hn, p->dim) : x;
	}
	default:
		return xr;
	}
}

int uv_value_text(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int xr,
		  int cy, bool chevron)
{
	const size_t n = wb_strlen(r->text), ln = uv_part(r->text, n, 0);
	const char *hint = ln < n ? r->text + ln + 1u : "";
	const size_t hn = ln < n ? n - ln - 1u : 0u;
	const enum ui_face f = UI_FACE_SMALL_BOLD;

	switch (r->value) {
	case UI_VAL_SWITCH:
		return uv_text_right(g, xr, cy, f, hint, hn,
				     r->care ? p->danger : r->on ? p->acc : p->dim);
	case UI_VAL_HOLD:
		return uv_text_right(g, xr, cy, f, "Hold", 4, p->danger);
	case UI_VAL_NEXT:
		if (chevron) {
			ui_icon(g, UI_ICON_NEXT, xr - 10, cy - 6, p->dim);
			xr -= 16;
		}
		return uv_text_right(g, xr, cy, f, hint, hn, r->care ? p->danger : p->dim);
	case UI_VAL_TEXT:
		return uv_text_right(g, xr, cy, f, hint, hn, r->care ? p->danger : p->dim);
	case UI_VAL_PICK: {
		const int x = uv_text_right(g, xr, cy, f, r->on ? "Yes" : "No", r->on ? 3 : 2,
					    r->on ? p->acc : p->dim);

		return hn != 0u ? uv_text_right(g, x - 10, cy, UI_FACE_SMALL, hint, hn, p->dim) : x;
	}
	default:
		return xr;
	}
}

/* A section's heading, and a lower screen's title: capitals, a rule after. */
void uv_heading(struct ui_gfx *g, const struct ui_palette *p, const char *s, int y, int h)
{
	char up[32];
	size_t n = wb_strlen(s);
	int cy = y + h / 2 + 2, end;

	if (n > sizeof up)
		n = sizeof up;
	for (size_t i = 0; i < n; i++)
		up[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 'a' + 'A') : s[i];
	end = uv_text_at(g, X_TEXT, cy, UI_FACE_SMALL_BOLD, up, n, p->dim);
	ui_fill(g, end + 8, cy, XR - end - 8, 1, p->line);
}

static void item(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		 const struct uv_list *l, const struct ui_row *r, int y, bool sel)
{
	const struct uv_metrics *mt = &l->m;
	const int cy = y + mt->row / 2;
	const size_t ln = uv_part(r->text, wb_strlen(r->text), 0);
	const uint16_t ink = r->icon == UI_ICON_WARNING ? p->danger : sel ? p->acc : p->dim;
	int left;
	struct ui_rect was;

	if (v->digits && r->key >= 1u && r->key <= 8u) {
		/* S-15.219: its number key in the icon's place */
		const char d = (char)('0' + r->key);

		uv_text_center(g, X_ICON, X_ICON + 12, cy, UI_FACE_SMALL_BOLD, &d, 1, ink);
	} else if (r->icon != UI_NO_ICON) {
		ui_icon(g, (enum ui_icon)r->icon, X_ICON, cy - 6, ink);
	}
	left = value(g, p, mt, r, XR, cy);
	was = uv_clip_in(g, 0, y, left - 8, mt->row);
	(void)uv_text_fit(g, X_LABEL, cy, UI_FACE_BODY, r->text, ln, left - 8 - X_LABEL, p->text);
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

static void step(struct ui_gfx *g, const struct ui_palette *p, const struct uv_list *l,
		 const struct ui_row *r, int cy, int h)
{
	const int xt = l->x_text + r->in, xs = l->x_status;
	const char *s = r->text;
	const size_t n = wb_strlen(s), l0 = uv_part(s, n, 0);
	const char *st = l0 < n ? s + l0 + 1u : "";
	const size_t sn = l0 < n ? uv_part(s, n, l0 + 1u) : 0u;
	const char *ex = l0 + 1u + sn < n ? st + sn + 1u : NULL;
	uint16_t c;
	unsigned pc;
	struct ui_rect was;

	switch (r->style) {
	case S15_ST_STEP_OK:
		ui_icon(g, UI_ICON_CHECK, xt, cy - 6, p->ok);
		c = p->ok;
		break;
	case S15_ST_STEP_FAIL:
		ui_icon(g, UI_ICON_CROSS, xt, cy - 6, p->danger);
		c = p->danger;
		break;
	case S15_ST_STEP_SKIP:
		ui_fill(g, xt + 2, cy, 8, 2, p->dim);
		c = p->dim;
		break;
	default:
		ui_box(g, xt + 3, cy - 3, 6, 6, 1, p->acc);
		c = p->acc;
		break;
	}
	was = uv_clip_in(g, 0, cy - h / 2, xs - 6, h);
	(void)uv_text_fit(g, xt + 18, cy, UI_FACE_BODY, s, l0, xs - 6 - xt - 18,
		       r->style == S15_ST_STEP_SKIP ? p->dim : p->text);
	g->clip = was;
	if (sn == 0u)
		return;
	if (r->style == S15_ST_STEP_RUN && percent(st, sn, &pc)) {
		const int w = (l->xe - 10) - 52 - xs;
		const char *t = ex != NULL ? ex : st;
		const size_t tn = ex != NULL ? wb_strlen(ex) : sn;

		ui_box(g, xs, cy - 4, w, 8, 1, p->faint);
		if (pc != 0u)
			ui_box(g, xs, cy - 4, w * (int)pc / 100, 8, 1, p->acc);
		(void)uv_text_right(g, (l->xe - 10), cy, UI_FACE_SMALL_BOLD, t, tn, p->acc);
		return;
	}
	(void)uv_text_fit(g, xs, cy, UI_FACE_BODY, st, n - l0 - 1u, l->xe - xs, c);
}

/* Column k of a row of keys and values. */
static enum ui_face kv_face(const struct uv_list *l, unsigned k)
{
	return k % 2u == 0u || l->small_kv ? UI_FACE_SMALL : UI_FACE_BODY;
}

void uv_fit_kv(const struct ui_view *v, const struct ui_gfx *g, struct uv_list *l)
{
	int need[4] = { 0, 0, 0, 0 }, end = l->xe;
	unsigned cols = 0;

	for (unsigned i = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];
		const size_t n = wb_strlen(r->text);
		const size_t l0 = uv_part(r->text, n, 0);
		const bool pair = l0 < n && l0 + 1u + uv_part(r->text, n, l0 + 1u) < n;

		if (r->kind != UI_ROW_TEXT || r->style != S15_ST_KV)
			continue;
		if (l->xe - r->in < end)
			end = l->xe - r->in;
		for (size_t at = 0, k = 0; at <= n && k < 4u; k++) {
			const size_t pn = uv_part(r->text, n, at);
			const int w = ui_text_width(g, kv_face(l, (unsigned)k), r->text + at, pn);

			/* a value alone on its row has the rest of it */
			if ((k != 1u || pair) && w > need[k])
				need[k] = w;
			if (k + 1u > cols)
				cols = (unsigned)k + 1u;
			at += pn + 1u;
		}
	}
	for (unsigned k = 1; k < cols; k++)
		if (l->kv[k] < l->kv[k - 1u] + need[k - 1u] + KV_GAP)
			l->kv[k] = l->kv[k - 1u] + need[k - 1u] + KV_GAP;
	if (cols < 4u)
		return;
	for (unsigned k = 3; k >= 1u; k--) {
		if (l->kv[k] > end - need[k])
			l->kv[k] = end - need[k];
		end = l->kv[k] - KV_GAP;
	}
	/* too much for the row: a value is cut before a key is */
	if (l->kv[1] < l->kv[0] + need[0] + KV_GAP)
		l->kv[1] = l->kv[0] + need[0] + KV_GAP;
}

static void kv(struct ui_gfx *g, const struct ui_palette *p, const struct uv_list *l,
	       const struct ui_row *r, int cy, int h)
{
	const int col[5] = { l->kv[0] + r->in, l->kv[1] + r->in, l->kv[2] + r->in,
			     l->kv[3] + r->in, l->xe };
	const char *s = r->text;
	const size_t n = wb_strlen(s);
	size_t at = 0;
	unsigned k = 0, parts = 1;

	for (size_t i = 0; i < n; i++)
		if (s[i] == '\t')
			parts++;
	while (at <= n && k < 4u) {
		const size_t pn = uv_part(s, n, at);
		/* a value alone on its row runs to the right edge */
		const int right = k == 3u || (k == 1u && parts <= 2u) ? col[4] : col[k + 1u] - KV_GAP;
		const struct ui_rect was = uv_clip_in(g, col[k], cy - h / 2, right - col[k], h);

		(void)uv_text_fit(g, col[k], cy,
			       kv_face(l, k), s + at, pn, right - col[k], k % 2u == 0u ? p->dim : p->text);
		g->clip = was;
		at += pn + 1u;
		k++;
	}
}

/* A row's text in the lines layout() gave it. */
static void text_row(struct ui_gfx *g, const struct uv_list *l, enum ui_face f, int x, int y,
		     const char *s, size_t n, uint16_t c)
{
	size_t cut[4];
	unsigned k;

	k = wrap(g, f, s, n, l->xe - x, cut, 3);
	for (unsigned i = 0; i < k; i++)
		(void)uv_text_fit(g, x, y + l->m.text * (int)i + l->m.text / 2, f, s + cut[i],
				  line_len(s, cut, i), l->xe - x, c);
}

static void content(struct ui_gfx *g, const struct ui_palette *p, const struct uv_list *l,
		    const struct ui_row *r, int y, int h)
{
	const int cy = y + h / 2, first = y + l->m.text / 2;
	enum ui_face f;
	const char *s;
	size_t n;
	int x;
	uint16_t c = p->text;

	if (prose(l, r, &f, &x, &s, &n)) {
		if (r->style == S15_ST_DIM) {
			c = p->dim;
		} else if (r->style == S15_ST_OK) {
			c = p->ok;
			ui_icon(g, UI_ICON_CHECK, l->x_text + r->in, first - 6, c);
		} else if (r->style == S15_ST_WARN || r->style == S15_ST_ERROR) {
			c = r->style == S15_ST_WARN ? p->acc : p->danger;
			ui_icon(g, UI_ICON_WARNING, l->x_text + r->in, first - 6, c);
		}
		text_row(g, l, f, x, y, s, n, c);
		return;
	}
	if (r->style == S15_ST_KV) {
		kv(g, p, l, r, cy, h);
	} else if (r->style == S15_ST_PICK_OFF) {
		const size_t l0 = uv_part(s, n, 0);

		(void)uv_text_at(g, l->x_label, cy, UI_FACE_BODY, s, l0, p->dim);
		if (l0 < n)
			(void)uv_text_right(g, l->xr, cy, UI_FACE_SMALL, s + l0 + 1u, n - l0 - 1u,
					    p->dim);
	} else {
		step(g, p, l, r, cy, h);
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

/* An item row's top with the heading over it. */
static int item_top(const struct ui_view *v, const struct uv_list *l, const int top[], unsigned r)
{
	return top[r] - (v->row[r].section != NULL ? l->m.sec : 0);
}

/* Where the scroll goes: the selection whole in view; content alone shows
 * its newest rows on the screens that add them as they go. */
static int scroll_target(struct ui_view *v, const struct uv_list *l, const int top[],
			 const int h[], int total, int view)
{
	const bool grows = v->menu->screen == S15_SCR_UPGRADE || v->menu->screen == S15_SCR_FACTORY;
	int target = v->scroll_to > 0 ? v->scroll_to : 0;

	if (v->scroll_free && !v->no_keys) {
		/* a knob scrolled over rows that are no item */
		target = v->scroll_req;
	} else if (v->nitems != 0u && !v->no_keys && !l->still) {
		const unsigned r = v->item[v->sel];
		const int it = item_top(v, l, top, r);
		/* the first item brings what is before it into view as well, the
		 * last what follows it, when that fits with it */
		const int a = v->sel == 0u && top[r] + h[r] <= view ? 0 : it;
		const int b = v->sel + 1u == v->nitems && total - it <= view ? total :
									       top[r] + h[r];

		if (v->lift != 0u && v->lift <= v->nrows)
			target = item_top(v, l, top, v->lift - 1u);
		if (v->at_top && b > view) {
			/* a new screen's facts first, its items below them */
			v->scroll_free = true;
			v->scroll_req = 0;
			target = 0;
		} else if (a < target) {
			target = a;
		}
		if (!v->scroll_free && b > target + view) {
			target = b - view;
			/* a whole row at the top */
			for (unsigned i = 0; i < v->nrows; i++) {
				const int t = item_top(v, l, top, i);

				if (t >= target) {
					if (t <= a)
						target = t;
					break;
				}
			}
		}
	} else if (grows ? !l->still || !uv_select_shown(v) : v->no_keys) {
		target = total - view;
	}
	v->at_top = false;
	v->lift = 0;
	if (target > total - view)
		target = total - view;
	return target < 0 ? 0 : target;
}

/* The rows from top[], base the list's top on the screen; sel: the row
 * selected, or v->nrows for none. */
static void draw_rows(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		      const struct uv_list *l, const int top[], const int h[], int base, unsigned sel)
{
	for (unsigned i = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];
		const int y = base + top[i];

		if (y > l->y1 || y + h[i] < l->y0 - l->m.sec)
			continue;
		if (r->section != NULL)
			uv_heading(g, p, r->section, y - l->m.sec, l->m.sec);
		if (r->kind == UI_ROW_ITEM)
			l->item(v, g, p, l, r, y, i == sel);
		else if (r->kind == UI_ROW_TEXT)
			content(g, p, l, r, y, h[i]);
	}
}

/* The highlight, then each row; a thin bar at the right when they do not
 * fit. */
void uv_rows(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
	     const struct uv_list *list)
{
	struct uv_list own = *list;
	const struct uv_list *const l = &own;
	const int view = l->y1 - l->y0, y0 = l->y0;
	const unsigned n = v->nrows;
	const bool picks = v->nitems != 0u && !v->no_keys && !l->still;
	const unsigned sel = picks ? v->item[v->sel] : n;
	int top[UI_VIEW_ROWS] = { 0 }, h[UI_VIEW_ROWS] = { 0 };
	int total, target, scroll, base, y1 = l->y1;
	struct ui_rect was;

	uv_fit_kv(v, g, &own);
	total = (l->layout != NULL ? l->layout : layout)(v, g, l, top, h);
	v->lay_ok = true;
	v->lay_page = v->page;
	v->lay_n = n;
	v->lay_total = total;
	v->lay_view = view;
	v->lay_step = l->m.text;
	for (unsigned i = 0; i < n; i++) {
		v->lay_top[i] = (int16_t)top[i];
		v->lay_h[i] = (int16_t)h[i];
	}
	target = scroll_target(v, l, top, h, total, view);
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

	was = uv_clip_in(g, l->x, y0, l->w, y1 - y0);
	if (picks && !l->solid && !l->unlit) {
		const int hy = base + highlight_y(v, top, ui_tween_at(&v->t_sel, v->now));

		ui_box(g, l->x + 8, hy + 1, l->w - 16, l->m.row - 2, 2, p->panel);
		ui_box(g, l->x + 8, hy + 5, 3, l->m.row - 10, 1, p->acc);
	}
	draw_rows(v, g, p, l, top, h, base, l->solid ? n : sel);
	if (picks && l->solid && !l->unlit) {
		/* the bar, and what is under it again in its ink */
		const int hy = base + highlight_y(v, top, ui_tween_at(&v->t_sel, v->now));
		const struct ui_palette on = uv_on_bar(p, p->acc, p->ink);

		(void)uv_clip_in(g, l->x, hy, l->w, l->m.row);
		ui_fill(g, l->x, hy, l->w, l->m.row, p->acc);
		draw_rows(v, g, &on, l, top, h, base, sel);
	}
	g->clip = was;
	if (total > view && view > 0) {
		const int bh = view * view / total, room = view - 4;

		ui_fill(g, l->bar, y0 + 2, 2, room, p->line);
		ui_fill(g, l->bar, y0 + 2 + (room - bh) * scroll / (total - view), 2, bh, p->dim);
	}
}

/* Tabs' list, over the whole width. */
static void list_of(const struct uv_metrics *mt, struct uv_list *l)
{
	static const struct uv_list tabs = {
		.x = 0, .w = 480,
		.x_text = X_TEXT, .x_icon = X_ICON, .x_label = X_LABEL, .x_status = X_STATUS,
		.xr = XR, .xe = XR + 10,
		.kv = { X_TEXT, X_TEXT + 112, X_TEXT + 256, X_TEXT + 344 },
		.bar = 475, .head = UI_FACE_BODY_BOLD, .item = item,
	};

	*l = tabs;
	l->m = *mt;
}

void uv_tab_bar(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const int x = ui_tween_at(&v->t_tab, v->now);
	const int cy = BAR_Y + (g->height - BAR_Y) / 2 + 1;

	ui_fill(g, 0, BAR_Y, g->width, g->height - BAR_Y, p->panel);
	for (int i = 0; i < UI_TAB_COUNT; i++) {
		/* a name wider than its cell is cut at the cell's edges */
		const struct ui_rect was = uv_clip_in(g, 120 * i + 2, BAR_Y, 116, g->height - BAR_Y);

		uv_text_center(g, 120 * i, 120 * i + 120, cy, UI_FACE_SMALL_BOLD,
			    ui_tab_names[i], wb_strlen(ui_tab_names[i]),
			    i == (int)v->tab ? p->acc : p->dim);
		g->clip = was;
	}
	ui_fill(g, x + 28, BAR_Y, 64, 3, p->acc);
}

/* M1 to M4's cells; run: the cells whose hold runs, a bit each, filled to
 * fill of 100; lit: those whose key is down. */
static void soft_bar(struct ui_gfx *g, const struct ui_palette *p, const struct ui_soft k[4],
		     unsigned run, unsigned fill, unsigned lit)
{
	const int cy = BAR_Y + (g->height - BAR_Y) / 2 + 1;

	ui_fill(g, 0, BAR_Y, g->width, g->height - BAR_Y, p->panel);
	for (int i = 0; i < 4; i++) {
		const int x = 120 * i;
		const bool hold = k[i].kind == UI_SOFT_HOLD;
		const bool running = hold && fill > 0u && (run >> i & 1u) != 0u;
		const char *s = running ? "Keep holding" : k[i].label;
		uint16_t c = hold ? p->danger : (lit >> i & 1u) != 0u ? p->acc : p->text;

		if (i != 0)
			ui_fill(g, x, BAR_Y + 5, 1, g->height - BAR_Y - 10, p->line);
		if (k[i].kind == UI_SOFT_NONE)
			continue;
		{
			/* a label wider than its cell is cut at the cell's edges */
			const struct ui_rect was = uv_clip_in(g, x + 2, BAR_Y, 116, g->height - BAR_Y);

			uv_text_center(g, x, x + 120, cy, UI_FACE_SMALL_BOLD, s, wb_strlen(s), c);
			g->clip = was;
		}
		if (running) {
			/* the filled part, its text over it in the ink that reads */
			const int w = 119 * (int)fill / 100;
			const struct ui_rect was = uv_clip_in(g, x + 1, BAR_Y, w, g->height - BAR_Y);

			ui_fill(g, x + 1, BAR_Y, w, g->height - BAR_Y, p->danger);
			uv_text_center(g, x, x + 120, cy, UI_FACE_SMALL_BOLD, s, wb_strlen(s),
				    uv_ink_on(p->danger));
			g->clip = was;
		}
	}
}

static void view_soft_bar(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
			  const struct ui_soft k[4])
{
	unsigned run = 0, lit = 0;

	if (v->sheet != 0u)
		run = 0xFu;	/* the sheet's hold cell fills whichever key holds it */
	else if (v->held_key != WB_KEY_NONE && v->held_m < 4u)
		run = 1u << v->held_m;
	for (unsigned i = 0; i < 4u; i++)
		lit |= v->pressed[i] ? 1u << i : 0u;
	soft_bar(g, p, k, run, ui_view_hold_fill(v), lit);
}

#define SHEET_H 128
#define SHEET_Y (BAR_Y - 6 - SHEET_H)

/* A sheet, e of FULL up: the question, what it does, the hold's bar filled
 * to fill of 100, and foot under it. */
static void sheet(struct ui_gfx *g, const struct ui_palette *p, const struct uv_metrics *mt, int e,
		  int x, int w, const char *title, const char *help, unsigned fill,
		  const char *foot)
{
	const int y = BAR_Y + (SHEET_Y - BAR_Y) * e / FULL;
	size_t cut[4];
	const unsigned k = wrap(g, UI_FACE_SMALL, help, wb_strlen(help), w - 70, cut, 2);
	const struct ui_rect was = uv_clip_in(g, 0, 0, g->width, BAR_Y);

	ui_box(g, x, y, w, SHEET_H, 2, p->bg);
	ui_frame(g, x, y, w, SHEET_H, 2, 2, p->danger);
	ui_icon(g, UI_ICON_WARNING, x + 20, y + 18, p->danger);
	(void)uv_text_fit(g, x + 42, y + 24, UI_FACE_TITLE, title, wb_strlen(title), w - 46, p->text);
	for (unsigned i = 0; i < k; i++)
		(void)uv_text_at(g, x + 42, y + 47 + (int)i * mt->line, UI_FACE_SMALL,
			      help + cut[i], line_len(help, cut, i), p->dim);
	ui_box(g, x + 20, y + 86, w - 40, 10, 2, p->faint);
	if (fill != 0u)
		ui_box(g, x + 20, y + 86, (w - 40) * (int)fill / 100, 10, 2, p->danger);
	uv_text_center(g, x, x + w, y + 110, UI_FACE_SMALL_BOLD, foot, wb_strlen(foot), p->dim);
	g->clip = was;
}

void uv_sheet(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
	      const struct uv_metrics *mt, int e, int x, int w)
{
	const unsigned fill = v->sheet != 0u ? ui_view_hold_fill(v) : 0u;

	sheet(g, p, mt, e, x, w, v->sheet_title, v->sheet_help, fill,
	      w <= 400 ? "Release to cancel" :
	      fill > 0u ? "Keep holding. Release to cancel." :
			  "Keep holding to confirm.");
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
		a = v->style == &uv_knob ? 0 : a < BAR_Y ? a : BAR_Y;
		b = g->height;
	}
	if (v->sheet != 0u && v->style == &uv_pages)
		return false;	/* the hold fills its row and the bar's place */
	if (v->sheet != 0u) {
		/* the hold's fill, on the sheet and in M4's cell */
		a = a < SHEET_Y ? a : SHEET_Y;
		b = g->height;
	}
	*y0 = a;
	*y1 = b;
	return a < b;
}

/* The soft keys under a hold's sheet. */
static void sheet_bar(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	struct ui_soft k[4];

	wb_fill((uint8_t *)k, 0, sizeof k);
	k[0].kind = UI_SOFT_CANCEL;
	wb_copy((uint8_t *)k[0].label, (const uint8_t *)"Cancel", 7);
	k[3].kind = UI_SOFT_HOLD;
	wb_copy((uint8_t *)k[3].label, (const uint8_t *)"Keep holding", 13);
	soft_bar(g, p, k, 0xFu, ui_view_hold_fill(v), 0u);
}

/* A dropped picture as the front will draw it, its size and the soft keys
 * over its foot (S-02.112). A hold keeps the picture in view: it runs on
 * the soft key alone, without the sheet. */
static void logo_view(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const struct s15_menu *m = v->menu;
	size_t n;
	const char *s = s15_console_row(&m->con, 0, &n);

	s15_logo_pixels(m->pic.px, g->ops->base);
	if (v->sheet != 0u || m->armed != S15_ARM_NONE)
		sheet_bar(v, g, p);
	else
		view_soft_bar(v, g, p, v->soft);
	ui_fill(g, 121, BAR_Y, 239, g->height - BAR_Y, p->panel);
	uv_text_center(g, 120, 360, BAR_Y + (g->height - BAR_Y) / 2 + 1, UI_FACE_SMALL, s, n, p->dim);
}

/* The key test (S-15.062): the grid in the scheme's colors, or the plain
 * frame at its end (S-15.065). */
static void keytest_view(struct ui_view *v, struct uv_frame *f, const struct s15_geometry *g15)
{
	static const char what[] = "Press each key and knob.", out[] = "Shift + 8: back to System";
	const int y0 = f->f.option_on ? f->m.notice : 0;
	const int cy = y0 + f->m.sec + f->m.text / 2;
	struct s15_geometry g = *g15;
	struct s15_gray_draw gd;
	struct s15_rect at;

	if (!v->menu->keytest) {
		v->menu->black_once = false;
		v->menu->changes++;
		return;
	}
	if (y0 != 0)
		uv_notice(&f->g, &f->p, &f->m, 8, 464);
	uv_heading(&f->g, &f->p, f->f.title, y0, f->m.sec);
	(void)uv_text_at(&f->g, X_TEXT, cy, UI_FACE_BODY, what, sizeof what - 1u, f->p.text);
	(void)uv_text_right(&f->g, XR, cy, UI_FACE_SMALL, out, sizeof out - 1u, f->p.dim);
	g.edge = X_TEXT - 6;
	g.pitch = 0;
	g.top = (uint16_t)(y0 + f->m.sec + f->m.text + 4);
	g.status_y = g.height;
	f->f.pal = v->scheme > UI_SCHEME_MONO ? ui_palette(v->scheme) : NULL;	/* S-15.224 */
	s15_keytest_grid(&v->menu->kt, &g, s15_frame_ops(&gd, f->g.ops->base, &f->f));
	if (s15_keytest_display(&g, &at)) {
		const int half = at.h / 2;
		struct s15_buf says[2];

		s15_keytest_says(&v->menu->kt, says);
		uv_text_center(&f->g, at.x, at.x + at.w, at.y + half - half / 2 + 2, UI_FACE_BODY,
			       says[0].s, says[0].n, f->p.text);
		uv_text_center(&f->g, at.x, at.x + at.w, at.y + half + half / 2 - 2, UI_FACE_SMALL,
			       says[1].s, says[1].n, f->p.dim);
	}
}

void ui_view_render(struct ui_view *v, const struct ui_draw_ops *ops,
		    const struct s15_geometry *g15)
{
	struct uv_frame f;
	struct uv_list l;
	int y0, y1;
	bool own;

	ui_view_sync(v);
	/* the menu keeps the keys, the look is the view's */
	own = (v->menu->keytest || v->menu->black_once) && v->menu->nav != UI_NAV_BUTTONS &&
	      v->style != &uv_pages;
	if (v->passthrough && !own) {
		s15_menu_render(v->menu, g15, ops->base);
		ui_view_repaint(v);
		return;
	}
	s15_menu_frame(v->menu, &f.f);
	f.full = *ui_palette(v->scheme);
	if (f.f.gray)
		pal_map(&f.full, gray_of, 0);
	f.e = ui_tween_at(&v->t_sheet, v->now);
	f.p = f.full;
	if (f.e > 0 && v->style != &uv_pages)
		pal_map(&f.p, darker, (unsigned)(150 * f.e / FULL));
	ui_gfx_init(&f.g, ops, g15->width, g15->height);
	ui_gfx_set_size(&f.g, v->style == &uv_pages ? UI_SIZE_CONSOLE :
						      (enum ui_text_size)v->menu->text_size); /* S-15.220 */
	metrics_of(&f.g, v->menu->compact, &f.m);	/* S-15.221 */
	if (!own && band(v, &f.g, &y0, &y1))
		ui_clip(&f.g, 0, y0, f.g.width, y1 - y0);
	ui_fill(&f.g, 0, 0, f.g.width, f.g.height, f.p.bg);
	if (own) {
		keytest_view(v, &f, g15);
		ui_view_repaint(v);
		return;
	}
	if (v->style != NULL) {
		v->style->draw(v, &f);
		ui_view_drawn(v);
		return;
	}
	if (v->page == S15_SCR_LOGO_VIEW && v->menu->pic.px != NULL) {
		logo_view(v, &f.g, &f.full);
		ui_view_drawn(v);
		return;
	}
	list_of(&f.m, &l);
	l.y0 = rows_top(v, &f.m, &f.f);
	l.y1 = rows_bottom(v, &f.g);
	uv_rows(v, &f.g, &f.p, &l);
	if (!v->top)
		uv_heading(&f.g, &f.p, v->pick == UI_PICK_SCHEME ? "Color scheme" :
				       v->pick == UI_PICK_NAV ? "Navigation" :
				       f.f.title != NULL ? f.f.title : "",
			   f.f.option_on ? f.m.notice : 0, f.m.sec);
	if (f.f.option_on)
		uv_notice(&f.g, &f.p, &f.m, 8, 464);
	if (f.e > 0) {
		sheet_bar(v, &f.g, &f.full);
		uv_sheet(v, &f.g, &f.full, &f.m, f.e, 20, 440);
	} else if (v->top) {
		uv_tab_bar(v, &f.g, &f.full);
	} else if (has_bar(v)) {
		view_soft_bar(v, &f.g, &f.full, v->soft);
	}
	ui_view_drawn(v);
}

/* A console line as the view's content row; an item as an empty one. */
static void form_row(const struct s15_console *con, unsigned i, struct ui_row *r)
{
	size_t n;
	const char *s = s15_console_row(con, i, &n);

	wb_fill((uint8_t *)r, 0, sizeof *r);
	r->style = (uint8_t)s15_console_row_style(con, i);
	r->kind = n == 0u || r->style == S15_ST_ITEM ? UI_ROW_GAP : UI_ROW_TEXT;
	uv_copy(r->text, sizeof r->text, s, n);
}

void ui_form_render(const struct ui_form *f, const struct ui_draw_ops *ops,
		    const struct s15_geometry *g15)
{
	struct ui_gfx g;
	struct ui_palette full = *ui_palette((enum ui_scheme)f->scheme), p;
	struct uv_metrics m;
	struct uv_list l;
	struct ui_row r;
	struct ui_rect was;
	int y, total = 0;

	if (s15_scheme_gray(f->scheme))
		pal_map(&full, gray_of, 0);
	p = full;
	if (f->ask != NULL)
		pal_map(&p, darker, 150);
	ui_gfx_init(&g, ops, g15->width, g15->height);
	ui_gfx_set_size(&g, UI_SIZE_LARGE);
	metrics_of(&g, true, &m);
	list_of(&m, &l);
	l.y0 = m.sec;
	l.y1 = f->soft != NULL ? BAR_Y - 2 : g.height - 4;
	ui_fill(&g, 0, 0, g.width, g.height, p.bg);
	if (f->hint != NULL) {
		l.y1 -= m.line;
		if (f->ask == NULL)	/* the sheet says it */
			(void)uv_text_at(&g, X_TEXT, l.y1 + m.line / 2, UI_FACE_SMALL, f->hint,
					 wb_strlen(f->hint), p.dim);
	}
	for (unsigned i = 0; i < f->con->count; i++) {
		form_row(f->con, i, &r);
		total += r.style == S15_ST_ITEM ? 0 : row_h(&g, &l, &r);
	}
	y = total > l.y1 - l.y0 ? l.y1 - total : l.y0;
	was = uv_clip_in(&g, 0, l.y0, g.width, l.y1 - l.y0);
	for (unsigned i = 0; i < f->con->count; i++) {
		int h;

		form_row(f->con, i, &r);
		h = r.style == S15_ST_ITEM ? 0 : row_h(&g, &l, &r);
		if (r.kind == UI_ROW_TEXT)
			content(&g, &p, &l, &r, y, h);
		y += h;
	}
	g.clip = was;
	uv_heading(&g, &p, f->title, 0, m.sec);
	if (f->note != NULL) {
		const size_t n = wb_strlen(f->note);
		const int w = ui_text_width(&g, UI_FACE_SMALL, f->note, n);

		ui_fill(&g, XR - w - 8, 0, w + 8, m.sec, p.bg);
		(void)uv_text_right(&g, XR, m.sec / 2 + 2, UI_FACE_SMALL, f->note, n, p.dim);
	}
	if (f->soft != NULL)
		soft_bar(&g, &full, f->soft, f->ask != NULL ? 1u << f->held : 0u, f->fill, 0);
	if (f->ask != NULL)
		sheet(&g, &full, &m, FULL, 20, 440, f->ask, f->help, f->fill,
		      "Keep holding to confirm.");
}
