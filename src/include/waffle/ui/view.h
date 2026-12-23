/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's view: the menu's screens (waffle/ui/menu.h) drawn in the
 * drawing layer's look (waffle/ui/gfx.h), with tabs on M1 to M4, rows a
 * knob scrolls, and sheets that confirm a hold
 * (wiki/Screen-Style-Guide.md).
 *
 * The menu stays the logic: the view reads its console rows and state,
 * builds a model of them, and turns the M keys, the knobs' clicks and turns
 * into the digit keys' events, which go to the menu as they would from the
 * number keys. It never acts on its own: every action, and every hold, is
 * the menu's. Keys it does not take go to s15_menu_event() unchanged.
 *
 * Time comes from ui_view_tick() (ms, any fixed point); each motion is a
 * function of that time alone, so a late frame shows it further on and
 * never slows it, and a frame rendered with every motion done is the same
 * screen. The highlight and the list's scroll follow their targets as a
 * critically damped spring that keeps its velocity when the target moves;
 * the tab line and a sheet ease out. ui_view_changes() changes whenever a
 * new frame would differ. A frame that only a motion changed since the
 * frame its buffer holds redraws the band it moves in; with two frame
 * buffers that frame is the one before the last (ui_view_set_target()).
 */
#ifndef WAFFLE_UI_VIEW_H
#define WAFFLE_UI_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "waffle/ui/gfx.h"
#include "waffle/ui/menu.h"
#include "waffle/ui/select.h"

/* The tabs, on M1 to M4 while a top-level screen shows. */
enum ui_tab {
	UI_TAB_BOOT,		/* the menu's main screen */
	UI_TAB_INSTALL,		/* the view's own page: Install firmware */
	UI_TAB_SETTINGS,
	UI_TAB_SYSTEM,
	UI_TAB_COUNT
};

struct uv_entry;	/* src/core/ui/view_priv.h */

/* A row of the model. */
enum ui_row_kind {
	UI_ROW_ITEM,		/* selectable: its digit's key */
	UI_ROW_TEXT,		/* content, in its console style */
	UI_ROW_GAP		/* a blank row's space */
};

/* What an item shows at its right. */
enum ui_value {
	UI_VAL_NONE,
	UI_VAL_TEXT,		/* the menu's hint */
	UI_VAL_SWITCH,		/* On or Off */
	UI_VAL_HOLD,		/* a hold confirms it */
	UI_VAL_NEXT,		/* it opens a screen: the hint, if any, and a chevron */
	UI_VAL_PICK		/* the selection's Yes or No */
};

/* the main screen's rows and its OS files' section (S-15.213); and with
 * them a screen's unfolded between (S-15.227) */
#define UI_VIEW_UNDER (S15_ROWS + S15_OS_FILES_MAX)
#define UI_VIEW_ROWS (UI_VIEW_UNDER + S15_ROWS + 3u)
/* An OS file's row on the main screen: this and its list place as its
 * digit, past the keys' 1 to 8. */
#define UI_VIEW_FILE 9u
/* In a row's digit: of the screen unfolded, not of the page it is in. */
#define UI_VIEW_KID 0x40u
#define UI_VIEW_HELP 112u
#define UI_VIEW_SOFT_TEXT 24u
#define UI_VIEW_SCREENS 32u	/* s15_screen values, and the Install page */
#define UI_NO_ICON 0xFFu

struct ui_row {
	uint8_t kind;		/* enum ui_row_kind */
	uint8_t style;		/* enum s15_style of its console row */
	uint8_t digit;		/* an item's, 1 to 8, or UI_VIEW_FILE and its place */
	uint8_t key;		/* the number key's digit for it on the menu's screen, 0 for none */
	uint8_t icon;		/* enum ui_icon, or UI_NO_ICON */
	uint8_t value;		/* enum ui_value */
	bool on;		/* a switch on, a pick at Yes */
	bool care;		/* the value in the danger color */
	bool back;		/* the way back, in a style without soft keys */
	uint8_t in;		/* how far it is set in, in pixels */
	bool turn;		/* knob 2 may flip a switch or step a value */
	const char *section;	/* a heading over it, or NULL */
	/* an item: label, tab, hint (no digit, no hold suffix); content:
	 * the console row's text, a keys row's spans taken out */
	char text[S15_LINE + 1u];
	const char *help;	/* the table's line for it; NULL: a hold's is its hint */
	const struct uv_entry *entry;	/* what the view's table says of it, or NULL */
};

/* The pickers over the Display screen. */
enum ui_pick {
	UI_PICK_NONE,
	UI_PICK_SCHEME,		/* S-15.218 */
	UI_PICK_NAV		/* S-15.223 */
};

/* held_m of a knob's click: this plus the knob, 0 to 3. */
#define UI_VIEW_HELD_CLICK 4u

/* What M1 to M4 do below the top level and on a sheet. */
enum ui_soft_kind {
	UI_SOFT_NONE,
	UI_SOFT_BACK,		/* digit 8 */
	UI_SOFT_SELECT,		/* the selected item */
	UI_SOFT_KEY,		/* a keys row's digit, pressed */
	UI_SOFT_HOLD,		/* a digit held: down and up as M's */
	UI_SOFT_CANCEL		/* the sheet's Cancel */
};

struct ui_soft {
	uint8_t kind;		/* enum ui_soft_kind */
	uint8_t digit;
	char label[UI_VIEW_SOFT_TEXT];
};

/*
 * A moving value. An ease: from `from` to `to` over dur ms from t0, a cubic
 * ease-out. A spring: at t0 it stood at `from` with velocity vel (units per
 * ms, times 65536) and follows `to` critically damped; dur is when it is
 * within its tolerance for good. dur 0: at `to`.
 */
struct ui_tween {
	int32_t from, to;
	int32_t vel;
	uint32_t t0;
	uint16_t dur;
	bool spring;
};

/* What a frame buffer holds of the view: the frame drawn at `at`, the
 * menu's changes and the view's touches then. */
struct ui_view_held {
	bool ok;
	uint32_t at, menu, epoch;
};

struct uv_style;	/* src/core/ui/view_priv.h */

/* The Unfold style's own (S-15.227). */
struct ui_fold {
	/* the page a screen unfolds in, as the menu last showed it */
	struct ui_row under[UI_VIEW_UNDER];
	uint8_t nunder;		/* 0: none kept */
	uint8_t page;
	uint8_t open;		/* its row's digit that stands open, 0 for none */
	uint8_t want;		/* the row to select as the next one opens, 0: its own */
	uint8_t look;		/* the look the rows were last built in */
	bool keep;		/* the menu goes up and down again within one act */
	/* the OS file's row turned to an action, and the action (0 to 2) */
	uint8_t file, choice;
	uint8_t run;		/* a file's hold under way: its digit on the file's screen */
	/* a setting turned to another choice, not saved yet */
	bool pend;
	uint8_t opt, at, was;	/* enum s15_opt, the choice, the one in force */
	uint32_t pend_ms;	/* the last turn */
};

/* Where the view's keys go: s15_menu_event() on its menu unless set. */
typedef void (*ui_view_emit_fn)(void *ctx, unsigned key, bool down);

struct ui_view {
	struct s15_menu *menu;
	const struct wb_device *dev;
	const struct s15_select *select;	/* the selection shown, or NULL */
	ui_view_emit_fn emit;
	void *emit_ctx;
	enum ui_scheme scheme;
	uint8_t look_scheme;	/* the menu's scheme the look last took */
	uint8_t nav;		/* the navigation style shown (enum ui_nav, S-15.223) */
	const struct uv_style *style;	/* its own ways, or NULL: Tabs' */
	bool motion;
	uint32_t now;

	/* the model, and what it was built from */
	struct ui_row row[UI_VIEW_ROWS];
	unsigned nrows;
	unsigned item[UI_VIEW_ROWS];	/* the items' rows, in order */
	unsigned nitems;
	struct ui_soft soft[4];
	bool has_back;			/* digit 8 goes back */
	bool plain_back;		/* and changes nothing: no Cancel */
	bool top;			/* a top-level screen: the tab bar */
	bool passthrough;		/* drawn and keyed by the menu alone */
	bool no_keys;			/* a screen where no key acts */
	enum ui_tab tab;		/* shown, or the one a lower screen is under */
	unsigned page;			/* the screen shown: an s15_screen, or the Install page */
	uint32_t built;			/* the menu's changes the model was built at */
	bool built_once;
	bool dirty;			/* rebuild at the next sync */

	/* the selection: an item index, and each screen's digit */
	unsigned sel;
	uint8_t sel_digit[UI_VIEW_SCREENS];

	/* the sheet of a hold */
	uint8_t sheet;			/* its digit, 0 for none */
	bool sheet_armed;		/* its hold began */
	char sheet_title[S15_LINE + 2u];
	char sheet_help[UI_VIEW_HELP];
	unsigned held_key;		/* the digit's key sent down for a hold, or WB_KEY_NONE */
	unsigned held_m;		/* the control holding it: an M key 0 to 3, a knob's
					 * click UI_VIEW_HELD_CLICK + 0 to 3 */

	/* keys */
	uint8_t stale[(S15_NKEYS + 7u) / 8u];	/* down at the start: act after an up */
	uint8_t taken[(S15_NKEYS + 7u) / 8u];	/* downs the view took */
	bool pressed[4];		/* M1 to M4, for the soft keys' look */

	/* motion */
	struct ui_tween t_sel;		/* the highlight: 1024 an item, sel * 1024 at rest */
	struct ui_tween t_scroll;	/* sixteenths of a pixel */
	struct ui_tween t_tab;		/* the tab line's x */
	struct ui_tween t_sheet;	/* 0 to 1024 */
	int scroll_to;			/* the scroll the selection wants */
	/* a knob's scroll over rows that are no item (S-15.216): the list
	 * held at scroll_req, the selection kept, until the selection moves */
	bool scroll_free;
	int scroll_req;
	unsigned lift;			/* the row to bring to the top next, plus 1 */
	bool at_top;			/* the first frame of a screen that opens at its top */
	/* the last frame's list, for the knobs: each row's top and height,
	 * the list's height, the room for it and a knob step's scroll */
	bool lay_ok;
	unsigned lay_page, lay_n;
	int16_t lay_top[UI_VIEW_ROWS], lay_h[UI_VIEW_ROWS];
	int lay_total, lay_view, lay_step;
	uint32_t changes;

	/* what each frame buffer holds: what a motion's frame need not draw
	 * again there */
	uint32_t epoch;			/* changes besides the motions */
	unsigned target;		/* the buffer the next frame is drawn into */
	struct ui_view_held held[2];

	/* S-15.219: the rows show their number keys' digits in their icons'
	 * place */
	bool digits;

	bool rail;			/* One knob: the knobs are on the sections */
	struct ui_fold fold;

	/* enum ui_pick: the picker over the Display screen; the scheme's shows
	 * the scheme selected until it is kept or left */
	uint8_t pick;

	/* the main screen's OS files: read once a frame of it went out */
	uint8_t osf_scan;		/* enum in view.c */
	bool osf_known;			/* read once: the list, or that it could not be */
};

/* menu and dev: held mode's. Motion is on. The look follows the menu's
 * scheme (S-15.173): taken at the first sync and again whenever it
 * changes; ui_view_set_look() sets another until it next changes. The text
 * is in the smooth faces (S-15.212). */
void ui_view_init(struct ui_view *v, struct s15_menu *menu, const struct wb_device *dev);
void ui_view_set_look(struct ui_view *v, enum ui_scheme scheme);
/* Off: every motion is over as it starts. */
void ui_view_set_motion(struct ui_view *v, bool on);
/* The keys the view sends; fn NULL: s15_menu_event() on the menu. While
 * the upgrade's selection shows, the board sends them to s15_select_key()
 * as well (set_select). */
void ui_view_set_emit(struct ui_view *v, ui_view_emit_fn fn, void *ctx);
/* The selection (S-15.116) or its prompt while the menu shows it, NULL
 * otherwise: its key 1 held is a hold the view confirms with a sheet. */
void ui_view_set_select(struct ui_view *v, const struct s15_select *s);

/* Before s15_menu_start(): the keys down (an S-07.031 bitmap). The view
 * keeps the M keys and the knobs' clicks until they are released and gives
 * the menu the others (s15_menu_keys_down()). */
void ui_view_keys_down(struct ui_view *v, const uint8_t bitmap[(S15_NKEYS + 7u) / 8u]);
/* A key event of the unit's (S-07.031): M1 to M4 and the knobs' clicks are
 * the view's, every other key goes to s15_menu_event(). S-15.222: Select
 * (M4) or a knob's click on an item a hold confirms opens its sheet and
 * starts the hold at once, held by that control: kept down for the menu's
 * hold time it confirms, let go earlier it cancels. While a hold is under
 * way, a down of any of the view's keys but the holding one cancels it and
 * does nothing else. */
void ui_view_key(struct ui_view *v, unsigned key, bool down);
/* S-15.219: shift, tempo or project down (where the device names them)
 * turns the rows' digits on or off; the key goes on to the menu as well.
 * Not before the first screen, for a key down at the start, during a long
 * operation, a hold (which the key ends, as any key does), or on a screen
 * the view does not draw or where no key acts. Off at init. */
void ui_view_set_digits(struct ui_view *v, bool on);
bool ui_view_digits(const struct ui_view *v);
/* Whether key turns the digits on or off on this device. */
bool ui_view_digits_key(const struct ui_view *v, unsigned key);
/* Whether key is one of the view's own: M1 to M4 or a knob's click. */
bool ui_view_takes(const struct ui_view *v, unsigned key);
/* Whole steps of knob 1 to 4 (s07_knob_take()), clockwise positive. Knob 2
 * turns a switch toward on (clockwise) or off, once per call; the others
 * move the selection, a step at a time: to the next item while it is in
 * view, else the list scrolls a row toward it (or toward the list's end
 * past the first or last item, or on a screen without items), so that
 * every row can be brought into view and the selection never jumps over
 * rows not seen. On the scheme picker (S-15.218) every knob moves the
 * selection, and the look shows the scheme selected. A turn never begins
 * or confirms a hold; during one it cancels it (S-15.222). */
void ui_view_turn(struct ui_view *v, unsigned knob, int steps);
/* The time, before each key event and on every pass, as the menu's. */
void ui_view_tick(struct ui_view *v, uint32_t now_ms);
/* The next frame is drawn whole: something else drew on the frame buffers. */
void ui_view_repaint(struct ui_view *v);
/* The frame buffer the next frame is drawn into, 0 or 1 (0 with one). */
void ui_view_set_target(struct ui_view *v, unsigned buf);

/* Whether a motion is under way: frames are still needed. */
bool ui_view_animating(const struct ui_view *v);
/* Changes whenever a new frame would differ, the menu's changes included. */
uint32_t ui_view_changes(const struct ui_view *v);

/*
 * A frame. ops: the drawing layer's; g and ops->base draw the screens the
 * menu still draws itself (the key test, the boot logo's picture, the black
 * frame after the key test).
 */
void ui_view_render(struct ui_view *v, const struct ui_draw_ops *ops,
		    const struct s15_geometry *g);

/* ---- the model, for tests and tools ---- */

/* The model as the next frame shows it (rebuilt when the menu changed). */
void ui_view_sync(struct ui_view *v);
/* The selected item's digit, 0 for none. */
unsigned ui_view_selected(const struct ui_view *v);
/* The tab shown, or the tab the screen shown is under. */
enum ui_tab ui_view_tab(const struct ui_view *v);
/* The sheet's digit, 0 for none. */
unsigned ui_view_sheet(const struct ui_view *v);
extern const char *const ui_tab_names[UI_TAB_COUNT];

/* ---- shared by the view's sources (view.c, view_draw.c) ---- */

/* A tween's value at now. */
int32_t ui_tween_at(const struct ui_tween *t, uint32_t now);
/* The hold's bar under way, 0 to 100. */
unsigned ui_view_hold_fill(const struct ui_view *v);
/* The scroll the frame draws, following target (pixels). */
int32_t ui_view_scroll(struct ui_view *v, int target);
/* A frame drawn at the view's time: what its buffer now holds. */
void ui_view_drawn(struct ui_view *v);

#endif /* WAFFLE_UI_VIEW_H */
