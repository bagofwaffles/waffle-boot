/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15.223 - S-15.227: the navigation styles of the boot menu's view: the
 * picker on Display, a change from each style to each other with keys held,
 * and each style's own keys, knobs and rows.
 *
 * What the menu does is read back from the fake environment's records,
 * never from the view's account of it.
 *
 * Requirements: S-15.013, S-15.015, S-15.222.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "waffle/display/display.h"
#include "ui_unit.h"

/* the Install tab's own page */
#define UV_INSTALL (UI_VIEW_SCREENS - 1u)

static uint8_t fb_a[S13C_FRAME_BYTES], fb_b[S13C_FRAME_BYTES];
static struct wb_display disp_a, disp_b;

static void render(struct unit *u, struct wb_display *d)
{
	ui_view_render(&u->v, wb_display_gfx(d), &wb_display_geometry);
}

static void begin(struct unit *u, enum ui_nav nav)
{
	nav_now = (unsigned)nav;
	setup(u, 2);
	start(u);
	render(u, &disp_a);
	later(u, 10);
	render(u, &disp_a);
	nav_now = UI_NAV_TABS;
}

/* The number key d: 1 to 4 are keys beside M1 to M4 (0x0E to 0x11). */
static unsigned num(unsigned d)
{
	return d <= 4u ? 0x0Du + d : digit_key(d);
}

/* The menu's own digits, by the number keys. */
static void digits(struct unit *u, const char *s)
{
	for (; *s != '\0'; s++)
		press(u, num((unsigned)(*s - '0')));
}

/* Main Menu's 2 and Settings' 3 by the menu's digits; Pages' Boot page has
 * its own numbers, so M3 there. */
static void display(struct unit *u)
{
	if (u->m.nav == UI_NAV_PAGES)
		press(u, M3);
	else
		press(u, num(2));
	press(u, num(3));
}

/* Digit d's item shows, and its line is s. */
static bool shows(const struct unit *u, unsigned d, const char *s)
{
	const struct ui_row *r = item(&u->v, d);

	return r != NULL && strcmp(r->text, s) == 0;
}

/* ---- the setting: S-15.223 ------------------------------------------ */

static void test_picker(void)
{
	static struct unit u;

	begin(&u, UI_NAV_TABS);
	digits(&u, "23");
	CHECK(u.m.screen == S15_SCR_DISPLAY && u.v.nitems >= 5u && u.v.row[u.v.item[0]].digit == 1u,
	      "Navigation is Display's first row");
	CHECK(to(&u, 1), "on Navigation");
	CHECK(shows(&u, 1, "Navigation\tTabs"), "its row");
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.r.saves == 0u && u.v.pick == UI_PICK_NONE, "knob 2: nothing");
	press(&u, M4);
	CHECK(u.v.pick == UI_PICK_NAV && u.v.nitems == UI_NAV_COUNT && ui_view_selected(&u.v) == 1u,
	      "the picker, on Tabs");
	CHECK(shows(&u, 1, "Tabs\tIn use") && shows(&u, 2, "Buttons") && shows(&u, 3, "Pages") &&
	      shows(&u, 4, "One knob") && shows(&u, 5, "Unfold"), "its rows");
	/* no preview; back keeps nothing */
	ui_view_turn(&u.v, 1, 2);
	CHECK(ui_view_selected(&u.v) == 3u && u.m.nav == UI_NAV_TABS && u.v.nav == UI_NAV_TABS,
	      "turned: no change");
	press(&u, M1);
	CHECK(u.v.pick == UI_PICK_NONE && u.r.saves == 0u && u.m.screen == S15_SCR_DISPLAY, "back");
	/* the one in force writes nothing */
	press(&u, M4);
	press(&u, M4);
	CHECK(u.v.pick == UI_PICK_NONE && u.r.saves == 0u, "the same: nothing written");
	press(&u, M4);
	ui_view_turn(&u.v, 3, 1);
	press(&u, K2);
	CHECK(u.m.nav == UI_NAV_BUTTONS && u.r.saves == 1u && u.r.saved.nav == UI_NAV_BUTTONS &&
	      u.m.screen == S15_SCR_DISPLAY && u.v.passthrough, "Buttons, saved once, on Display");
}

/* From Display, the keys that put style `to` in force, the last one left
 * down and returned: digit 1 steps, but in Pages it opens the picker, whose
 * rows are on the number keys. */
static unsigned style_keys(struct unit *u, unsigned to_style, unsigned *saves)
{
	*saves = 0;
	while (u->m.nav != UI_NAV_PAGES && (u->m.nav + 1u) % UI_NAV_COUNT != to_style) {
		press(u, num(1));
		(*saves)++;
	}
	(*saves)++;
	if (u->m.nav != UI_NAV_PAGES) {
		key(u, num(1), true);
		return num(1);
	}
	press(u, num(1));
	key(u, num(to_style + 1u), true);
	return num(to_style + 1u);
}

/* From each style to each other, the change made by a key that stays down,
 * with each of the view's keys down as well: Display stays, nothing more is
 * done until a key is let go and pressed again. */
static void test_change(void)
{
	static struct unit u;
	static const unsigned held[] = { M1, M2, M3, M4, K1, K2, K3, K4, D5, D7 };

	for (unsigned from = 0; from < UI_NAV_COUNT; from++)
		for (unsigned target = 0; target < UI_NAV_COUNT; target++) {
			unsigned k, n;

			if (target == from)
				continue;
			begin(&u, (enum ui_nav)from);
			display(&u);
			CHECK(u.m.screen == S15_SCR_DISPLAY, "style %u: Display", from);
			k = style_keys(&u, target, &n);
			CHECK(u.m.nav == target && u.v.nav == target && u.r.saves == n,
			      "%u to %u: style %u, %u saves, not %u", from, target, u.m.nav,
			      u.r.saves, n);
			render(&u, &disp_a);
			later(&u, 6000);
			ui_view_repaint(&u.v);
			render(&u, &disp_a);
			key(&u, k, true);	/* a repeated down */
			later(&u, 1000);
			CHECK(u.m.nav == target && u.r.saves == n &&
			      u.m.screen == S15_SCR_DISPLAY, "held: nothing more");
			key(&u, k, false);
			CHECK(u.m.nav == target && u.m.screen == S15_SCR_DISPLAY, "let go: nothing");
			CHECK(u.v.pick == UI_PICK_NONE && ui_view_sheet(&u.v) == 0u &&
			      u.v.held_key == WB_KEY_NONE, "nothing left of the last style");
		}
	/* a view key down since the start, then through a change of style */
	for (unsigned from = 0; from < UI_NAV_COUNT; from++)
		for (size_t i = 0; i < sizeof held / sizeof held[0]; i++) {
			const unsigned target = (from + 1u) % UI_NAV_COUNT;
			uint8_t down[(S15_NKEYS + 7u) / 8u];
			unsigned k, n;

			if (from == UI_NAV_PAGES && held[i] == M3)
				continue;	/* the way to Display there */
			memset(down, 0, sizeof down);
			down[held[i] / 8u] = (uint8_t)(1u << (held[i] % 8u));
			nav_now = from;
			setup(&u, 0);
			nav_now = UI_NAV_TABS;
			ui_view_keys_down(&u.v, down);
			start(&u);
			display(&u);
			k = style_keys(&u, target, &n);
			key(&u, k, false);
			CHECK(u.m.nav == target && u.r.saves == 1u, "style %u", from);
			key(&u, held[i], true);
			later(&u, 6000);
			key(&u, held[i], false);
			CHECK(u.m.screen == S15_SCR_DISPLAY && u.r.saves == 1u && u.r.clears == 0u &&
			      u.m.armed == S15_ARM_NONE, "style %u, 0x%02x held: nothing", from,
			      held[i]);
		}
	/* in Buttons, M1 and knob 1's click are digit 1: held across the change */
	for (unsigned i = 0; i < 2u; i++) {
		const unsigned k = i == 0u ? M1 : K1;

		begin(&u, UI_NAV_BUTTONS);
		digits(&u, "23");
		key(&u, k, true);
		CHECK(u.m.nav == UI_NAV_PAGES && u.r.saves == 1u, "0x%02x: Pages", k);
		key(&u, k, true);
		later(&u, 6000);
		key(&u, k, false);
		CHECK(u.m.screen == S15_SCR_DISPLAY && u.r.saves == 1u, "0x%02x held: nothing more", k);
	}
}

/* ---- Buttons: S-15.224 ----------------------------------------------- */

static void same_look(struct unit *u, const char *what)
{
	static struct unit c;

	render(u, &disp_a);
	c = *u;
	wire(&c);
	c.m.nav = UI_NAV_TABS;		/* the console look without the style's colors */
	s15_menu_render(&c.m, &wb_display_geometry, wb_display_gfx(&disp_b)->base);
	CHECK(memcmp(fb_a, fb_b, sizeof fb_a) == 0, "%s: not the console look", what);
}

static void test_buttons(void)
{
	static struct unit u;
	uint8_t down[(S15_NKEYS + 7u) / 8u];

	for (unsigned s = 0; s < UI_SCHEME_COUNT; s++) {
		begin(&u, UI_NAV_BUTTONS);
		u.m.scheme = (uint8_t)s;
		u.m.changes++;
		CHECK(u.v.passthrough, "the menu draws");
		if (s <= UI_SCHEME_MONO) {
			same_look(&u, "Main");
			digits(&u, "5");
			same_look(&u, "System");
			key(&u, D7, true);
			later(&u, 2000);
			same_look(&u, "a hold under way");
			key(&u, D7, false);
			press(&u, num(1));
			CHECK(u.m.keytest, "Key test");
			same_look(&u, "the key test");
		} else {
			const struct ui_palette *p = ui_palette((enum ui_scheme)s);
			unsigned bg = 0, acc = 0, other = 0;

			render(&u, &disp_a);
			for (size_t i = 0; i < sizeof fb_a; i += 2u) {
				const uint16_t c = (uint16_t)(fb_a[i] << 8 | fb_a[i + 1u]);

				bg += c == p->bg;
				acc += c == p->acc;
				other += c == 0xFFFFu && p->text != 0xFFFFu && p->bg != 0xFFFFu &&
					 p->ink != 0xFFFFu && p->panel != 0xFFFFu;
			}
			CHECK(bg > 20000u && acc > 3000u && other == 0u,
			      "scheme %u: %u of its ground, %u of its accent", s, bg, acc);
		}
	}
	/* M1 to M4 and the clicks are digits 1 to 4; a turn does nothing */
	for (unsigned k = 0; k < 2u; k++) {
		begin(&u, UI_NAV_BUTTONS);
		ui_view_turn(&u.v, 1, 3);
		ui_view_turn(&u.v, 2, -1);
		CHECK(u.m.screen == S15_SCR_MAIN, "turns: nothing");
		press(&u, (k == 0u ? M1 : K1) + 1u);
		CHECK(u.m.screen == S15_SCR_SETTINGS, "2: Settings");
		press(&u, (k == 0u ? M1 : K1) + 2u);
		CHECK(u.m.screen == S15_SCR_DISPLAY, "3: Display");
		press(&u, D8);
		press(&u, D8);
		press(&u, (k == 0u ? M1 : K1) + 3u);
		CHECK(u.m.screen == S15_SCR_INFO, "4: Device Info");
		press(&u, D8);
		press(&u, D6);
		CHECK(u.m.screen == S15_SCR_OS_FILES && u.v.passthrough, "6: the menu's OS files");
	}
	/* a hold by an M key (digit 2: an OS file's Install), and none by a click */
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_OS_FILE, "a file");
	key(&u, K2, true);
	CHECK(u.m.armed == S15_ARM_NONE, "a click starts no hold");
	key(&u, K2, false);
	key(&u, M2, true);
	CHECK(u.m.armed != S15_ARM_NONE, "M2 held");
	later(&u, 4900);
	key(&u, M2, false);
	later(&u, 1000);
	CHECK(u.r.osw == 0u && u.m.armed == S15_ARM_NONE, "let go early");
	key(&u, M2, true);
	later(&u, 5000);
	CHECK(u.r.osw == 1u, "held 5 s: installed");
	/* keys down at the start wait for their release (S-15.013) */
	nav_now = UI_NAV_BUTTONS;
	setup(&u, 0);
	nav_now = UI_NAV_TABS;
	memset(down, 0, sizeof down);
	down[M2 / 8] = (uint8_t)(down[M2 / 8] | 1u << (M2 % 8));
	down[K4 / 8] = (uint8_t)(down[K4 / 8] | 1u << (K4 % 8));
	ui_view_keys_down(&u.v, down);
	start(&u);
	key(&u, M2, true);
	key(&u, M2, false);
	key(&u, K4, false);
	CHECK(u.m.screen == S15_SCR_MAIN, "down at the start: nothing");
	press(&u, M2);
	CHECK(u.m.screen == S15_SCR_SETTINGS, "then as any key");
}

static struct {
	unsigned n, key[4];
	bool down[4];
} sent;

static void emit(void *ctx, unsigned key_no, bool down)
{
	struct unit *u = ctx;

	if (sent.n < 4u) {
		sent.key[sent.n] = key_no;
		sent.down[sent.n] = down;
	}
	sent.n++;
	s15_menu_event(&u->m, key_no, down);
}

/* Its keys go the view's way, so that a selection shown has them too. */
static void test_buttons_emit(void)
{
	static struct unit u;

	begin(&u, UI_NAV_BUTTONS);
	ui_view_set_emit(&u.v, emit, &u);
	memset(&sent, 0, sizeof sent);
	press(&u, M2);
	CHECK(sent.n == 2u && sent.key[0] == M2 && sent.down[0] && sent.key[1] == M2 && !sent.down[1],
	      "M2 sent down and up: %u", sent.n);
	CHECK(u.m.screen == S15_SCR_SETTINGS, "and acted on");
}

/* ---- what every style owes the menu: S-15.223 ----------------------- */

/* The control that chooses the item of digit d where u stands, the knobs
 * turned to it first; knob: the one used. WB_KEY_NONE when no row has it. */
static unsigned control(struct unit *u, unsigned d, unsigned knob)
{
	const struct ui_row *r = item(&u->v, d);
	unsigned click = K1 + knob - 1u;

	if (r == NULL)
		return WB_KEY_NONE;
	if (u->m.nav == UI_NAV_PAGES)
		return num(r->key);
	if (u->m.nav == UI_NAV_UNFOLD) {	/* knob 2 moves, any clicks */
		click = K1 + knob - 1u;
		knob = 2;
	}
	/* a detent at a time: over rows that are no item it only scrolls */
	for (unsigned i = 0; i < 80u && (ui_view_selected(&u->v) != d || u->v.scroll_free); i++) {
		const struct ui_row *at = &u->v.row[u->v.item[u->v.sel]];

		ui_view_turn(&u->v, knob, item(&u->v, d) >= at ? 1 : -1);
		render(u, &disp_a);
	}
	CHECK(ui_view_selected(&u->v) == d, "knob %u to digit %u", knob, d);
	return click;
}

/* Whether the menu has an item a hidden row or a tab stands for. */
static bool by_tab(const struct unit *u, unsigned d)
{
	if (u->v.page == UV_INSTALL)
		return d != 1u;
	return u->m.screen == S15_SCR_MAIN && (d == 1u || d == 2u || d == 5u || d == 6u);
}

/* A screen of the menu's unfolded in its page. */
static bool unfolded(const struct unit *u)
{
	return u->v.page != (unsigned)u->m.screen && u->v.page != UV_INSTALL &&
	       u->v.pick == UI_PICK_NONE;
}

/* The screen a unit is on: the menu's, or the view's own page. */
static unsigned at_screen(const struct unit *u)
{
	return unfolded(u) ? (unsigned)u->m.screen : u->v.page;
}

/* One screen: every digit of the menu's has its row, and the row's control
 * does to the menu what the digit does. */
static void check_screen(struct unit *u)
{
	static struct unit a, b;

	ui_view_sync(&u->v);
	render(u, &disp_a);
	CHECK(u->v.nrows <= UI_VIEW_ROWS && (u->v.nitems == 0u || u->v.sel < u->v.nitems),
	      "screen %d: the selection", (int)u->m.screen);
	for (unsigned i = 0; i < u->v.nrows; i++)
		CHECK(strstr(u->v.row[i].text, "hold to select") == NULL &&
		      strchr(u->v.row[i].text, '`') == NULL, "screen %d: \"%s\"", (int)u->m.screen,
		      u->v.row[i].text);
	if (u->v.pick != UI_PICK_NONE || u->v.no_keys)
		return;
	for (unsigned d = 1; d <= 8u; d++) {
		unsigned k;

		if (!console_item(&u->m, d) || by_tab(u, d) || (d == 8u && u->v.top))
			continue;
		a = *u;
		wire(&a);
		k = control(&a, unfolded(&a) ? d | UI_VIEW_KID : d, 1u + d % 4u);
		CHECK(k != WB_KEY_NONE, "style %u screen %d: digit %u has no row", u->m.nav,
		      (int)u->m.screen, d);
		if (k == WB_KEY_NONE || (u->m.screen == S15_SCR_DISPLAY && (d == 1u || d == 3u)))
			continue;	/* the pickers */
		b = *u;
		wire(&b);
		s15_menu_event(&b.m, num(d), true);
		key(&a, k, true);
		CHECK(a.m.screen == b.m.screen && a.m.armed == b.m.armed &&
		      a.r.saves == b.r.saves && a.r.option_off == b.r.option_off,
		      "style %u screen %d digit %u: screen %d armed %d, the menu %d %d", u->m.nav,
		      (int)u->m.screen, d, (int)a.m.screen, (int)a.m.armed, (int)b.m.screen,
		      (int)b.m.armed);
		s15_menu_event(&b.m, num(d), false);
		key(&a, k, false);
		CHECK(a.m.screen == b.m.screen && a.m.armed == S15_ARM_NONE &&
		      ui_view_sheet(&a.v) == 0u, "digit %u let go: screen %d, the menu %d", d,
		      (int)a.m.screen, (int)b.m.screen);
	}
}

static bool walked[UI_VIEW_SCREENS];

/* Every screen below this one, by its rows. */
static void walk(const struct unit *from, unsigned depth)
{
	struct unit *u = malloc(sizeof *u);
	const unsigned page = at_screen(from);

	if (u == NULL || walked[page % UI_VIEW_SCREENS]) {
		free(u);
		return;
	}
	*u = *from;
	wire(u);
	check_screen(u);
	walked[page % UI_VIEW_SCREENS] = true;
	for (unsigned i = 0; depth != 0u && i < from->v.nitems; i++) {
		const struct ui_row *r = &from->v.row[from->v.item[i]];
		unsigned k;

		*u = *from;
		wire(u);
		if (r->value == UI_VAL_HOLD || r->digit == 8u)
			continue;
		k = control(u, r->digit, 1);
		if (k == WB_KEY_NONE)
			continue;
		press(u, k);
		later(u, 20);
		if (!u->v.passthrough && u->m.nav == from->m.nav)
			walk(u, depth - 1u);
	}
	free(u);
}

/* The screens reached from the four pages, developer mode on or off. */
static void test_walk(void)
{
	static struct unit u;
	static const unsigned want[] = {
		S15_SCR_MAIN, UV_INSTALL, S15_SCR_SETTINGS, S15_SCR_SYSTEM, S15_SCR_PACKS,
		S15_SCR_INFO, S15_SCR_INFO2, S15_SCR_BATTERY, S15_SCR_FORMAT, S15_SCR_FACTORY,
		S15_SCR_UPGRADE, S15_SCR_OPTION, S15_SCR_DISPLAY, S15_SCR_POWER, S15_SCR_LOGO,
		S15_SCR_KEY, S15_SCR_OS_FILE, S15_SCR_STARTING,
	};

	for (unsigned nav = UI_NAV_PAGES; nav <= UI_NAV_UNFOLD; nav++) {
		memset(walked, 0, sizeof walked);
		for (unsigned t = 0; t < 4u; t++) {
			begin(&u, (enum ui_nav)nav);
			press(&u, M1 + t);
			CHECK(u.v.top && (unsigned)ui_view_tab(&u.v) == t, "style %u: M%u", nav,
			      t + 1u);
			walk(&u, 4);
		}
		for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
			CHECK(walked[want[i]] ||	/* its rows are the file's */
			      (nav == UI_NAV_UNFOLD && want[i] == S15_SCR_OS_FILE), "style %u: screen %u not reached", nav, want[i]);
	}
}

/* A hold in a style: the control c on the item of digit 7 of System; let go,
 * another key, a click and a turn end it with nothing done, and 5 s of it
 * run it once. */
static void test_holds(void)
{
	static struct unit u, c;
	static const unsigned other[] = { M1, M3, K1, K4, D5, D8, 0x0E, 0x37 };

	for (unsigned nav = UI_NAV_PAGES; nav <= UI_NAV_UNFOLD; nav++) {
		unsigned k;

		begin(&u, (enum ui_nav)nav);
		press(&u, M4);
		k = control(&u, 7, 2);
		key(&u, k, true);
		CHECK(u.m.armed == S15_ARM_RESET && ui_view_sheet(&u.v) == 7u, "style %u: armed", nav);
		later(&u, 2000);
		render(&u, &disp_a);
		for (size_t i = 0; i < sizeof other / sizeof other[0]; i++) {
			if (other[i] == k)
				continue;
			c = u;
			wire(&c);
			key(&c, other[i], true);
			CHECK(c.m.armed == S15_ARM_NONE && ui_view_sheet(&c.v) == 0u &&
			      c.m.screen == S15_SCR_SYSTEM && ui_view_tab(&c.v) == UI_TAB_SYSTEM,
			      "style %u: 0x%02x ends it", nav, other[i]);
			later(&c, 6000);
			key(&c, other[i], false);
			key(&c, k, false);
			CHECK(c.r.clears == 0u && c.m.screen == S15_SCR_SYSTEM, "and that is all");
		}
		for (unsigned n = 1; n <= 4u; n++) {
			c = u;
			wire(&c);
			ui_view_turn(&c.v, n, n == 2u ? -1 : 1);
			CHECK(c.m.armed == S15_ARM_NONE && ui_view_sheet(&c.v) == 0u &&
			      ui_view_selected(&c.v) == ui_view_selected(&u.v),
			      "style %u: knob %u ends it", nav, n);
			later(&c, 6000);
			CHECK(c.r.clears == 0u, "and that is all");
		}
		c = u;
		wire(&c);
		later(&c, 2900);
		CHECK(c.r.clears == 0u && c.m.armed != S15_ARM_NONE, "4.9 s");
		key(&c, k, false);
		later(&c, 500);
		CHECK(c.r.clears == 0u && c.m.armed == S15_ARM_NONE, "let go");
		c = u;
		wire(&c);
		later(&c, 3000);
		CHECK(c.r.clears == 1u && c.m.screen == S15_SCR_RESULT, "style %u: 5 s", nav);
		later(&c, 6000);
		render(&c, &disp_a);
		key(&c, k, false);
		CHECK(c.r.clears == 1u && c.m.screen == S15_SCR_RESULT, "once");
	}
}

/* S-15.061, S-15.094: System's 2 and the developer menu's 5 in every style:
 * a click does nothing, the control or the number key held 5 s runs it. */
static void test_dev_holds(void)
{
	static struct unit u, c;

	for (unsigned nav = UI_NAV_TABS; nav < UI_NAV_COUNT; nav++) {
		if (nav == UI_NAV_BUTTONS)
			continue;	/* the menu's own keys */
		for (unsigned w = 0; w < 2u; w++) {
			const unsigned d = w == 0u ? 2u : 5u;
			const enum s15_screen at = w == 0u ? S15_SCR_SYSTEM : S15_SCR_FACTORY;
			const unsigned knob = nav == UI_NAV_TABS ? 1u : 2u;
			unsigned page, in;

			begin(&u, (enum ui_nav)nav);
			(void)s15_menu_goto(&u.m, at == S15_SCR_SYSTEM ? at : S15_SCR_MAIN);
			ui_view_sync(&u.v);
			if (w != 0u)
				press(&u, control(&u, 3, knob));
			CHECK(u.m.screen == at, "style %u: screen %d", nav, (int)u.m.screen);
			in = unfolded(&u) ? UI_VIEW_KID | d : d;
			page = u.v.page;
			for (unsigned num_key = 0; num_key < 2u; num_key++) {
				unsigned k;

				c = u;
				wire(&c);
				k = num_key != 0u ? num(d) : control(&c, in, knob);
				CHECK(item(&c.v, in) != NULL && item(&c.v, in)->value == UI_VAL_HOLD,
				      "style %u digit %u: named a hold", nav, d);
				press(&c, k);
				CHECK(c.m.armed == S15_ARM_NONE && c.r.osw + c.r.volcal == 0u,
				      "style %u digit %u: no click runs it", nav, d);
				key(&c, k, true);
				CHECK(c.m.armed != S15_ARM_NONE && ui_view_sheet(&c.v) == in &&
				      c.v.page == page, "style %u digit %u: its sheet", nav, d);
				later(&c, S15_HOLD_MS - 1u);
				CHECK(c.r.osw + c.r.volcal == 0u && c.v.page == page, "not yet");
				later(&c, 1);
				key(&c, k, false);
				render(&c, &disp_a);
				CHECK(c.r.volcal == (w == 0u ? 1u : 0u) && c.r.osw == w &&
				      ui_view_sheet(&c.v) == 0u &&
				      c.m.screen == (w == 0u ? S15_SCR_RESULT : S15_SCR_FACTORY),
				      "style %u digit %u: run", nav, d);
			}
		}
	}
}

/* The upgrade's selection, keyed as the board routes keys to it: the view's
 * through emit(), the number keys beside it. */
static struct s15_select sel;
static struct s15_select_info sel_info;
static struct unit sel_u;

static void sel_emit(void *c, unsigned k, bool down)
{
	(void)c;
	s15_select_key(&sel, k, down, sel_u.now);
	s15_up_select(&sel_u.m, &sel_info, &sel, sel_u.now);
}

static void sel_key(struct unit *u, unsigned k, bool down)
{
	if (!ui_view_takes(&u->v, k))
		sel_emit(NULL, k, down);
	key(u, k, down);
	render(u, &disp_a);
}

static void test_select(void)
{
	struct unit *u = &sel_u;

	for (unsigned i = 0; i < S15_STEP_COUNT; i++) {
		sel_info.row[i].kind = S15_ROW_PICK;
		sel_info.row[i].installed = "1.0.0";
		sel_info.row[i].package = "1.0.1";
	}
	sel_info.slot = 1;
	sel_info.valid = true;
	for (unsigned nav = UI_NAV_PAGES; nav <= UI_NAV_UNFOLD; nav++) {
		unsigned k;

		begin(u, (enum ui_nav)nav);
		press(u, M2);
		press(u, control(u, 1, 1));
		CHECK(u->m.screen == S15_SCR_UPGRADE, "style %u: upgrade", nav);
		s15_up_released(&u->m, 1000);
		s15_up_tick(&u->m, 3000);
		s15_up_phase(&u->m, S15_PH_EXTRACT_FIRMWARE);
		s15_select_open(&sel, &wb_device_opxy, 0x3Fu, NULL, u->now);
		s15_up_select(&u->m, &sel_info, &sel, u->now);
		ui_view_set_emit(&u->v, sel_emit, NULL);
		ui_view_set_select(&u->v, &sel);
		render(u, &disp_a);
		for (unsigned d = 2; d <= 7u; d++) {
			CHECK(item(&u->v, d) != NULL && item(&u->v, d)->value == UI_VAL_PICK,
			      "style %u: row %u a pick", nav, d);
			k = control(u, d, 1);
			sel_key(u, k, true);
			sel_key(u, k, false);
			CHECK(item(&u->v, d) != NULL && item(&u->v, d)->on, "style %u: %u picked",
			      nav, d);
		}
		k = control(u, 1, 3);
		sel_key(u, k, true);
		CHECK(sel.holding && ui_view_sheet(&u->v) == 1u, "style %u: Install held", nav);
		u->now += 3000;
		sel_key(u, k, false);
		CHECK(s15_select_tick(&sel, u->now) == S15_SELECT_WAIT && !sel.holding &&
		      ui_view_sheet(&u->v) == 0u, "style %u: let go", nav);
		sel_key(u, k, true);
		u->now += S15_HOLD_MS;
		CHECK(s15_select_tick(&sel, u->now) == S15_SELECT_INSTALL, "style %u: held", nav);
		sel_key(u, k, false);
	}
}

/* ---- Pages: S-15.225 -------------------------------------------------- */

static void test_pages_boot(void)
{
	static struct unit u, c;
	static const unsigned files[] = { 0, 2, 3, 4, 7 };

	for (size_t i = 0; i < sizeof files / sizeof files[0]; i++)
		for (unsigned dev = 0; dev < 2u; dev++) {
			const unsigned n = files[i], shown = n > 4u ? 3u : n;

			nav_now = UI_NAV_PAGES;
			setup(&u, 0);
			nav_now = UI_NAV_TABS;
			u.r.files = n;
			u.r.no_files = n == 0u;
			u.boot.settings.dev_mode = dev != 0u;
			start(&u);
			render(&u, &disp_a);
			later(&u, 10);
			render(&u, &disp_a);
			CHECK(u.v.nitems == 2u + dev + shown + (n > 4u ? 1u : 0u),
			      "%u files, developer mode %u: %u rows", n, dev, u.v.nitems);
			for (unsigned d = 1; d <= 8u; d++) {
				enum s15_screen want = S15_SCR_MAIN;

				if (d == 1u)
					want = S15_SCR_STARTING;
				else if (d == 2u)
					want = S15_SCR_INFO;
				else if (d == 3u)
					want = dev != 0u ? S15_SCR_FACTORY : S15_SCR_MAIN;
				else if (d - 4u < shown)
					want = S15_SCR_OS_FILE;
				else if (d == 7u && n > 4u)
					want = S15_SCR_OS_FILES;
				c = u;
				wire(&c);
				press(&c, num(d));
				CHECK(c.m.screen == want, "%u files, developer mode %u, key %u: screen %d",
				      n, dev, d, (int)c.m.screen);
				if (want == S15_SCR_OS_FILE)
					CHECK(c.m.osf_at == d - 4u, "its file");
			}
		}
}

/* The M keys: the lit one goes back up, another to its page; a click does
 * nothing, a turn only scrolls. */
static void test_pages_keys(void)
{
	static struct unit u;

	begin(&u, UI_NAV_PAGES);
	press(&u, M3);
	press(&u, num(3));
	CHECK(u.m.screen == S15_SCR_DISPLAY, "Display");
	press(&u, num(6));
	CHECK(u.m.screen == S15_SCR_LOGO, "the logo's screen");
	press(&u, M3);
	CHECK(u.m.screen == S15_SCR_SETTINGS, "the lit page: all the way up");
	press(&u, num(3));
	press(&u, M4);
	CHECK(u.m.screen == S15_SCR_SYSTEM, "another: its page");
	press(&u, M2);
	press(&u, num(1));
	CHECK(u.m.screen == S15_SCR_UPGRADE, "Install");
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_MAIN && ui_view_tab(&u.v) == UI_TAB_BOOT, "Boot");
	press(&u, K1);
	press(&u, K3);
	ui_view_turn(&u.v, 2, 1);
	ui_view_turn(&u.v, 1, 3);
	CHECK(u.m.screen == S15_SCR_MAIN && u.r.saves == 0u, "clicks and turns: nothing");
	/* a screen to answer: its own tab's key cancels, no other leaves it */
	press(&u, num(2));
	CHECK(s15_menu_approve_open(&u.m), "a computer asks");
	ui_view_sync(&u.v);
	render(&u, &disp_a);
	press(&u, M3);
	CHECK(u.m.screen == S15_SCR_APPROVE, "M3: still asked");
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_INFO, "M1: canceled");
	/* an install under way: no way back */
	s15_up_run_start(&u.m, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&u.m, S15_STEP_OS);
	ui_view_sync(&u.v);
	render(&u, &disp_a);
	CHECK(!u.v.has_back && u.v.nitems == 0u, "no Back while it runs");
	press(&u, M2);
	press(&u, M1);
	press(&u, D8);
	CHECK(u.m.screen == S15_SCR_UPGRADE && u.m.activity == S15_ACT_RUN, "and no key leaves");
}

/* ---- One knob: S-15.226 ---------------------------------------------- */

static void test_knob(void)
{
	static struct unit u, c;
	unsigned was;

	begin(&u, UI_NAV_KNOB);
	CHECK(!u.v.rail && ui_view_selected(&u.v) == 7u, "opens on Continue to OS");
	/* any knob: to the back row, onto the sections, to System and in */
	ui_view_turn(&u.v, 3, -9);
	CHECK(u.v.sel == 0u && u.v.row[u.v.item[0]].back &&
	      strcmp(u.v.row[u.v.item[0]].text, "< Back") == 0, "the back row is the first");
	press(&u, K4);
	CHECK(u.v.rail && u.m.screen == S15_SCR_MAIN, "it leads to the sections");
	ui_view_turn(&u.v, 1, 1);
	ui_view_turn(&u.v, 4, 9);
	CHECK(u.v.rail && ui_view_tab(&u.v) == UI_TAB_SYSTEM, "a turn is the next section");
	render(&u, &disp_a);
	c = u;
	wire(&c);
	/* System's first item is one a click would open */
	press(&u, K2);
	CHECK(!u.v.rail && u.m.screen == S15_SCR_SYSTEM && u.v.sel == 1u, "a click goes in, no more");
	press(&c, M3);
	CHECK(!c.v.rail && c.m.screen == S15_SCR_SETTINGS && c.v.sel == 1u, "an M key: its section");
	/* a lower screen's back is the menu's, and lands on the row it left */
	(void)control(&c, 3, 2);
	press(&c, K1);
	CHECK(c.m.screen == S15_SCR_DISPLAY && c.v.sel == 1u, "Display");
	(void)control(&c, 8, 1);
	press(&c, K3);
	CHECK(c.m.screen == S15_SCR_SETTINGS && ui_view_selected(&c.v) == 3u && !c.v.rail,
	      "back on Display's row");
	/* a turn flips no switch */
	(void)control(&c, 1, 1);
	{
		const unsigned saves = c.r.saves;

		ui_view_turn(&c.v, 2, 1);
		ui_view_turn(&c.v, 2, -1);
		CHECK(c.r.saves == saves, "no switch by a turn");
		press(&c, K2);
		CHECK(c.r.saves == saves + 1u, "a click flips it");
	}
	/* the scheme picker: a turn shows, a click keeps, back restores */
	press(&c, M3);
	press(&c, num(3));
	(void)control(&c, 3, 1);
	was = c.m.scheme;
	press(&c, K1);
	CHECK(c.v.pick == UI_PICK_SCHEME, "the picker");
	ui_view_turn(&c.v, 1, 2);
	CHECK((unsigned)c.v.scheme == was + 2u && c.m.scheme == was, "shown, not kept");
	ui_view_turn(&c.v, 1, -20);
	CHECK((unsigned)c.v.scheme == was, "Back shows the one kept");
	press(&c, K1);
	CHECK(c.v.pick == UI_PICK_NONE && c.m.scheme == was && c.m.screen == S15_SCR_DISPLAY, "back");
	press(&c, K1);
	ui_view_turn(&c.v, 1, 2);
	press(&c, K2);
	CHECK(c.v.pick == UI_PICK_NONE && c.m.scheme == was + 2u, "kept");
	/* an install under way: nothing to choose */
	s15_up_run_start(&u.m, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&u.m, S15_STEP_OS);
	ui_view_sync(&u.v);
	CHECK(u.v.nitems == 0u, "no Back while it runs");
	press(&u, K1);
	press(&u, M1);
	ui_view_turn(&u.v, 1, 1);
	CHECK(u.m.activity == S15_ACT_RUN && !u.v.rail, "and nothing leaves it");
}

/* ---- Unfold: S-15.227 ------------------------------------------------ */

#define KID UI_VIEW_KID

/* Knob 2 to the row of that digit, by detents. */
static void row(struct unit *u, unsigned d)
{
	CHECK(control(u, d, 2) != WB_KEY_NONE, "a row of 0x%02x", d);
}

static void test_unfold(void)
{
	static struct unit u, c;
	unsigned saves;

	begin(&u, UI_NAV_UNFOLD);
	/* knob 1 turns the tabs and stops at both ends */
	ui_view_turn(&u.v, 1, -1);
	CHECK(ui_view_tab(&u.v) == UI_TAB_BOOT && ui_view_selected(&u.v) == 7u, "Boot");
	ui_view_turn(&u.v, 1, 2);
	CHECK(u.m.screen == S15_SCR_SETTINGS && u.v.sel == 0u, "Settings, its first row");
	/* Display opens in place, and closes again */
	row(&u, 3);
	press(&u, K1);
	render(&u, &disp_a);
	CHECK(u.m.screen == S15_SCR_DISPLAY && unfolded(&u) && u.v.top &&
	      ui_view_selected(&u.v) == 3u, "Display open, its row kept");
	CHECK(item(&u.v, KID | 1u) != NULL && item(&u.v, KID | 7u) != NULL && item(&u.v, 4) != NULL &&
	      item(&u.v, 5) != NULL, "between the page's rows");
	c = u;
	wire(&c);
	press(&c, K2);
	CHECK(c.m.screen == S15_SCR_SETTINGS && item(&c.v, KID | 1u) == NULL, "closed");
	/* one at a time */
	c = u;
	wire(&c);
	row(&c, 4);
	press(&c, K3);
	CHECK(c.m.screen == S15_SCR_POWER && unfolded(&c) && ui_view_selected(&c.v) == 4u &&
	      item(&c.v, KID | 3u) == NULL, "Power open, Display closed");
	/* a row of the page with Display open: one save, and it stays open */
	c = u;
	wire(&c);
	row(&c, 7);
	saves = c.r.saves;
	press(&c, K1);
	CHECK(c.r.saves == saves + 1u && !c.m.host_link && c.m.screen == S15_SCR_DISPLAY &&
	      unfolded(&c) && ui_view_selected(&c.v) == 7u, "Host link off, Display still open");
	ui_view_turn(&c.v, 3, 1);
	CHECK(c.r.saves == saves + 2u && c.m.host_link, "a turn: on, at once");
	ui_view_turn(&c.v, 3, 1);
	CHECK(c.r.saves == saves + 2u, "on already");
	/* a number key is the open screen's; 8 closes it */
	c = u;
	wire(&c);
	row(&c, KID | 5u);
	press(&c, D8);
	CHECK(c.m.screen == S15_SCR_SETTINGS && ui_view_selected(&c.v) == 3u, "8: closed, its row");
	/* a tab turned with it open */
	c = u;
	wire(&c);
	ui_view_turn(&c.v, 1, 1);
	CHECK(c.m.screen == S15_SCR_SYSTEM && c.v.sel == 0u, "System");
	press(&c, M3);
	CHECK(c.m.screen == S15_SCR_SETTINGS && !unfolded(&c), "back: nothing open");
	/* a screen below an open one and back to its row */
	c = u;
	wire(&c);
	row(&c, KID | 6u);
	press(&c, K2);
	CHECK(c.m.screen == S15_SCR_LOGO && !c.v.top && item(&c.v, 8) != NULL, "the logo's screen");
	row(&c, 8);
	press(&c, K2);
	CHECK(c.m.screen == S15_SCR_DISPLAY && unfolded(&c) &&
	      ui_view_selected(&c.v) == (KID | 6u), "back on its row");
	press(&c, K2);
	press(&c, M1);
	CHECK(c.m.screen == S15_SCR_MAIN && ui_view_tab(&c.v) == UI_TAB_BOOT, "M1 from below");
	/* protected writes: a turn never turns it on, a click opens its hold */
	c = u;
	wire(&c);
	row(&c, 2);
	ui_view_turn(&c.v, 3, 1);
	CHECK(c.m.screen == S15_SCR_DISPLAY && !c.m.option_on, "no turn on");
	press(&c, K4);
	CHECK(c.m.screen == S15_SCR_OPTION && !c.m.option_on, "its screen");
	(void)control(&c, 2, 2);
	key(&c, K2, true);
	later(&c, 4900);
	CHECK(!c.m.option_on, "not before 5 s");
	later(&c, 200);
	key(&c, K2, false);
	CHECK(c.m.option_on, "held");
	while (c.m.screen != S15_SCR_SETTINGS && c.m.screen != S15_SCR_MAIN)
		press(&c, D8);
	row(&c, 2);
	ui_view_turn(&c.v, 4, -1);
	CHECK(!c.m.option_on && c.r.option_off == 1u, "a turn turns it off");
	/* the style taken while Display shows */
	begin(&u, UI_NAV_TABS);
	digits(&u, "23");
	CHECK(s15_menu_opt_set(&u.m, S15_OPT_NAV, UI_NAV_UNFOLD), "taken");
	ui_view_sync(&u.v);
	render(&u, &disp_a);
	CHECK(u.m.nav == UI_NAV_UNFOLD && u.m.screen == S15_SCR_DISPLAY && unfolded(&u) &&
	      ui_view_selected(&u.v) == (KID | 1u), "in place, on Navigation");
}

/* A setting turned is saved once, whichever way it is left. */
static void test_unfold_values(void)
{
	static struct unit u, c;
	unsigned saves;

	begin(&u, UI_NAV_UNFOLD);
	press(&u, M3);
	row(&u, 3);
	press(&u, K1);
	render(&u, &disp_a);
	row(&u, KID | 3u);
	saves = u.r.saves;
	for (unsigned i = 0; i < 6u; i++) {
		ui_view_turn(&u.v, 3, 1);
		later(&u, 100);
	}
	CHECK(u.r.saves == saves && u.v.scheme == (enum ui_scheme)(u.m.scheme + 6u), "shown only");
	for (unsigned way = 0; way < 8u; way++) {
		const unsigned want = u.m.scheme + 6u;

		c = u;
		wire(&c);
		switch (way) {
		case 0: later(&c, 599); CHECK(c.r.saves == saves, "699 ms"); later(&c, 1); break;
		case 1: press(&c, K3); break;
		case 2: ui_view_turn(&c.v, 2, 1); break;
		case 3: ui_view_turn(&c.v, 1, 1); break;
		case 4: press(&c, M1); break;
		case 5: press(&c, 0x37); break;
		case 6: press(&c, D8); break;
		default: ui_view_turn(&c.v, 2, -9); break;
		}
		CHECK(c.r.saves == saves + 1u && c.m.scheme == want &&
		      c.v.scheme == (enum ui_scheme)want, "way %u: %u saves, scheme %u", way,
		      c.r.saves - saves, c.m.scheme);
		later(&c, 5000);
		CHECK(c.r.saves == saves + 1u, "way %u: once", way);
	}
	/* back where it was: nothing to save */
	ui_view_turn(&u.v, 4, -6);
	later(&u, 5000);
	CHECK(u.r.saves == saves, "turned back");
	/* the navigation style: by a click alone */
	row(&u, KID | 1u);
	ui_view_turn(&u.v, 3, -4);
	later(&u, 5000);
	CHECK(u.r.saves == saves && u.m.nav == UI_NAV_UNFOLD, "no time takes it");
	c = u;
	wire(&c);
	ui_view_turn(&c.v, 2, 1);
	later(&c, 5000);
	CHECK(c.r.saves == saves && c.m.nav == UI_NAV_UNFOLD, "left: dropped");
	press(&u, K3);
	CHECK(u.r.saves == saves + 1u && u.m.nav == UI_NAV_TABS && u.m.screen == S15_SCR_DISPLAY,
	      "a click takes it");
	/* a page's setting with a screen open: one save, still open */
	begin(&u, UI_NAV_UNFOLD);
	press(&u, M3);
	row(&u, 4);
	press(&u, K1);
	render(&u, &disp_a);
	row(&u, 5);
	saves = u.r.saves;
	{
		const bool was = u.m.mtp_macos;

		ui_view_turn(&u.v, 3, was ? -1 : 1);
		ui_view_turn(&u.v, 3, was ? 1 : -1);
		ui_view_turn(&u.v, 3, was ? -1 : 1);
		CHECK(u.r.saves == saves || u.m.mtp_macos != was, "MTP target turned");
		later(&u, 700);
		later(&u, 700);
		CHECK(u.r.saves <= saves + 1u && u.m.screen == S15_SCR_POWER && unfolded(&u) &&
		      ui_view_selected(&u.v) == 5u, "once, Power still open");
	}
}

static enum s15_once e_once(void *c, struct s15_os_file *f)
{
	(void)c;
	(void)f;
	return S15_ONCE_STARTED;
}

/* An OS file's actions in its row, its own screen never seen. */
static void test_unfold_files(void)
{
	static struct unit u, c;

	begin(&u, UI_NAV_UNFOLD);
	row(&u, UI_VIEW_FILE + 1u);
	c = u;
	wire(&c);
	press(&c, K2);
	/* not started: the file's screen, the reason over its items */
	CHECK(c.m.screen == S15_SCR_OS_FILE && c.v.page == S15_SCR_OS_FILE && !c.v.top &&
	      c.v.row[2].style == S15_ST_ERROR && c.v.item[0] > 2u, "Boot once: why not");
	(void)control(&c, 8, 2);
	press(&c, K1);
	CHECK(c.m.screen == S15_SCR_MAIN && ui_view_selected(&c.v) == UI_VIEW_FILE + 1u, "and back");
	c.env.os_once_check = e_once;
	c.env.os_once = e_none;
	press(&c, K2);
	CHECK(c.m.screen == S15_SCR_STARTING && c.v.no_keys, "Boot once at once");
	/* opened and left again before a frame: nothing stays of it */
	c = u;
	wire(&c);
	press(&c, D8);
	digits(&c, "33");
	render(&c, &disp_a);
	CHECK(!c.v.top && c.v.row[0].style == S15_ST_ERROR && c.v.scroll_to == 0, "in view");
	/* the same of the Developer menu: its own screen while it says why */
	c = u;
	wire(&c);
	row(&c, 3);
	press(&c, K1);
	render(&c, &disp_a);
	CHECK(c.m.screen == S15_SCR_FACTORY && unfolded(&c), "the Developer menu open");
	row(&c, KID | 3u);
	press(&c, K1);
	CHECK(c.m.screen == S15_SCR_FACTORY && !unfolded(&c) && !c.v.top, "why not");
	render(&c, &disp_a);
	CHECK(c.v.row[0].style == S15_ST_ERROR && c.v.scroll_to == 0, "the reason in view");
	(void)control(&c, 8, 2);
	press(&c, K1);
	CHECK(c.m.screen == S15_SCR_MAIN && !unfolded(&c), "and back to Boot");
	for (unsigned a = 1; a <= 2u; a++) {
		ui_view_turn(&u.v, 3, 1);
		c = u;
		wire(&c);
		key(&c, K4, true);
		CHECK(c.m.screen == S15_SCR_OS_FILE && c.v.page == S15_SCR_MAIN && c.v.top &&
		      c.m.armed == (a == 1u ? S15_ARM_OS_INSTALL : S15_ARM_OS_REMOVE) &&
		      ui_view_sheet(&c.v) == a + 1u && c.m.osf_at == 1u, "action %u held", a);
		for (unsigned t = 0; t < 40u; t++) {
			later(&c, 100);
			render(&c, &disp_a);
			CHECK(c.v.page == S15_SCR_MAIN, "Boot under the sheet");
		}
		for (unsigned way = 0; way < 5u; way++) {
			static struct unit e;

			e = c;
			wire(&e);
			switch (way) {
			case 0: key(&e, K4, false); break;
			case 1: ui_view_turn(&e.v, 2, 1); break;
			case 2: key(&e, D8, true); break;
			case 3: key(&e, 0x0E, true); break;
			default: key(&e, M2, true); break;
			}
			later(&e, 6000);
			CHECK(e.m.screen == S15_SCR_MAIN && e.m.armed == S15_ARM_NONE &&
			      e.r.osw == 0u && e.r.removes == 0u && ui_view_sheet(&e.v) == 0u &&
			      ui_view_selected(&e.v) == UI_VIEW_FILE + 1u &&
			      ui_view_tab(&e.v) == UI_TAB_BOOT, "way %u: canceled", way);
			key(&e, D8, false);
			CHECK(e.m.screen == S15_SCR_MAIN, "way %u: and let go", way);
		}
		later(&c, 1100);
		key(&c, K4, false);
		CHECK(c.r.osw == (a == 1u ? 1u : 0u) && c.r.removes == (a == 1u ? 0u : 1u) &&
		      c.m.screen != S15_SCR_OS_FILE && !c.v.top, "action %u done, its screen", a);
	}
	/* an act under way that cannot be left */
	begin(&u, UI_NAV_UNFOLD);
	press(&u, M2);
	press(&u, K1);
	s15_up_run_start(&u.m, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&u.m, S15_STEP_OS);
	ui_view_sync(&u.v);
	render(&u, &disp_a);
	CHECK(u.v.nitems == 0u, "no Back while it runs");
	press(&u, M1);
	ui_view_turn(&u.v, 1, 1);
	press(&u, K2);
	CHECK(u.m.activity == S15_ACT_RUN, "and nothing leaves it");
}

/* ---- any keys at all, in every style ---------------------------------- */

static uint32_t seed;

static unsigned rnd(unsigned n)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed % n;
}

/* What only a hold may do. */
static unsigned held_acts(const struct unit *u)
{
	return u->r.clears + u->r.format + u->r.removes + u->r.option_on + u->r.osw + u->r.volcal;
}

static void test_random(void)
{
	static struct unit u;
	static const unsigned keys[] = { M1, M2, M3, M4, K1, K2, K3, K4, 0x0E, 0x0F, 0x10, 0x11,
					 D5, 0x13, 0x14, D8, 0x37 };
	enum { NK = sizeof keys / sizeof keys[0] };
	unsigned holds = 0, armed = 0, styles = 0;

	for (unsigned run = 0; run < 150u; run++) {
		bool down[NK] = { false };
		unsigned last = NK;	/* the last key that went down */
		uint32_t since = 0;	/* the last down or turn */

		seed = 0x9E3779B9u * (run + 1u);
		nav_now = run % UI_NAV_COUNT;
		size_now = run / 5u % 3u;
		compact_now = run % 2u != 0u;
		setup(&u, 3);
		nav_now = UI_NAV_TABS;
		size_now = 0;
		compact_now = false;
		u.r.files = rnd(8);
		u.r.no_files = u.r.files == 0u;
		start(&u);
		for (unsigned op = 0; op < 400u; op++) {
			const unsigned acts = held_acts(&u);
			const unsigned what = u.m.armed != S15_ARM_NONE && rnd(3) == 0u ?
						      14u : rnd(20);
			bool any = false;

			if (what < 9u) {
				const unsigned k = rnd(NK);

				down[k] = !down[k];
				if (down[k]) {
					last = k;
					since = u.now;
				}
				key(&u, keys[k], down[k]);
				if (down[k] && rnd(3) != 0u) {
					down[k] = false;
					key(&u, keys[k], false);
				}
			} else if (what < 14u) {
				ui_view_turn(&u.v, 1u + rnd(4), (int)rnd(7) - 3);
				since = u.now;
			} else if (what == 14u) {
				/* a hold to its end */
				for (unsigned i = 0; i < 6u; i++)
					later(&u, 1000);
			} else {
				later(&u, 1u + rnd(900));
			}
			if (rnd(2) != 0u)
				render(&u, &disp_a);
			ui_view_sync(&u.v);
			for (unsigned k = 0; k < NK; k++)
				any = any || down[k];
			if (held_acts(&u) != acts) {
				holds++;
				CHECK(last < NK && down[last] && u.now - since >= S15_HOLD_MS,
				      "run %u op %u: acted %u ms after the last input", run, op,
				      (unsigned)(u.now - since));
			}
			CHECK(u.m.armed == S15_ARM_NONE || any, "run %u op %u: armed, no key down",
			      run, op);
			armed += u.m.armed != S15_ARM_NONE ? 1u : 0u;
			styles |= 1u << u.m.nav;
			if (u.v.passthrough)
				continue;
			CHECK(u.v.nrows <= UI_VIEW_ROWS && u.v.nitems <= u.v.nrows &&
			      (u.v.nitems == 0u || u.v.sel < u.v.nitems), "run %u op %u: rows", run, op);
			for (unsigned i = 0; i < u.v.nitems; i++)
				CHECK(u.v.item[i] < u.v.nrows &&
				      u.v.row[u.v.item[i]].kind == UI_ROW_ITEM, "an item");
			CHECK(u.v.sheet == 0u || u.m.armed != S15_ARM_NONE || !u.v.sheet_armed,
			      "run %u op %u: a sheet with no hold", run, op);
			CHECK(u.v.fold.run == 0u || u.m.armed != S15_ARM_NONE,
			      "run %u op %u: a file's screen left unseen", run, op);
			CHECK(!u.v.fold.keep, "run %u op %u: within an act", run, op);
		}
	}
	CHECK(holds >= 20u && armed >= 50u && styles == 31u, "%u holds, %u armed, styles 0x%x",
	      holds, armed, styles);
}

int main(void)
{
	wb_display_init(&disp_a, fb_a);
	wb_display_init(&disp_b, fb_b);
	size_now = UI_SIZE_LARGE;
	compact_now = true;
	test_picker();
	test_change();
	test_buttons();
	test_buttons_emit();
	test_walk();
	test_holds();
	test_dev_holds();
	test_select();
	test_pages_boot();
	test_pages_keys();
	test_knob();
	test_unfold();
	test_unfold_values();
	test_unfold_files();
	test_random();
	return check_done("test_ui_nav");
}
