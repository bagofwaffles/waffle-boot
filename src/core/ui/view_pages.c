/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The Pages style of the boot menu's view (S-15.225): four pages on M1 to
 * M4 and numbered rows the number keys act on, in the console look's faces.
 * No row is selected; a knob only scrolls what does not fit. A hold fills
 * its own row.
 */
#include "view_priv.h"

#include "waffle/ui/lines.h"
#include "waffle/util/bytes.h"

#define X_BADGE 12
#define X_LABEL 40
#define X_FLOW 14		/* text among the rows */
#define XR 466
#define BADGE 18
#define TOP 3
#define ROW 24			/* a key's place: eight fit */
#define ROW_MIN 21
#define TEXT 20
#define TEXT_MIN 17
#define SLOTS 8u

/* The files the Boot page shows by themselves, on keys 4 on; one more has
 * key 7, and past that key 7 is all of them. */
#define FILES 3u
#define KEY_FILE 4u
#define KEY_MORE 7u
_Static_assert(KEY_FILE + FILES == KEY_MORE, "the last key is the file's after these");

/* ---- the model ---- */

/* The Boot page's own numbers: the one page where a row's key is not the
 * menu's digit for it. */
static void boot_keys(struct ui_view *v)
{
	const struct s15_os_files *l = &v->menu->osf;
	const bool all = v->osf_known && v->menu->osf_read && (l->n > FILES + 1u || l->more != 0u);
	unsigned w = 0;

	for (unsigned i = 0; i < v->nrows; i++) {
		struct ui_row *r = &v->row[i];

		if (r->kind == UI_ROW_ITEM) {
			if (r->digit >= UI_VIEW_FILE + FILES && all)
				continue;
			r->key = (uint8_t)(r->digit >= UI_VIEW_FILE ?
						   KEY_FILE + r->digit - UI_VIEW_FILE :
					   r->digit == 7u ? 1u : r->digit == 4u ? 2u : 3u);
		} else if (all && r->section != NULL) {
			continue;
		} else if (all && r->style == S15_ST_DIM && w != 0u &&
			   v->row[w - 1u].digit >= UI_VIEW_FILE) {
			continue;	/* how many of them: the row below opens them */
		}
		v->row[w++] = *r;
	}
	v->nrows = w;
	if (all) {
		struct ui_row *r = uv_new_row(v, UI_ROW_ITEM, S15_ST_ITEM);

		if (r == NULL)
			return;
		r->digit = 6;
		r->key = KEY_MORE;
		r->value = UI_VAL_NEXT;
		uv_copy(r->text, sizeof r->text, "All OS files", 12);
	}
}

static void pages_rows(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
		       unsigned *nact)
{
	uv_page_rows(v, page, holds, act, nact);
	if (v->no_keys)
		return;
	if (page == S15_SCR_MAIN)
		boot_keys(v);
	if (v->pick != UI_PICK_NONE)
		for (unsigned i = 0; i < v->nrows; i++)
			v->row[i].key = v->row[i].digit;
	uv_no_sections(v);
	uv_act_rows(v, page, holds, act, *nact);
	if (!v->top && v->has_back)
		uv_back_row(v, true);
}

/* ---- the keys ---- */

/* Whether digit d's key is the view's on the page shown: on the Boot and
 * Install pages and the picker it is the row's it stands by, and Display's 1
 * opens the picker; everywhere else it is the menu's digit. */
static bool own_key(const struct ui_view *v, unsigned d)
{
	return v->pick != UI_PICK_NONE || v->page == S15_SCR_MAIN || v->page == UV_PAGE_INSTALL ||
	       (v->page == S15_SCR_DISPLAY && d == 1u);
}

/* S-15.225 */
static bool pages_key(struct ui_view *v, unsigned key)
{
	const unsigned d = key < S15_NKEYS ? s15_digit(v->dev, key) : 0u;

	/* a key the menu has down already is no new event */
	if (d == 0u || !own_key(v, d) || v->no_keys || s15_menu_held(v->menu) ||
	    (((unsigned)v->menu->down[key / 8u] >> (key % 8u)) & 1u) != 0u)
		return false;
	for (unsigned i = 0; i < v->nitems; i++) {
		const struct ui_row *r = &v->row[v->item[i]];

		if (r->key != d)
			continue;
		if (v->pick != UI_PICK_NONE && d == 8u) {
			uv_end_pick(v);
			break;
		}
		uv_set_sel(v, i);
		uv_act(v, r, UV_BY_NUMBER);
		break;
	}
	return true;
}

static void pages_click(struct ui_view *v, unsigned i)
{
	(void)v;
	(void)i;
}

static void pages_turn(struct ui_view *v, unsigned knob, int steps)
{
	(void)knob;
	for (int i = 0; i < (steps < 0 ? -steps : steps); i++)
		(void)uv_scroll_step(v, steps > 0);
}

/* ---- the frame ---- */

/* The pages whose text may stand apart from their items. */
static bool apart(unsigned page)
{
	return page == S15_SCR_MAIN || page == S15_SCR_SETTINGS || page == S15_SCR_SYSTEM ||
	       page == S15_SCR_DISPLAY || page == S15_SCR_OS_FILE;
}

/*
 * Each row's place of eight, an item's its key's, and the text in the places
 * free after the last item, a blank one between when there is room, else in
 * the gaps from the top. False when the rows go one after another: text the
 * items belong to, or more than the places hold.
 */
static bool places(const struct ui_view *v, uint8_t at[UI_VIEW_ROWS])
{
	unsigned used = 0, last = 0, text = 0, after = 0, free = 0, k = 1;

	for (unsigned i = 0; i < v->nrows; i++) {
		const struct ui_row *r = &v->row[i];

		at[i] = 0;
		if (r->kind == UI_ROW_TEXT) {
			text++;
		} else if (r->kind == UI_ROW_ITEM) {
			if (r->key < 1u || r->key > SLOTS || (used & (1u << r->key)) != 0u)
				return false;
			used |= 1u << r->key;
			at[i] = (uint8_t)(r->key - 1u);
			if (r->key != SLOTS && r->key > last)
				last = r->key;
		}
	}
	if (text == 0u)
		return v->nitems != 0u;
	if (!apart(v->page))
		return false;
	for (unsigned i = 1; i <= SLOTS; i++)
		if ((used & (1u << i)) == 0u) {
			free++;
			after += i > last ? 1u : 0u;
		}
	if (text > free)
		return false;
	if (text <= after)
		k = last + (text < after ? 2u : 1u);
	for (unsigned i = 0; i < v->nrows; i++) {
		if (v->row[i].kind != UI_ROW_TEXT)
			continue;
		while ((used & (1u << k)) != 0u)
			k++;
		at[i] = (uint8_t)(k++ - 1u);
	}
	return true;
}

static int pages_layout(const struct ui_view *v, const struct ui_gfx *g, const struct uv_list *l,
			int top[], int h[])
{
	uint8_t at[UI_VIEW_ROWS] = { 0 };
	const bool set = places(v, at);
	int y = 0;

	for (unsigned i = 0; i < v->nrows; i++) {
		const unsigned kind = v->row[i].kind;

		h[i] = kind == UI_ROW_ITEM ? l->m.row : kind == UI_ROW_GAP ? l->m.gap :
						       uv_text_h(g, l, &v->row[i]);
		if (set) {
			if (kind == UI_ROW_GAP)
				h[i] = 0;
			top[i] = at[i] * l->m.row + (kind == UI_ROW_TEXT ? (l->m.row - h[i]) / 2 : 0);
		} else {
			top[i] = y;
			y += h[i];
		}
	}
	return set ? (int)SLOTS * l->m.row : y;
}

static void badge(struct ui_gfx *g, int y, unsigned d, uint16_t box, uint16_t ink)
{
	const char c = (char)('0' + d);

	ui_box(g, X_BADGE, y, BADGE, BADGE, 1, box);
	uv_text_center(g, X_BADGE, X_BADGE + BADGE, y + BADGE / 2, UI_FACE_BODY_BOLD, &c, 1, ink);
}

/* The hold under way, over its own row: filled from the left as it runs. */
static void held_row(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		     const struct uv_list *l, const struct ui_row *r, int y)
{
	static const char what[] = "Release to cancel";
	const int w = g->width * (int)ui_view_hold_fill(v) / 100;
	const int cy = y + l->m.row / 2, by = y + (l->m.row - BADGE) / 2;
	const uint16_t on = uv_ink_on(p->danger);
	struct s15_buf left;

	s15_buf_init(&left);
	s15_buf_dec(&left, uv_hold_left(v));
	s15_buf_str(&left, " s");
	for (unsigned k = 0; k < 2u; k++) {
		/* the row on the ground, then the filled part of it again */
		const uint16_t c = k == 0u ? p->danger : on;
		const struct ui_rect was = uv_clip_in(g, k == 0u ? w : 0, y,
						      k == 0u ? g->width - w : w, l->m.row);

		if (k != 0u)
			ui_fill(g, 0, y, w, l->m.row, p->danger);
		badge(g, by, r->key, c, k == 0u ? p->bg : p->danger);
		(void)uv_text_at(g, l->x_label, cy, UI_FACE_BODY, what, sizeof what - 1u, c);
		(void)uv_text_right(g, l->xr, cy, UI_FACE_BODY, left.s, left.n, c);
		g->clip = was;
	}
}

static void pages_item(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		       const struct uv_list *l, const struct ui_row *r, int y, bool sel)
{
	const int cy = y + l->m.row / 2;
	const size_t ln = uv_part(r->text, wb_strlen(r->text), 0);
	int left;

	(void)sel;
	if (v->sheet != 0u && v->sheet == r->digit) {
		held_row(v, g, p, l, r, y);
		return;
	}
	if (r->key != 0u)
		badge(g, y + (l->m.row - BADGE) / 2, r->key,
		      r->value == UI_VAL_HOLD ? p->danger : p->acc,
		      r->value == UI_VAL_HOLD ? uv_ink_on(p->danger) : p->ink);
	left = uv_value_text(g, p, r, l->xr, cy, false);
	(void)uv_text_fit(g, l->x_label, cy, UI_FACE_BODY, r->text, ln, left - 8 - l->x_label,
			  r->digit == 8u ? p->dim : p->text);
}

/* The pages, the one shown a solid block, which names the screen shown
 * below it, with an arrow while its M key goes back. */
static void tabs(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const int x = ui_tween_at(&v->t_tab, v->now), h = g->height - UV_BAR_Y;
	const int cy = UV_BAR_Y + h / 2 + 1, cell = 120 * (int)v->tab;
	const char *name = v->top ? ui_tab_names[v->tab] : uv_name(v);
	const int in = v->has_back && !v->top ? 14 : 0;
	struct ui_rect was;

	ui_fill(g, 0, UV_BAR_Y, g->width, h, p->panel);
	for (int i = 0; i < UI_TAB_COUNT; i++)
		uv_text_center(g, 120 * i, 120 * i + 120, cy, UI_FACE_SMALL_BOLD, ui_tab_names[i],
			       wb_strlen(ui_tab_names[i]), p->dim);
	was = uv_clip_in(g, x, UV_BAR_Y, 120, h);
	ui_fill(g, x, UV_BAR_Y, 120, h, p->acc);
	uv_text_center(g, cell + in, cell + 120, cy, UI_FACE_SMALL_BOLD, name, wb_strlen(name),
		       p->ink);
	if (in != 0)
		ui_icon(g, UI_ICON_BACK, cell + 5, UV_BAR_Y + (h - UI_ICON_SIZE) / 2, p->ink);
	g->clip = was;
}

static void pages_draw(struct ui_view *v, struct uv_frame *f)
{
	struct ui_gfx *g = &f->g;
	const struct ui_palette *p = &f->full;
	const int y0 = TOP + (f->f.option_on ? f->m.notice : 0);
	uint8_t at[UI_VIEW_ROWS] = { 0 };
	const bool set = places(v, at);
	struct uv_list l = {
		.m = f->m, .x = 0, .w = g->width, .y0 = y0, .y1 = UV_BAR_Y - 2,
		.x_text = set ? X_LABEL : X_FLOW, .x_icon = X_BADGE, .x_label = X_LABEL,
		.x_status = 200, .xr = XR, .xe = 474,
		.kv = { X_FLOW, 126, 282, 378 },
		.bar = 475, .head = UI_FACE_TITLE, .wrap = true, .still = true, .item = pages_item, .layout = pages_layout,
	};
	int top[UI_VIEW_ROWS], h[UI_VIEW_ROWS];

	l.m.row = ROW;
	l.m.text = TEXT;
	/* closer together where that lets every row show */
	for (int k = 0; k <= ROW - ROW_MIN; k++) {
		l.m.row = ROW - k;
		l.m.text = TEXT - k;
		if (pages_layout(v, g, &l, top, h) <= l.y1 - l.y0)
			break;
	}
	uv_rows(v, g, p, &l);
	if (f->f.option_on)
		uv_notice(g, p, &f->m, 8, 464);
	if (v->sheet != 0u) {
		/* what the hold does, in the pages' place */
		const int h0 = g->height - UV_BAR_Y;

		ui_fill(g, 0, UV_BAR_Y, g->width, h0, p->danger);
		(void)uv_text_fit(g, X_FLOW, UV_BAR_Y + h0 / 2 + 1, UI_FACE_BODY, v->sheet_help,
				  wb_strlen(v->sheet_help), g->width - 2 * X_FLOW,
				  uv_ink_on(p->danger));
	} else {
		tabs(v, g, p);
	}
}

const struct uv_style uv_pages = {
	.bar = true,
	.digits = false,
	.rows = pages_rows,
	.m_key = uv_go_tab,
	.click = pages_click,
	.turn = pages_turn,
	.key = pages_key,
	.back = NULL,
	.draw = pages_draw,
};
