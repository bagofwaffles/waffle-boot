/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The One knob style of the boot menu's view (S-15.226): the four sections
 * down the left, the list beside them, and one solid bar that every knob
 * turns and clicks. The bar is in the list or, by the list's back row, on
 * the sections.
 */
#include "view_priv.h"

#include "waffle/ui/lines.h"
#include "waffle/util/bytes.h"

#define RAIL_W 110
#define RAIL_TOP 6
#define RAIL_H 32
#define RAIL_PITCH 36
#define X_TEXT 128
#define X_DIGITS 150		/* a label's x beside its row's digit */
#define XR 464
#define XE 474

/* ---- the model ---- */

/* A row of two keys and values becomes two: the right one of each goes
 * after the last left one. */
static void split_kv(struct ui_view *v)
{
	unsigned first = 0, n;

	while (first < v->nrows && v->row[first].style != S15_ST_KV)
		first++;
	for (n = first; n < v->nrows && v->row[n].style == S15_ST_KV; n++)
		;
	for (unsigned i = first, at = n; i < n; i++) {
		const size_t len = wb_strlen(v->row[i].text);
		size_t k = uv_part(v->row[i].text, len, 0);
		struct ui_row *r;

		k += k < len ? 1u + uv_part(v->row[i].text, len, k + 1u) : 0u;
		if (k >= len)
			continue;	/* one of each */
		r = uv_new_row(v, UI_ROW_TEXT, S15_ST_KV);
		if (r == NULL)
			return;
		for (unsigned j = v->nrows - 1u; j > at; j--)
			v->row[j] = v->row[j - 1u];
		r = &v->row[at++];
		*r = v->row[i];
		uv_copy(r->text, sizeof r->text, v->row[i].text + k + 1u, len - k - 1u);
		v->row[i].text[k] = '\0';
	}
}

static void knob_rows(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
		      unsigned *nact)
{
	uv_page_rows(v, page, holds, act, nact);
	if (!v->top)
		v->rail = false;
	if (v->no_keys)
		return;
	uv_no_sections(v);
	split_kv(v);
	uv_act_rows(v, page, holds, act, *nact);
	if (v->top || v->has_back)
		uv_back_row(v, false);
}

/* ---- the controls ---- */

static void set_rail(struct ui_view *v, bool on)
{
	v->rail = on;
	uv_touch(v);
}

static void knob_m_key(struct ui_view *v, unsigned i)
{
	set_rail(v, false);
	uv_go_tab(v, i);
}

static void knob_click(struct ui_view *v, unsigned i)
{
	if (v->rail) {
		set_rail(v, false);
		uv_set_sel(v, uv_first_item(v));
		return;
	}
	uv_choose(v, UV_HELD_CLICK + i);
}

static void knob_turn(struct ui_view *v, unsigned knob, int steps)
{
	(void)knob;
	if (v->pick != UI_PICK_NONE) {
		uv_pick_turn(v, steps);
	} else if (v->rail) {
		const int t = (int)v->tab + steps;

		uv_tab_to(v, t < 0 ? UI_TAB_BOOT : t >= (int)UI_TAB_COUNT ? UI_TAB_SYSTEM :
									   (enum ui_tab)t);
	} else {
		uv_move(v, steps);
	}
}

static void knob_back(struct ui_view *v)
{
	if (v->pick != UI_PICK_NONE)
		uv_end_pick(v);
	else if (v->top)
		set_rail(v, true);
	else
		uv_press(v, 8);
}

/* ---- the frame ---- */

static void rail(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		 const struct s15_frame *f)
{
	const int y = RAIL_TOP + ui_tween_at(&v->t_tab, v->now) * RAIL_PITCH / 120;
	const bool below = !v->top && !v->no_keys && v->has_back;
	struct s15_buf slot;

	ui_fill(g, 0, 0, RAIL_W, g->height, p->panel);
	ui_fill(g, 0, y, RAIL_W, RAIL_H, v->rail ? p->acc : p->bg);
	if (!v->rail)
		ui_fill(g, 0, y, 4, RAIL_H, p->acc);
	for (int i = 0; i < UI_TAB_COUNT; i++) {
		const int cy = RAIL_TOP + i * RAIL_PITCH + RAIL_H / 2;
		const bool on = i == (int)v->tab;

		if (on && below)
			ui_icon(g, UI_ICON_BACK, 9, cy - 6, p->acc);
		(void)uv_text_at(g, on && below ? 24 : 16, cy, UI_FACE_BODY_BOLD, ui_tab_names[i],
				 wb_strlen(ui_tab_names[i]),
				 !on ? p->dim : v->rail ? p->ink : p->acc);
	}
	if (f->slot == S15_SLOT_UNKNOWN)
		return;
	s15_buf_init(&slot);
	s15_buf_str(&slot, "Slot ");
	s15_buf_dec(&slot, s15_slot_number(f->slot));
	(void)uv_text_at(g, 16, g->height - 16, UI_FACE_SMALL, slot.s, slot.n, p->dim);
}

static void knob_item(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		      const struct uv_list *l, const struct ui_row *r, int y, bool sel)
{
	const int cy = y + l->m.row / 2;
	const size_t ln = uv_part(r->text, wb_strlen(r->text), 0);
	const int left = uv_value_text(g, p, r, l->xr, cy, true);

	(void)sel;
	if (v->digits && r->key != 0u) {
		const char d = (char)('0' + r->key);

		(void)uv_text_at(g, X_TEXT, cy, UI_FACE_SMALL_BOLD, &d, 1, p->dim);
	}
	(void)uv_text_fit(g, l->x_label, cy, UI_FACE_BODY_BOLD, r->text, ln,
			  left - 10 - l->x_label, p->text);
}

static void knob_draw(struct ui_view *v, struct uv_frame *f)
{
	struct ui_gfx *g = &f->g;
	const int y0 = f->f.option_on ? f->m.notice : 0;
	/* the facts of a file or of the unit say what they are */
	const bool named = !v->top && v->page != S15_SCR_INFO && v->page != S15_SCR_OS_FILE;
	const int head = named ? f->m.sec + 4 : 4;
	struct ui_palette p = f->p;
	struct uv_list l = {
		.m = f->m, .x = RAIL_W, .w = g->width - RAIL_W,
		.y0 = y0 + head, .y1 = g->height - 2,
		.x_text = X_TEXT, .x_icon = X_TEXT, .x_label = v->digits ? X_DIGITS : X_TEXT,
		.x_status = 276, .xr = XR, .xe = XE,
		.kv = { X_TEXT, X_TEXT + 128, XE, XE },
		.bar = 475, .head = UI_FACE_BODY_BOLD, .wrap = true, .solid = true,
		.unlit = v->rail, .item = knob_item,
	};

	l.m.row += 2;
	if (v->rail)
		uv_fade(&p, f->p.bg, 128u);
	if (named) {
		char up[24];
		const char *s = uv_name(v);
		size_t n = 0;

		for (; n < sizeof up && s[n] != '\0'; n++)
			up[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 'a' + 'A') : s[n];
		(void)uv_text_at(g, X_TEXT, y0 + head / 2 + 1, UI_FACE_SMALL_BOLD, up, n, p.dim);
	}
	uv_rows(v, g, &p, &l);
	rail(v, g, &f->p, &f->f);
	if (f->f.option_on)
		uv_notice(g, &f->p, &f->m, RAIL_W + 8, g->width - RAIL_W - 16);
	if (f->e > 0)
		uv_sheet(v, g, &f->full, &f->m, f->e, RAIL_W + 8, 354);
}

const struct uv_style uv_knob = {
	.bar = false,
	.digits = true,
	.rows = knob_rows,
	.m_key = knob_m_key,
	.click = knob_click,
	.turn = knob_turn,
	.key = NULL,
	.back = knob_back,
	.draw = knob_draw,
};
