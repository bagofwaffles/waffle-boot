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

	if (r == NULL)
		return WB_KEY_NONE;
	if (u->m.nav == UI_NAV_PAGES)
		return num(r->key);
	/* a detent at a time: over rows that are no item it only scrolls */
	for (unsigned i = 0; i < 80u && (ui_view_selected(&u->v) != d || u->v.scroll_free); i++) {
		const struct ui_row *at = &u->v.row[u->v.item[u->v.sel]];

		ui_view_turn(&u->v, knob, item(&u->v, d) >= at ? 1 : -1);
		render(u, &disp_a);
	}
	CHECK(ui_view_selected(&u->v) == d, "knob %u to digit %u", knob, d);
	return K1 + knob - 1u;
}

/* Whether the menu has an item a hidden row or a tab stands for. */
static bool by_tab(const struct unit *u, unsigned d)
{
	if (u->v.page == UV_INSTALL)
		return d != 1u;
	return u->m.screen == S15_SCR_MAIN && (d == 1u || d == 2u || d == 5u || d == 6u);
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
		k = control(&a, d, 1u + d % 4u);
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
	const unsigned page = from->v.page;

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

	for (unsigned nav = UI_NAV_PAGES; nav <= UI_NAV_KNOB; nav++) {
		memset(walked, 0, sizeof walked);
		for (unsigned t = 0; t < 4u; t++) {
			begin(&u, (enum ui_nav)nav);
			press(&u, M1 + t);
			CHECK(u.v.top && (unsigned)ui_view_tab(&u.v) == t, "style %u: M%u", nav,
			      t + 1u);
			walk(&u, 4);
		}
		for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
			CHECK(walked[want[i]], "style %u: screen %u not reached", nav, want[i]);
	}
}

/* A hold in a style: the control c on the item of digit 7 of System; let go,
 * another key, a click and a turn end it with nothing done, and 5 s of it
 * run it once. */
static void test_holds(void)
{
	static struct unit u, c;
	static const unsigned other[] = { M1, M3, K1, K4, D5, D8, 0x0E, 0x37 };

	for (unsigned nav = UI_NAV_PAGES; nav <= UI_NAV_KNOB; nav++) {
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
				const enum s15_screen want =
					d == 1u ? S15_SCR_STARTING : d == 2u ? S15_SCR_INFO :
					d == 3u && dev != 0u ? S15_SCR_FACTORY :
					d >= 4u && d < 4u + shown ? S15_SCR_OS_FILE :
					d == 7u && n > 4u ? S15_SCR_OS_FILES : S15_SCR_MAIN;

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
	test_pages_boot();
	test_pages_keys();
	test_knob();
	return check_done("test_ui_nav");
}
