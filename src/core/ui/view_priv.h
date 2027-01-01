/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * What the boot menu's view (waffle/ui/view.h) shares among its sources:
 * view.c, the model, the keys and the motion; view_draw.c, the drawing; and
 * one source a navigation style (S-15.223) besides Tabs, whose own way is
 * view.c's and view_draw.c's.
 */
#ifndef WAFFLE_CORE_UI_VIEW_PRIV_H
#define WAFFLE_CORE_UI_VIEW_PRIV_H

#include "waffle/ui/view.h"

/* The Install tab's own page, and the pickers' over the Display screen
 * (S-15.218, S-15.223), beside the menu's screens. */
#define UV_PAGE_INSTALL (UI_VIEW_SCREENS - 1u)
#define UV_PAGE_SCHEMES (UI_VIEW_SCREENS - 2u)
#define UV_PAGE_NAV (UI_VIEW_SCREENS - 3u)
#define UV_HELD_CLICK UI_VIEW_HELD_CLICK

#define UV_FULL 1024		/* an item's step of t_sel, a sheet all up */
/* The tab line's slide and a sheet's rise, eased out; about 11 and 12
 * frames at one each TE period. */
#define UV_MOVE_MS 180u
#define UV_SHEET_MS 200u

#define UV_BAR_Y 198		/* the tab bar's or the soft keys' top */

/* ---- what the view adds to the menu's items ---- */

enum {
	UV_NEXT = 1u << 0,	/* opens a screen */
	UV_HIDE = 1u << 1,	/* not shown: a tab stands for it */
	UV_NO_TURN = 1u << 2,	/* knob 2 leaves it */
	UV_ANY = 1u << 3,	/* every digit of its page */
	UV_CYCLE = 1u << 4,	/* a value of several: text, never a switch */
	UV_PICK = 1u << 5	/* opens a picker (S-15.218, S-15.223) */
};

struct uv_entry {
	uint8_t page, digit, icon, flags, rank;
	const char *section;
	const char *help;	/* a hold's sheet: at most 50 characters, one line */
	const char *ask;	/* the sheet's question, "%s" the item's label */
	const char *tip;	/* what it is for, at most 34 characters (S-15.227) */
	const char *word;	/* what a click does, where the value does not say */
};

/* A page's item, or NULL. */
const struct uv_entry *uv_lookup(unsigned page, unsigned digit);
/* A page's short name: at most 12 characters. */
const char *uv_name(const struct ui_view *v);

/* ---- a style ---- */

struct uv_frame;

struct uv_style {
	bool bar;		/* a bar at the bottom of every screen */
	bool digits;		/* shift and tempo turn the rows' digits on (S-15.219) */
	/* the page's rows, from the menu's; act: a keys row's digits */
	void (*rows)(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
		     unsigned *nact);
	/* an M key or a knob's click down, no hold or sheet under way */
	void (*m_key)(struct ui_view *v, unsigned i);
	void (*click)(struct ui_view *v, unsigned i);
	/* a knob's steps, no hold or sheet under way */
	void (*turn)(struct ui_view *v, unsigned knob, int steps);
	/* any other key down, before the menu: true when the style took it */
	bool (*key)(struct ui_view *v, unsigned key);
	/* the back row chosen */
	void (*back)(struct ui_view *v);
	void (*draw)(struct ui_view *v, struct uv_frame *f);
	/* the four below or NULL: the page shown for the menu's; the style
	 * taken; before each sync; each tick */
	unsigned (*page)(const struct ui_view *v, unsigned page);
	void (*enter)(struct ui_view *v);
	void (*sync)(struct ui_view *v);
	void (*tick)(struct ui_view *v);
};

extern const struct uv_style uv_pages;		/* S-15.225 */
extern const struct uv_style uv_knob;		/* S-15.226 */
extern const struct uv_style uv_unfold;		/* S-15.227 */

/* ---- strings ---- */

void uv_copy(char *out, size_t cap, const char *s, size_t n);
void uv_append(char *out, size_t cap, const char *s, size_t n);
/* The length of s's part from `from` up to a tab. */
size_t uv_part(const char *s, size_t n, size_t from);

/* ---- motion ---- */

void uv_tween(struct ui_tween *t, int32_t from, int32_t to, uint32_t now, unsigned ms,
	      bool motion);
void uv_retarget(struct ui_tween *t, int32_t to, uint32_t now, unsigned ms, bool motion);
/* A change besides the motions: the next frame in each buffer is whole. */
void uv_touch(struct ui_view *v);

/* ---- the model ---- */

bool uv_top_page(unsigned page);
struct ui_row *uv_new_row(struct ui_view *v, enum ui_row_kind kind, enum s15_style st);
/* The rows Tabs shows of a page. */
void uv_page_rows(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
		  unsigned *nact);
/* Every row's section heading gone. */
void uv_no_sections(struct ui_view *v);
/* The soft keys as rows: a keys row's digits after the rest, and the way
 * back (v->has_back, v->plain_back), which the caller places. What the
 * Developer menu or an OS file's screen says under its items, why one did
 * not start, goes over them, where the screen opens. */
void uv_act_rows(struct ui_view *v, unsigned page, uint8_t holds, const struct ui_soft act[4],
		 unsigned nact);
/* The back row, digit 8 (none on a picker, whose rows count past it):
 * "< Back" before the first item, or at the end when there is none; or the
 * bare word at the end. */
void uv_back_row(struct ui_view *v, bool last);
void uv_set_sel(struct ui_view *v, unsigned sel);
/* The first item that is no way back, or the first. */
unsigned uv_first_item(const struct ui_view *v);
/* Whether a key down of digit d starts a hold now. */
bool uv_hold_digit(const struct ui_view *v, unsigned d);
/* A hold under way, the menu's or the selection's. */
bool uv_armed(const struct ui_view *v);
/* The whole seconds left of it, rounded up. */
unsigned uv_hold_left(const struct ui_view *v);
/* The upgrade's selection shown, waiting for its answer. */
bool uv_select_shown(const struct ui_view *v);

/* ---- acts ---- */

/* Digit d's key, down and up. */
void uv_press(struct ui_view *v, unsigned d);
/* A key's event where the menu's keys go. */
void uv_send(struct ui_view *v, unsigned key, bool down);
/* The hold of an item the menu has a hold for, by the control `by`. */
void uv_hold_start(struct ui_view *v, const struct ui_row *r, unsigned by);
/* The row's act, by the control `by` (an M key 0 to 3, a knob's click
 * UV_HELD_CLICK + 0 to 3, or a number key, UV_BY_NUMBER). */
#define UV_BY_NUMBER 0xFFu
void uv_act(struct ui_view *v, const struct ui_row *r, unsigned by);
/* The selected item scrolled out of view shown again: true when it was. */
bool uv_show_sel(struct ui_view *v);
/* The selected item chosen; one scrolled out of view is shown instead. */
void uv_choose(struct ui_view *v, unsigned by);
void uv_end_pick(struct ui_view *v);
void uv_keep_pick(struct ui_view *v);
void uv_tab_to(struct ui_view *v, enum ui_tab t);
/* The scheme's look on the whole screen, nothing kept. */
void uv_show_scheme(struct ui_view *v, unsigned scheme);
/* The menu's own way back, once; false when the menu stayed. */
bool uv_menu_back(struct ui_view *v);
/* The same, and the model after it. */
bool uv_up(struct ui_view *v);
/* M key i in a style without soft keys: its tab's page, up through each
 * screen's way back; where the way out is no plain back (a Cancel), the
 * tab shown takes it and the others do nothing. */
void uv_go_tab(struct ui_view *v, unsigned i);
/* The list a row's height further or back; false at the end. */
bool uv_scroll_step(struct ui_view *v, bool down);
/* A knob's steps over the items and the rows between them (S-15.216). */
void uv_move(struct ui_view *v, int steps);
/* Any knob on a picker: its next choice, a scheme shown at once. */
void uv_pick_turn(struct ui_view *v, int steps);

/* ---- drawing ---- */

/* Heights, from the faces, with room for their descenders. */
struct uv_metrics {
	int row;		/* an item */
	int text;		/* a content row */
	int sec;		/* a section heading, and a lower screen's title */
	int gap;		/* a blank row */
	int chip;		/* a value's chip or switch */
	int line;		/* a sheet's help lines' pitch */
	int notice;		/* the protected-writes notice */
};

struct uv_frame {
	struct ui_gfx g;
	struct s15_frame f;
	struct ui_palette full;	/* the scheme's */
	struct ui_palette p;	/* the same, dimmed under a sheet */
	struct uv_metrics m;
	int e;			/* how far up a sheet is, of UV_FULL */
};

/* A list: where it is and how its rows are drawn. */
struct uv_list {
	struct uv_metrics m;
	int x, w;		/* its columns: the highlight's, the clip's */
	int y0, y1;
	int x_text, x_icon, x_label;
	int x_status;		/* a step's bar or result */
	int xr;			/* an item's right edge: values end here */
	int xe;			/* a content row's */
	int kv[4];		/* the columns of a row of keys and values, where
				 * what they hold does not need more */
	bool small_kv;		/* its values in the small face as well */
	int bar;		/* the scroll bar's x */
	enum ui_face head;	/* a content row's heading */
	bool solid;		/* the selected row a bar in the accent, its text in ink */
	bool unlit;		/* the selection kept, not shown */
	bool still;		/* no selection: the knobs only scroll */
	/* an item's row from y, l->m.row high */
	void (*item)(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
		     const struct uv_list *l, const struct ui_row *r, int y, bool sel);
	/* its rows' tops and heights, or NULL for one after another */
	int (*layout)(const struct ui_view *v, const struct ui_gfx *g, const struct uv_list *l,
		      int top[], int h[]);
};

/* The list between l->y0 and l->y1; l->layout NULL: rows one after another. */
void uv_rows(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
	     const struct uv_list *l);
/* The columns of the keys and values moved apart where the widest text in
 * one needs more room than its place gives. */
void uv_fit_kv(const struct ui_view *v, const struct ui_gfx *g, struct uv_list *l);
/* A content row's height: one line, or those its text needs, up to 3. */
int uv_text_h(const struct ui_gfx *g, const struct uv_list *l, const struct ui_row *r);
/* An item's value as text alone, at xr; returns where it begins. */
int uv_value_text(struct ui_gfx *g, const struct ui_palette *p, const struct ui_row *r, int xr,
		  int cy, bool chevron);
/* A heading, and a lower screen's title. */
void uv_heading(struct ui_gfx *g, const struct ui_palette *p, const char *s, int y, int h);
void uv_tab_bar(struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p);
void uv_notice(struct ui_gfx *g, const struct ui_palette *p, const struct uv_metrics *mt, int x,
	       int w);
/* A hold's sheet, e of UV_FULL up, w wide from x. */
void uv_sheet(const struct ui_view *v, struct ui_gfx *g, const struct ui_palette *p,
	      const struct uv_metrics *mt, int e, int x, int w);
/* Every color a of 255 toward c. */
void uv_fade(struct ui_palette *p, uint16_t c, unsigned a);
/* The palette on a bar of color c: its texts in ink. */
struct ui_palette uv_on_bar(const struct ui_palette *p, uint16_t c, uint16_t ink);
uint16_t uv_ink_on(uint16_t c);
int uv_text_at(struct ui_gfx *g, int x, int cy, enum ui_face f, const char *s, size_t n,
	       uint16_t c);
int uv_text_right(struct ui_gfx *g, int r, int cy, enum ui_face f, const char *s, size_t n,
		  uint16_t c);
int uv_text_fit(struct ui_gfx *g, int x, int cy, enum ui_face f, const char *s, size_t n, int w,
		uint16_t c);
void uv_text_center(struct ui_gfx *g, int a, int b, int cy, enum ui_face f, const char *s,
		    size_t n, uint16_t c);
/* The clip narrowed to (x, y, w, h); returns the one before. */
struct ui_rect uv_clip_in(struct ui_gfx *g, int x, int y, int w, int h);

#endif /* WAFFLE_CORE_UI_VIEW_PRIV_H */
