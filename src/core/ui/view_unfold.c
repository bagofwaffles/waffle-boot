/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The Unfold style of the boot menu's view (S-15.227): Tabs' bar turned by
 * knob 1, the rows by knob 2, and the value in the row by knob 3 or 4.
 * Display, Power, Device info and the Developer menu open between the rows
 * of the page they are on: the menu is on that screen, the view keeps the
 * page's rows around it. An act on one of the page's rows goes up through
 * the menu's way back, acts, and opens the screen again.
 */
#include "view_priv.h"

#include "waffle/ui/lines.h"
#include "waffle/util/bytes.h"

#define KID UI_VIEW_KID
#define INDENT 24
#define SETTLE_MS 700u		/* a turned setting is saved after */

#define LIST_Y0 5
#define LIST_Y1 169
#define STRIP_Y 171
#define XR 462
#define NO_PAGE 0xFFu
#define OPT_NONE ((unsigned)S15_OPT_COUNT)

/* ---- what unfolds where ---- */

/* The Developer menu's own list, with nothing to report under it. */
static bool plain_factory(const struct s15_menu *m)
{
	if (m->mtp != S15_MTP_OFF || m->osw != S15_OSW_VIEW_NONE || m->busy)
		return false;
	if (m->armed != S15_ARM_NONE)
		return true;		/* the list, its item held */
	for (unsigned i = 0; i < m->con.count; i++) {
		size_t n;
		const enum s15_style st = s15_console_row_style(&m->con, i);

		(void)s15_console_row(&m->con, i, &n);
		if (n != 0u && st != S15_ST_ITEM && st != S15_ST_ITEM_ON && st != S15_ST_BACK)
			return false;
	}
	return true;
}

/* The page a screen of the menu unfolds in and its row there, or NO_PAGE. */
static unsigned page_of(const struct s15_menu *m, unsigned *digit)
{
	static const struct {
		uint8_t screen, page, digit;
	} folds[] = {
		{ S15_SCR_DISPLAY, S15_SCR_SETTINGS, 3 },
		{ S15_SCR_POWER, S15_SCR_SETTINGS, 4 },
		{ S15_SCR_INFO, S15_SCR_MAIN, 4 },
		{ S15_SCR_FACTORY, S15_SCR_MAIN, 3 },
	};

	if (m->screen == S15_SCR_FACTORY && !plain_factory(m))
		return NO_PAGE;
	for (size_t i = 0; i < sizeof folds / sizeof folds[0]; i++)
		if ((unsigned)m->screen == folds[i].screen) {
			*digit = folds[i].digit;
			return folds[i].page;
		}
	return NO_PAGE;
}

static unsigned unfold_page(const struct ui_view *v, unsigned page)
{
	const struct ui_fold *f = &v->fold;
	unsigned d = 0, at;

	if (page != (unsigned)v->menu->screen || f->nunder == 0u)
		return page;
	at = page == S15_SCR_OS_FILE && f->run != 0u ? (unsigned)S15_SCR_MAIN :
						       page_of(v->menu, &d);
	return at == f->page ? at : page;
}

/* A screen stands open between the page's rows. */
static bool folded(const struct ui_view *v)
{
	return v->built_once && v->top && v->fold.open != 0u &&
	       v->page != (unsigned)v->menu->screen && v->page != UV_PAGE_INSTALL;
}

static bool foldable(const struct ui_view *v, const struct ui_row *r)
{
	return v->top && (r->digit == 3u || r->digit == 4u) &&
	       (v->page == S15_SCR_MAIN || v->page == S15_SCR_SETTINGS);
}

/* The setting a row turns through, or OPT_NONE. */
static unsigned opt_of(const struct ui_row *r)
{
	static const struct {
		uint8_t page, digit, opt;
	} opts[] = {
		{ S15_SCR_DISPLAY, 1, S15_OPT_NAV },	  { S15_SCR_DISPLAY, 3, S15_OPT_SCHEME },
		{ S15_SCR_DISPLAY, 5, S15_OPT_SPACING },  { S15_SCR_DISPLAY, 7, S15_OPT_SIZE },
		{ S15_SCR_POWER, 2, S15_OPT_AUTO_OFF },	  { S15_SCR_SETTINGS, 5, S15_OPT_MTP },
	};

	for (size_t i = 0; r->entry != NULL && i < sizeof opts / sizeof opts[0]; i++)
		if (r->entry->page == opts[i].page && r->entry->digit == opts[i].digit)
			return opts[i].opt;
	return OPT_NONE;
}

static bool is_file(const struct ui_row *r)
{
	return r->digit >= UI_VIEW_FILE && r->digit < UI_VIEW_FILE + S15_OS_FILES_MAX;
}

/* The action an OS file's row is turned to: 0 Boot once, 1 Install,
 * 2 Remove. */
static unsigned choice_of(const struct ui_view *v, const struct ui_row *r)
{
	return v->fold.file == r->digit ? v->fold.choice : 0u;
}

static const struct ui_row *selected(const struct ui_view *v)
{
	return v->sel < v->nitems ? &v->row[v->item[v->sel]] : NULL;
}

/* ---- the model ---- */

/* The open screen's rows: no blank ones, and of Power's none but its items,
 * which the help line speaks for. */
static void kid_rows(struct ui_view *v, uint8_t holds, struct ui_soft act[4], unsigned *nact)
{
	const unsigned screen = v->menu->screen;
	unsigned w = 0;

	uv_page_rows(v, screen, holds, act, nact);
	for (unsigned i = 0; i < v->nrows; i++) {
		struct ui_row *r = &v->row[i];

		if (r->kind == UI_ROW_GAP || (screen == S15_SCR_POWER && r->kind == UI_ROW_TEXT))
			continue;
		r->in = INDENT;
		if (r->kind == UI_ROW_ITEM)
			r->digit = (uint8_t)(r->digit | KID);
		v->row[w++] = *r;
	}
	v->nrows = w;
}

/* The page's rows around the k built, which follow the row of digit d.
 * Returns that row's place. */
static unsigned merge(struct ui_view *v, unsigned d)
{
	const struct ui_fold *f = &v->fold;
	const unsigned n = f->nunder;
	unsigned k = v->nrows, p = 0;

	while (p + 1u < n && f->under[p].digit != d)
		p++;
	if (k > UI_VIEW_ROWS - n)
		k = UI_VIEW_ROWS - n;
	for (unsigned i = k; i-- > 0u;)
		v->row[p + 1u + i] = v->row[i];
	for (unsigned i = 0; i < n; i++) {
		struct ui_row *r = &v->row[i <= p ? i : i + k];

		*r = f->under[i];
		if (k != 0u)
			r->key = 0;	/* the number keys are the open screen's */
	}
	v->nrows = n + k;
	return p;
}

/* Boot's Device info and Developer menu after its OS files. */
static void files_first(struct ui_view *v)
{
	for (unsigned d = 4; d >= 3u; d--)
		for (unsigned i = 0; i + 1u < v->nrows; i++) {
			const struct ui_row t = v->row[i];

			if (t.kind != UI_ROW_ITEM || t.digit != d)
				continue;
			for (; i + 1u < v->nrows; i++)
				v->row[i] = v->row[i + 1u];
			v->row[i] = t;
		}
}

/* What the menu's look was: a change of it moves the rows. */
static uint8_t look_of(const struct s15_menu *m)
{
	return (uint8_t)((unsigned)m->scheme << 3 | (unsigned)m->text_size << 1 |
			 (m->compact ? 1u : 0u));
}

static void unfold_rows(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
			unsigned *nact)
{
	struct ui_fold *f = &v->fold;
	const bool inside = page != (unsigned)v->menu->screen && page != UV_PAGE_INSTALL &&
			    v->pick == UI_PICK_NONE;
	unsigned open = 0, at = 0;

	if (v->no_keys) {
		uv_page_rows(v, page, holds, act, nact);
		return;
	}
	if (inside) {
		if (v->menu->screen != S15_SCR_OS_FILE) {
			(void)page_of(v->menu, &open);
			kid_rows(v, holds, act, nact);
		}
		at = merge(v, open);
	} else {
		uv_page_rows(v, page, holds, act, nact);
		uv_no_sections(v);
		if (page == S15_SCR_MAIN)
			files_first(v);
		if (!v->top) {
			uv_act_rows(v, page, holds, act, *nact);
			if (v->has_back)
				uv_back_row(v, false);
			return;
		}
		f->nunder = 0;
		f->page = (uint8_t)page;
		for (unsigned i = 0; i < v->nrows && i < UI_VIEW_UNDER; i++)
			f->under[f->nunder++] = v->row[i];
	}
	v->has_back = false;
	v->plain_back = false;
	if (f->keep)
		return;
	if (open != f->open) {
		/* one opened is selected and brought to the top; from one that
		 * closed the selection goes to its row */
		if (open != 0u) {
			v->sel_digit[page] = f->want != 0u ? f->want : (uint8_t)open;
			v->lift = at + 1u;
		} else if ((v->sel_digit[page] & KID) != 0u) {
			v->sel_digit[page] = f->open;
		}
		f->open = (uint8_t)open;
		f->want = 0;
	} else if (open != 0u && (page != v->page || look_of(v->menu) != f->look)) {
		v->lift = at + 1u;	/* back from a screen below, or moved */
	}
	f->look = look_of(v->menu);
}

/* The style taken on a screen that unfolds: up to its page, whose rows are
 * read there, and down again. */
static void unfold_enter(struct ui_view *v)
{
	struct s15_menu *m = v->menu;
	unsigned d = 0;
	const unsigned page = page_of(m, &d), was = m->screen;

	if (page == NO_PAGE || s15_menu_held(m) || m->armed != S15_ARM_NONE || !uv_menu_back(v))
		return;
	ui_view_sync(v);
	if ((unsigned)m->screen != page)
		return;
	v->fold.want = was == S15_SCR_DISPLAY ? KID | 1u : 0u;
	uv_press(v, d);
}

/* ---- the menu up and down again ---- */

/* The menu on the page's own screen; false where it stays. */
static bool lift(struct ui_view *v)
{
	if (!folded(v))
		return true;
	v->fold.keep = true;
	(void)uv_menu_back(v);
	ui_view_sync(v);
	if ((unsigned)v->menu->screen == v->page)
		return true;
	v->fold.keep = false;
	v->dirty = true;
	ui_view_sync(v);
	return false;
}

/* After lift(): the screen that stood open opens again if the act left the
 * menu on its page. */
static void lower(struct ui_view *v)
{
	struct ui_fold *f = &v->fold;

	ui_view_sync(v);
	if (f->keep && f->open != 0u && (unsigned)v->menu->screen == f->page &&
	    v->page == f->page && v->menu->armed == S15_ARM_NONE)
		uv_press(v, f->open);
	f->keep = false;
	v->dirty = true;
	ui_view_sync(v);
}

static void close_fold(struct ui_view *v)
{
	if (!folded(v))
		return;
	(void)uv_menu_back(v);
	ui_view_sync(v);
}

/* ---- a setting turned, saved once ---- */

/* The turned setting dropped, or put in force and saved. */
static void settle(struct ui_view *v, bool save)
{
	struct ui_fold *f = &v->fold;
	const enum s15_opt o = (enum s15_opt)f->opt;

	if (!f->pend)
		return;
	f->pend = false;
	if (save && f->at != f->was && s15_menu_opt(v->menu, o) == f->was) {
		if (o == S15_OPT_MTP) {
			if (lift(v))
				(void)s15_menu_opt_set(v->menu, o, f->at);
			lower(v);
		} else {
			(void)s15_menu_opt_set(v->menu, o, f->at);
		}
	}
	uv_show_scheme(v, v->menu->scheme);
	v->dirty = true;
	uv_touch(v);
	ui_view_sync(v);
}

/* What leaves the row does to it: the style is only ever taken by a click. */
static void leave(struct ui_view *v)
{
	settle(v, v->fold.opt != S15_OPT_NAV);
}

static void unfold_tick(struct ui_view *v)
{
	const struct ui_fold *f = &v->fold;
	const struct ui_row *r = selected(v);

	if (!f->pend)
		return;
	if (r == NULL || opt_of(r) != f->opt)
		settle(v, false);	/* another screen took its place */
	else if (f->opt != S15_OPT_NAV && v->now - f->pend_ms >= SETTLE_MS &&
		 !s15_menu_held(v->menu))
		settle(v, true);
}

static void turn_opt(struct ui_view *v, unsigned o, int steps)
{
	struct ui_fold *f = &v->fold;
	const int last = (int)s15_menu_opt_count((enum s15_opt)o) - 1;
	const unsigned was = s15_menu_opt(v->menu, (enum s15_opt)o);
	int at = (int)(f->pend && f->opt == o ? f->at : was) + steps;

	at = at < 0 ? 0 : at > last ? last : at;
	f->pend = (unsigned)at != was;
	f->opt = (uint8_t)o;
	f->at = (uint8_t)at;
	f->was = (uint8_t)was;
	f->pend_ms = v->now;
	if (o == S15_OPT_SCHEME)
		uv_show_scheme(v, (unsigned)at);
	uv_touch(v);
}

/* ---- the acts ---- */

/* A row's digit pressed: the open screen's own, or the page's, for which
 * the menu goes up and down again. */
static void press_row(struct ui_view *v, const struct ui_row *r, unsigned by)
{
	const struct ui_row it = *r;

	if ((it.digit & KID) != 0u) {
		if (uv_hold_digit(v, it.digit & ~KID))
			uv_hold_start(v, &it, by);
		else
			uv_press(v, it.digit & ~KID);
	} else if (folded(v)) {
		if (lift(v))
			uv_act(v, &it, by);
		lower(v);
	} else {
		uv_act(v, &it, by);
	}
}

/* An OS file's action through its screen, which stays unseen: a start at
 * once, another held by the control that chose it, its sheet over Boot. */
static void run_file(struct ui_view *v, const struct ui_row *r, unsigned by)
{
	struct ui_fold *f = &v->fold;
	const unsigned c = choice_of(v, r), at = r->digit - UI_VIEW_FILE;
	struct ui_row a = *r;

	close_fold(v);
	if (!s15_menu_os_file(v->menu, at))
		return;
	if (c == 0u) {
		uv_press(v, 1);		/* stays on its screen when it can't start */
		return;
	}
	a.digit = (uint8_t)(c + 1u);
	a.value = UI_VAL_HOLD;
	a.entry = uv_lookup(S15_SCR_OS_FILE, c + 1u);
	a.help = a.entry != NULL ? a.entry->help : NULL;
	f->run = a.digit;
	uv_hold_start(v, &a, by);
}

/* The file's hold over: canceled, the menu goes back to Boot; run, its own
 * screens show. */
static void unfold_sync(struct ui_view *v)
{
	struct ui_fold *f = &v->fold;

	if (f->run == 0u || uv_armed(v))
		return;
	f->run = 0;
	if (v->menu->screen == S15_SCR_OS_FILE)
		(void)uv_menu_back(v);
}

static void unfold_click(struct ui_view *v, unsigned i)
{
	const struct ui_row *r = selected(v);
	const unsigned by = UV_HELD_CLICK + i, o = r != NULL ? opt_of(r) : OPT_NONE;

	if (r == NULL || uv_show_sel(v))
		return;
	if (r->back)
		uv_choose(v, by);
	else if (v->fold.pend)
		settle(v, true);
	else if (o == S15_OPT_NAV)
		return;			/* nothing turned to */
	else if (foldable(v, r) && v->fold.open == r->digit && folded(v))
		close_fold(v);
	else if (foldable(v, r) && folded(v)) {
		const unsigned d = r->digit;

		close_fold(v);		/* one open at a time */
		if (!folded(v))
			uv_press(v, d);
	} else if (is_file(r))
		run_file(v, r, by);
	else if (o != OPT_NONE && (r->digit & KID) == 0u && !v->top)
		uv_press(v, r->digit);
	else
		press_row(v, r, by);
}

/* Knob 3 or 4 on the selected row. */
static void turn_value(struct ui_view *v, int steps)
{
	const struct ui_row *r = selected(v);
	const unsigned o = r != NULL ? opt_of(r) : OPT_NONE;

	if (r == NULL)
		return;
	if (o != OPT_NONE) {
		turn_opt(v, o, steps);
	} else if (is_file(r) && v->top) {
		const int c = (int)choice_of(v, r) + steps;

		v->fold.file = r->digit;
		v->fold.choice = (uint8_t)(c < 0 ? 0 : c > 2 ? 2 : c);
		uv_touch(v);
	} else if (r->value == UI_VAL_SWITCH && (steps > 0) != r->on && (r->turn || r->on)) {
		/* once, toward the other state; what only a hold turns on, off */
		press_row(v, r, UV_BY_NUMBER);
	}
}

static void unfold_turn(struct ui_view *v, unsigned knob, int steps)
{
	if (v->pick != UI_PICK_NONE) {
		uv_pick_turn(v, steps);
	} else if (knob == 1u && v->top) {
		const int last = (int)UI_TAB_COUNT - 1, t = (int)v->tab + steps;
		const int to = t < 0 ? 0 : t > last ? last : t;

		if (to == (int)v->tab)
			return;
		leave(v);
		close_fold(v);
		uv_tab_to(v, (enum ui_tab)to);
	} else if (knob >= 3u && v->nitems != 0u) {
		turn_value(v, steps);
	} else {
		leave(v);
		v->fold.file = 0;
		uv_move(v, steps);
	}
}

static void unfold_m_key(struct ui_view *v, unsigned i)
{
	leave(v);
	v->fold.file = 0;
	close_fold(v);
	uv_go_tab(v, i);
	if (folded(v)) {
		/* up from a screen below an open one: that one closes as well */
		close_fold(v);
		uv_tab_to(v, (enum ui_tab)i);
	}
	if (v->top && (unsigned)v->tab == i)
		uv_set_sel(v, uv_first_item(v));
}

/* Any other key: a setting turned is saved, then the menu has the key. */
static bool unfold_key(struct ui_view *v, unsigned key)
{
	(void)key;
	leave(v);
	return false;
}

static void unfold_back(struct ui_view *v)
{
	if (v->pick != UI_PICK_NONE)
		uv_end_pick(v);
	else
		uv_press(v, 8);
}

/* ---- the frame ---- */

/* Choices side by side in a row, right-aligned at xr: at the one shown, red
 * when a hold confirms it. More than four show three around it. Returns
 * where they begin. */
static int segments(struct ui_gfx *g, const struct ui_palette *p, const struct uv_list *l,
		    const char *const name[], unsigned n, unsigned at, bool red, int y)
{
	const int cy = y + l->m.row / 2, h = l->m.row - 4;
	int w[4] = { 0 }, x = l->xr;

	for (unsigned i = 0; i < n; i++) {
		w[i] = ui_text_width(g, UI_FACE_SMALL_BOLD, name[i], wb_strlen(name[i])) + 14;
		x -= w[i];
	}
	ui_box(g, x, y + 2, l->xr - x, h, 2, p->faint);
	for (unsigned i = 0; i < n; i++) {
		const uint16_t c = red ? p->danger : p->acc;

		if (i == at)
			ui_box(g, x, y + 2, w[i], h, 2, c);
		uv_text_center(g, x, x + w[i], cy, UI_FACE_SMALL_BOLD, name[i], wb_strlen(name[i]),
			       i != at ? p->text : red ? uv_ink_on(c) : p->ink);
		x += w[i];
	}
	for (unsigned i = 0; i < n; i++)
		x -= w[i];
	return x;
}

/* The selected row's choices, or -1 for a row with none. */
static int row_choices(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		       const struct uv_list *l, const struct ui_row *r, int y)
{
	static const char *const files[] = { "Boot once", "Install", "Remove" };
	static const char *const onoff[] = { "Off", "On" };
	const unsigned o = opt_of(r);

	if (is_file(r) && v->top) {
		const unsigned c = choice_of(v, r);

		return segments(g, p, l, files, 3, c, c != 0u, y);
	}
	if (r->value == UI_VAL_SWITCH)
		return segments(g, p, l, onoff, 2, r->on ? 1u : 0u, r->care && r->on, y);
	if (o != OPT_NONE) {
		const unsigned n = s15_menu_opt_count((enum s15_opt)o);
		const unsigned at = v->fold.pend && v->fold.opt == o ?
					    v->fold.at : s15_menu_opt(v->menu, (enum s15_opt)o);
		const unsigned shown = n > 4u ? 3u : n;
		const char *name[4];
		unsigned first = 0;

		if (n > 4u)
			first = at == 0u ? 0u : at + 2u > n ? n - 3u : at - 1u;
		for (unsigned i = 0; i < shown; i++)
			name[i] = s15_menu_opt_name((enum s15_opt)o, first + i);
		return segments(g, p, l, name, shown, at - first, false, y);
	}
	return -1;
}

static void unfold_item(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
			const struct uv_list *l, const struct ui_row *r, int y, bool sel)
{
	const int cy = y + l->m.row / 2, xi = l->x_icon + r->in, xl = l->x_label + r->in;
	const size_t ln = uv_part(r->text, wb_strlen(r->text), 0);
	const uint16_t c = r->icon == UI_ICON_WARNING ? p->danger : sel ? p->acc : p->dim;
	int left = -1;

	if (v->digits && r->key >= 1u && r->key <= 8u) {
		const char d = (char)('0' + r->key);

		uv_text_center(g, xi, xi + 12, cy, UI_FACE_SMALL_BOLD, &d, 1, c);
	} else if (r->icon != UI_NO_ICON) {
		ui_icon(g, (enum ui_icon)r->icon, xi, cy - 6, c);
	}
	if (foldable(v, r))
		left = uv_text_right(g, l->xr - 2, cy, UI_FACE_TITLE,
				     r->digit == v->fold.open && folded(v) ? "-" : "+", 1,
				     sel ? p->acc : p->dim);
	else if (sel)
		left = row_choices(v, g, p, l, r, y);
	if (left < 0)
		left = uv_value_text(g, p, r, l->xr, cy, false);
	(void)uv_text_fit(g, xl, cy, UI_FACE_BODY, r->text, ln, left - 8 - xl, p->text);
}

/* The line under the list: what the selected row is for, and what a click
 * does there. */
static void strip(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p)
{
	const struct ui_row *r = selected(v);
	const int cy = STRIP_Y + 13;
	const struct uv_entry *e;
	struct s15_buf tip, word;
	unsigned o;
	bool hold;

	ui_fill(g, 0, STRIP_Y, g->width, UV_BAR_Y - 1 - STRIP_Y, p->panel);
	ui_fill(g, 0, UV_BAR_Y - 1, g->width, 1, p->line);
	if (r == NULL)
		return;
	e = is_file(r) && v->top ? uv_lookup(S15_SCR_OS_FILE, choice_of(v, r) + 1u) : r->entry;
	o = opt_of(r);
	hold = is_file(r) && v->top ? choice_of(v, r) != 0u : r->value == UI_VAL_HOLD;
	s15_buf_init(&tip);
	s15_buf_init(&word);
	if (v->page == S15_SCR_MAIN && r->digit == 7u && v->menu->boot->os_version != NULL &&
	    v->menu->boot->os_version[0] != '\0') {
		s15_buf_str(&tip, "Starts OS ");
		s15_buf_str(&tip, v->menu->boot->os_version);
	} else if (e != NULL && e->tip != NULL) {
		s15_buf_str(&tip, e->tip);
	}
	if (hold) {
		s15_buf_str(&tip, tip.n != 0u ? ". Hold 5 s." : "Hold 5 s.");
		s15_buf_str(&word, "Hold");
	} else if (o == S15_OPT_NAV && !v->fold.pend) {
		s15_buf_str(&word, "Knob 3");
	} else if (e == NULL || e->word == NULL || e->word[0] != '\0') {
		s15_buf_str(&word, "Click: ");
		s15_buf_str(&word, r->back ? (v->plain_back ? "back" : "cancel") :
			    foldable(v, r) ? (r->digit == v->fold.open && folded(v) ? "close" :
										      "open") :
			    v->fold.pend ? "keep" :
			    o != OPT_NONE || r->value == UI_VAL_PICK ? "change" :
			    e != NULL && e->word != NULL ? e->word :
			    r->value == UI_VAL_SWITCH ?
				    (r->on ? "turn off" : r->turn ? "turn on" : "open") : "open");
	}
	if (tip.n != 0u) {
		ui_icon(g, hold ? UI_ICON_WARNING : UI_ICON_INFO, 26, cy - 6,
			hold ? p->danger : p->acc);
		(void)uv_text_fit(g, 46, cy, UI_FACE_SMALL, tip.s, tip.n, 306, p->text);
	}
	(void)uv_text_right(g, XR, cy, UI_FACE_SMALL, word.s, word.n, hold ? p->danger : p->acc);
}

static void unfold_draw(struct ui_view *v, struct uv_frame *f)
{
	struct ui_gfx *g = &f->g;
	const int y0 = f->f.option_on ? f->m.notice : 0;
	const bool help = v->nitems != 0u && !v->no_keys;
	struct uv_list l = {
		.m = f->m, .x = 0, .w = g->width,
		.y0 = y0 + (v->top ? LIST_Y0 : f->m.sec + 2), .y1 = help ? LIST_Y1 : UV_BAR_Y - 2,
		.x_text = 22, .x_icon = 26, .x_label = 46, .x_status = 200,
		.xr = XR, .xe = XR + 10,
		.kv = { 22, 134, 266, 354 },
		.bar = 475, .head = UI_FACE_BODY_BOLD, .item = unfold_item,
	};

	l.m.row += 1;
	if (v->fold.open != 0u && v->top) {
		/* the unit's facts, set in, from the icons' column on */
		l.kv[0] = 26 - INDENT;
		l.kv[1] = 146 - INDENT;
		l.kv[2] = 268 - INDENT;
		l.kv[3] = 362 - INDENT;
		l.small_kv = true;
	}
	uv_rows(v, g, &f->p, &l);
	if (!v->top)
		uv_heading(g, &f->p, f->f.title != NULL ? f->f.title : "", y0, f->m.sec);
	if (f->f.option_on)
		uv_notice(g, &f->p, &f->m, 8, 464);
	if (help)
		strip(v, g, &f->p);
	if (!v->no_keys) {
		const int x = ui_tween_at(&v->t_tab, v->now);

		uv_tab_bar(v, g, &f->p);
		if (v->top && v->tab != UI_TAB_BOOT)
			ui_icon(g, UI_ICON_BACK, x + 8, 205, f->p.acc);
		if (v->top && v->tab != UI_TAB_SYSTEM)
			ui_icon(g, UI_ICON_NEXT, x + 100, 205, f->p.acc);
	}
	if (f->e > 0)
		uv_sheet(v, g, &f->full, &f->m, f->e, 20, 440);
}

const struct uv_style uv_unfold = {
	.bar = true,
	.digits = true,
	.rows = unfold_rows,
	.m_key = unfold_m_key,
	.click = unfold_click,
	.turn = unfold_turn,
	.key = unfold_key,
	.back = unfold_back,
	.draw = unfold_draw,
	.page = unfold_page,
	.enter = unfold_enter,
	.sync = unfold_sync,
	.tick = unfold_tick,
};
