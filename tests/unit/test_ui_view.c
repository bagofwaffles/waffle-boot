/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15.213 - S-15.217: the boot menu's view (waffle/ui/view.h) over the
 * menu: the model of every screen the view reaches, the tabs and the menu's route to them, the
 * selection kept, the holds started on a sheet by the control that chose
 * the item and confirmed by it held (S-15.222), knob 2 on
 * a switch and on the Display screen's scheme, the look following
 * the settings, keys rows, the keys the view passes on, keys down
 * before the start, the scroll over rows that are no item, and the number
 * keys' digits.
 *
 * What the menu does is read back from the fake environment's records,
 * never from the view's account of it.
 *
 * Requirements: S-15.013, S-15.015, S-15.140, S-15.170, S-15.173, S-15.204,
 * S-15.205, S-15.212, S-15.216, S-15.219, S-15.222, S-02.105.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "waffle/boot/device.h"
#include "waffle/display/display.h"
#include "waffle/ui/menu.h"
#include "waffle/ui/view.h"
#include "s14_check.h"

/* The OP-XY's keys: M1 to M4, the knobs' clicks, digits 5 to 8. */
enum {
	M1 = 0x06, M2 = 0x07, M3 = 0x08, M4 = 0x09,
	K1 = 0x0A, K2 = 0x0B, K3 = 0x0C, K4 = 0x0D,
	D5 = 0x12, D6 = 0x13, D7 = 0x14, D8 = 0x15
};

/* ---- a menu, its view and its fake environment ---------------------- */

struct rec {
	unsigned usb[32], n_usb;
	unsigned format, osw, clears, option_on, option_off, removes, os_file, saves, volcal;
	unsigned leds;
	unsigned lists;		/* the OS files read */
	bool no_files;
	struct s15_settings saved;
	unsigned npacks;
};

struct unit {
	struct s15_menu m;
	struct ui_view v;
	struct s15_env_ops env;
	struct s15_boot boot;
	struct rec r;
	uint32_t now;
};

static struct rec *R(void *c) { return (struct rec *)c; }

static void e_usb(void *c, enum s15_usb_set s)
{
	if (R(c)->n_usb < 32u)
		R(c)->usb[R(c)->n_usb++] = (unsigned)s;
}

static void e_volcal(void *c) { R(c)->volcal++; }
static void e_none(void *c) { (void)c; }
static void e_leds(void *c, bool start) { (void)start; R(c)->leds++; }
static bool e_false(void *c) { (void)c; return false; }

static bool e_dir(void *c, const char *path)
{
	return R(c)->npacks != 0u && strcmp(path, "/yaffs2/content/dlc") == 0;
}

static bool e_pack(void *c, size_t i, char name[S15_NAME_MAX + 1])
{
	if (i >= R(c)->npacks)
		return false;
	snprintf(name, S15_NAME_MAX + 1, "pack-%u", (unsigned)i + 1u);
	return true;
}

static size_t e_manifest(void *c, const char *dir, uint8_t *buf, size_t max)
{
	(void)c; (void)dir; (void)buf; (void)max;
	return 0;
}

static bool e_remove(void *c, const char *path) { (void)path; R(c)->removes++; return true; }
static bool e_format(void *c) { R(c)->format++; return true; }

static void e_osw(void *c, struct s15_osw_end *end)
{
	R(c)->osw++;
	end->result = S15_OSW_OK;
	end->target = 2u;
}

static void e_option(void *c, bool on)
{
	if (on)
		R(c)->option_on++;
	else
		R(c)->option_off++;
}

static enum s15_store_save e_settings(void *c, const struct s15_settings *s,
				      struct s15_settings *now)
{
	R(c)->saves++;
	R(c)->saved = *s;
	*now = *s;
	return S15_STORE_SAVED;
}

static enum s15_store_save e_clear(void *c) { R(c)->clears++; return S15_STORE_SAVED; }

static void e_logo_state(void *c, struct s15_logo *out)
{
	(void)c;
	out->state = S15_LOGO_BUILTIN;
	out->room = 126976u;
	out->stored = 0;
}

static void e_logo_load(void *c, struct s15_logo_pic *out)
{
	(void)c;
	memset(out, 0, sizeof *out);
	out->result = S15_LOGO_NONE;
}

static enum s15_store_save e_saved(void *c) { (void)c; return S15_STORE_SAVED; }

static bool e_os_files(void *c, struct s15_os_files *out)
{
	R(c)->lists++;
	if (R(c)->no_files)
		return true;
	s15_os_files_offer(out, "op-xy-1.2.0.ldr");
	s15_os_files_offer(out, "op-xy-1.1.4.ldr");
	for (unsigned i = 0; i < out->n; i++)
		out->size[i] = 5000000u;
	return true;
}

static void e_os_file(void *c, const char *path, unsigned place)
{
	(void)path; (void)place;
	R(c)->os_file++;
}

static enum s15_store_save e_key_save(void *c, const uint8_t *key, size_t n, bool *set)
{
	(void)c; (void)key;
	*set = n != 0u;
	return S15_STORE_SAVED;
}

static void e_power(void *c, bool confirm, uint8_t minutes)
{
	(void)c; (void)confirm; (void)minutes;
}

static bool e_true(void *c) { (void)c; return true; }

/* The pointers of a unit, after it was made or copied. */
static void wire(struct unit *u)
{
	u->m.env = &u->env;
	u->m.boot = &u->boot;
	u->env.ctx = &u->r;
	u->v.menu = &u->m;
}

/* The text size setup() gives (S-15.220). */
static unsigned size_now;
static bool compact_now;	/* S-15.221: the row spacing setup() sets */

static void setup(struct unit *u, unsigned npacks)
{
	static const struct s15_env_ops env = {
		.usb_set = e_usb, .volcal_reset = e_volcal, .keytest_leds = e_leds,
		.volume_refused = e_false, .dir_exists = e_dir, .pack_dir = e_pack,
		.read_manifest = e_manifest, .remove_tree = e_remove, .erase_os_fat = e_none,
		.format = e_format, .os_write = e_osw, .reset_w7 = e_none,
		.system_info = e_none, .scan_now = e_none, .option = e_option,
		.settings_save = e_settings, .slave_lost = e_false, .continue_os = e_none,
		.settings_clear = e_clear, .logo_state = e_logo_state, .logo_disk = e_none,
		.logo_load = e_logo_load, .logo_save = e_saved, .logo_remove = e_saved,
		.os_files = e_os_files, .os_file = e_os_file, .key_save = e_key_save,
		.power_set = e_power, .power_ready = e_true,
	};

	memset(u, 0, sizeof *u);
	u->env = env;
	u->r.npacks = npacks;
	u->boot.version = "1.0.1";
	u->boot.reason = 10;
	u->boot.unit_serial = "XY-0000000";
	u->boot.chip_serial = "0000-0000-00";
	u->boot.psoc_serial = "00000000";
	u->boot.os_version = "1.1.4";
	u->boot.sw_version = "1.1.4";
	u->boot.ble_version = "0.9.2";
	u->boot.psoc_version = "0.4.1";
	u->boot.provisioned = true;
	u->boot.start_log = S15_LOG_OK;
	u->boot.start_log_slot = 1;
	s15_settings_defaults(&u->boot.settings, &wb_device_opxy);
	u->boot.settings.dev_mode = true;
	u->boot.settings.text_size = (uint8_t)size_now;
	u->boot.settings.compact = compact_now;
	u->boot.running_known = true;
	u->boot.running_slot = 1;
	s15_menu_init(&u->m, &wb_device_opxy, &u->boot, &u->env, NULL);
	ui_view_init(&u->v, &u->m, &wb_device_opxy);
	wire(u);
}

static void start(struct unit *u)
{
	s15_menu_tick(&u->m, u->now);
	s15_menu_start(&u->m);
	ui_view_tick(&u->v, u->now);
}

static void later(struct unit *u, uint32_t ms)
{
	u->now += ms;
	s15_menu_tick(&u->m, u->now);
	ui_view_tick(&u->v, u->now);
}

static void key(struct unit *u, unsigned k, bool down)
{
	ui_view_key(&u->v, k, down);
}

static void press(struct unit *u, unsigned k)
{
	key(u, k, true);
	key(u, k, false);
}

/* Knob 1 to the item of digit d; false when there is none. */
static bool to(struct unit *u, unsigned d)
{
	for (unsigned i = 0; i < 2u * UI_VIEW_ROWS; i++) {
		if (ui_view_selected(&u->v) == d)
			return true;
		ui_view_turn(&u->v, 1, i < UI_VIEW_ROWS ? -1 : 1);
	}
	return ui_view_selected(&u->v) == d;
}

/* The item of digit d, or NULL. */
static const struct ui_row *item(const struct ui_view *v, unsigned d)
{
	for (unsigned i = 0; i < v->nitems; i++)
		if (v->row[v->item[i]].digit == d)
			return &v->row[v->item[i]];
	return NULL;
}

/* Whether the console shows a row of digit d in an item's style. */
static bool console_item(const struct s15_menu *m, unsigned d)
{
	for (unsigned i = 0; i < m->con.count; i++) {
		size_t n;
		const char *s = s15_console_row(&m->con, i, &n);
		const enum s15_style st = s15_console_row_style(&m->con, i);

		if ((st == S15_ST_ITEM || st == S15_ST_ITEM_ON || st == S15_ST_ARMED ||
		     st == S15_ST_BACK || st == S15_ST_PICK || st == S15_ST_PICK_ON) &&
		    n >= 1u && s[0] == (char)('0' + d) && (n == 1u || s[1] == ' '))
			return true;
	}
	return false;
}

/* A key of digit d that is no knob click: as the view sends it. */
static unsigned digit_key(unsigned d)
{
	for (unsigned i = 0; i < 3u; i++) {
		const unsigned k = wb_device_opxy.keys.digit[d - 1u][i];

		if (k != WB_KEY_NONE && !(d <= 4u && i == wb_device_opxy.keys.digit_knob))
			return k;
	}
	return WB_KEY_NONE;
}

/* ---- every screen the view reaches ---------------------------------- */

#define SEEN_MAX 64u
static unsigned seen[SEEN_MAX], n_seen;
static unsigned screens_checked;

static bool seen_before(unsigned page)
{
	for (unsigned i = 0; i < n_seen; i++)
		if (seen[i] == page)
			return true;
	if (n_seen < SEEN_MAX)
		seen[n_seen++] = page;
	return false;
}

/* The model's rules on a screen, and S15_ARM against what a key down arms. */
static void check_model(struct unit *u)
{
	struct ui_view *v = &u->v;
	const struct s15_menu *m = &u->m;

	ui_view_sync(v);
	if (v->passthrough)
		return;
	screens_checked++;
	for (unsigned i = 0; i < v->nrows; i++) {
		const char *t = v->row[i].text;

		CHECK(!(t[0] >= '1' && t[0] <= '8' && t[1] == ' ') || v->row[i].kind != UI_ROW_ITEM,
		      "screen %d: a digit drawn in \"%s\"", (int)m->screen, t);
		CHECK(strstr(t, "hold to select") == NULL && strchr(t, '`') == NULL,
		      "screen %d: \"%s\"", (int)m->screen, t);
	}
	for (unsigned d = 1; d <= 8u; d++) {
		const bool hidden = m->screen == S15_SCR_MAIN &&
				    (d == 1u || d == 2u || d == 5u || d == 6u);
		const enum s15_arm arm = s15_menu_arm_of(m, d);
		struct unit c;

		if (!console_item(m, d) || v->no_keys)
			continue;
		if (d == 8u) {
			CHECK(v->top || (v->soft[0].kind == UI_SOFT_BACK && v->soft[0].digit == 8u),
			      "screen %d: 8 is not on M1", (int)m->screen);
		} else if (!hidden && ui_view_tab(v) != UI_TAB_INSTALL) {
			CHECK(item(v, d) != NULL, "screen %d: digit %u has no item", (int)m->screen, d);
		}
		if (item(v, d) != NULL)
			CHECK((item(v, d)->value == UI_VAL_HOLD) == (arm != S15_ARM_NONE),
			      "screen %d digit %u: hold shown %d, arm %d", (int)m->screen, d,
			      item(v, d)->value == UI_VAL_HOLD, (int)arm);
		/* the query against the menu's own key handler */
		c = *u;
		wire(&c);
		s15_menu_event(&c.m, digit_key(d), true);
		CHECK(c.m.armed == arm, "screen %d digit %u: arm_of %d, armed %d",
		      (int)m->screen, d, (int)arm, (int)c.m.armed);
	}
	/* S-15.222: a knob's click arms the selected item's hold alone, with
	 * its sheet, and its release before the time cancels it */
	for (unsigned k = K1; k <= K4; k++) {
		struct unit c = *u;
		const unsigned sel = ui_view_selected(v);
		const enum s15_arm want = sel >= 1u && sel <= 8u && item(v, sel) != NULL &&
					  item(v, sel)->value == UI_VAL_HOLD ?
					  s15_menu_arm_of(m, sel) : S15_ARM_NONE;

		wire(&c);
		ui_view_key(&c.v, k, true);
		CHECK(c.m.armed == want && (want == S15_ARM_NONE || ui_view_sheet(&c.v) == sel),
		      "screen %d: a knob click armed %d, want %d", (int)m->screen,
		      (int)c.m.armed, (int)want);
		ui_view_key(&c.v, k, false);
		CHECK(c.m.armed == S15_ARM_NONE, "screen %d: released, still armed",
		      (int)m->screen);
	}
}

static void check_scroll(const struct unit *u);

/* Every item's screen from here: knob 1 to it and its click, no hold. */
static void walk(struct unit *u, unsigned depth)
{
	const unsigned page = u->v.page * 8u + (unsigned)ui_view_tab(&u->v) % 8u;

	check_model(u);
	if (u->v.passthrough || seen_before(page))
		return;
	check_scroll(u);
	if (depth == 0u)
		return;
	for (unsigned i = 0; i < u->v.nitems; i++) {
		struct unit c = *u;
		const struct ui_row *r = &u->v.row[u->v.item[i]];

		if (r->value == UI_VAL_HOLD)
			continue;
		wire(&c);
		if (!to(&c, r->digit))
			continue;
		press(&c, K1);
		walk(&c, depth - 1u);
	}
	if (u->v.top)
		for (unsigned t = 0; t < UI_TAB_COUNT; t++) {
			struct unit c = *u;

			wire(&c);
			press(&c, M1 + t);
			walk(&c, depth - 1u);
		}
}

static void test_screens(void)
{
	static struct unit u;

	/* every screen at each text size (S-15.220) and row spacing
	 * (S-15.221), its rows walked */
	for (unsigned k = 0; k < 2u * UI_SIZE_COUNT; k++) {
		n_seen = 0;
		screens_checked = 0;
		size_now = k % UI_SIZE_COUNT;
		compact_now = k >= UI_SIZE_COUNT;
		setup(&u, 3);
		start(&u);
		walk(&u, 5);
		CHECK(screens_checked > 20u, "size %u compact %d: %u screens checked", size_now,
		      (int)compact_now, screens_checked);
	}
	size_now = UI_SIZE_NORMAL;
	compact_now = false;
	/* the approval, the trusted key's offer */
	setup(&u, 0);
	start(&u);
	CHECK(s15_menu_approve_open(&u.m), "approve");
	check_model(&u);
	CHECK(item(&u.v, 1) != NULL && item(&u.v, 1)->value == UI_VAL_HOLD, "Allow holds");
	CHECK(u.v.soft[0].kind == UI_SOFT_BACK && strcmp(u.v.soft[0].label, "Cancel") == 0,
	      "Cancel on M1");
}

/* ---- tabs ----------------------------------------------------------- */

static void same_menu(const struct unit *a, const struct unit *b, const char *what)
{
	bool rows = a->m.con.count == b->m.con.count;

	for (unsigned i = 0; rows && i < a->m.con.count; i++) {
		size_t na, nb;
		const char *sa = s15_console_row(&a->m.con, i, &na);
		const char *sb = s15_console_row(&b->m.con, i, &nb);

		rows = mem_eq(sa, na, sb, nb);
	}
	CHECK(a->m.screen == b->m.screen, "%s: screens %d, %d", what, (int)a->m.screen,
	      (int)b->m.screen);
	CHECK(rows, "%s: rows differ", what);
	CHECK(a->r.n_usb == b->r.n_usb && memcmp(a->r.usb, b->r.usb, sizeof a->r.usb) == 0,
	      "%s: USB sets differ (%u, %u)", what, a->r.n_usb, b->r.n_usb);
}

static void test_goto(void)
{
	static struct unit a, b;
	static const struct {
		enum s15_screen to;
		unsigned keys[2];
	} route[] = {
		{ S15_SCR_SETTINGS, { M2, 0 } },
		{ S15_SCR_SYSTEM, { D8, D5 } },
		{ S15_SCR_SETTINGS, { D8, M2 } },
		{ S15_SCR_MAIN, { D8, 0 } },
		{ S15_SCR_SYSTEM, { D5, 0 } },
		{ S15_SCR_MAIN, { D8, 0 } },
	};

	setup(&a, 0);
	setup(&b, 0);
	start(&a);
	start(&b);
	for (size_t i = 0; i < sizeof route / sizeof route[0]; i++) {
		CHECK(s15_menu_goto(&a.m, route[i].to), "goto %d", (int)route[i].to);
		for (unsigned k = 0; k < 2u && route[i].keys[k] != 0u; k++) {
			s15_menu_event(&b.m, route[i].keys[k], true);
			s15_menu_event(&b.m, route[i].keys[k], false);
		}
		same_menu(&a, &b, "goto");
	}
	/* not from another screen, not to one, not with a hold armed */
	CHECK(!s15_menu_goto(&a.m, S15_SCR_INFO), "goto Device Info");
	s15_menu_event(&a.m, D5, true);
	s15_menu_event(&a.m, D5, false);
	s15_menu_event(&a.m, D7, true);
	CHECK(a.m.armed == S15_ARM_RESET, "armed");
	CHECK(!s15_menu_goto(&a.m, S15_SCR_MAIN), "goto while armed");
	s15_menu_event(&a.m, D7, false);
	press(&b, M4);	/* through the view: an M key, not the menu's 4 */
	CHECK(b.m.screen == S15_SCR_SYSTEM, "M4 went to %d", (int)b.m.screen);
}

static void test_tabs(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	CHECK(ui_view_tab(&u.v) == UI_TAB_BOOT && u.v.top, "Boot");
	CHECK(ui_view_selected(&u.v) == 7u, "Continue to OS first: %u", ui_view_selected(&u.v));
	CHECK(item(&u.v, 1) == NULL && item(&u.v, 2) == NULL && item(&u.v, 5) == NULL,
	      "Boot hides the tabs' items");
	press(&u, M2);
	CHECK(ui_view_tab(&u.v) == UI_TAB_INSTALL && u.m.screen == S15_SCR_MAIN, "Install");
	CHECK(u.v.nitems == 1u && item(&u.v, 1) != NULL &&
	      strcmp(item(&u.v, 1)->text, "Install firmware") == 0, "Install's row");
	press(&u, M3);
	CHECK(ui_view_tab(&u.v) == UI_TAB_SETTINGS && u.m.screen == S15_SCR_SETTINGS, "Settings");
	CHECK(item(&u.v, 8) == NULL, "no back row on a tab");
	press(&u, M4);
	CHECK(ui_view_tab(&u.v) == UI_TAB_SYSTEM && u.m.screen == S15_SCR_SYSTEM, "System");
	press(&u, M2);
	press(&u, K1);		/* Install firmware */
	CHECK(u.m.screen == S15_SCR_UPGRADE && ui_view_tab(&u.v) == UI_TAB_INSTALL, "upgrade");
	CHECK(!u.v.top && u.v.soft[0].kind == UI_SOFT_BACK, "upgrade's Back");
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_MAIN && ui_view_tab(&u.v) == UI_TAB_INSTALL,
	      "back to the Install tab");
	press(&u, M1);
	CHECK(ui_view_tab(&u.v) == UI_TAB_BOOT, "Boot again");
}

static void test_selection_kept(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	press(&u, M3);
	CHECK(to(&u, 4), "Power");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_POWER, "Power opened");
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_SETTINGS && ui_view_selected(&u.v) == 4u,
	      "back on Power: %u", ui_view_selected(&u.v));
	press(&u, M4);
	press(&u, M3);
	CHECK(ui_view_selected(&u.v) == 4u, "Settings again on Power: %u",
	      ui_view_selected(&u.v));
	/* a row that changes keeps the selection on its digit */
	CHECK(to(&u, 1), "Developer mode");
	press(&u, K1);
	CHECK(u.r.saves == 1u && !u.r.saved.dev_mode, "Developer mode off");
	CHECK(ui_view_selected(&u.v) == 1u, "still on Developer mode");
}

/* ---- holds ---------------------------------------------------------- */

/* S-15.222: the item d selected, then the control `by` (M4 or a knob's
 * click) down on it: its sheet and its hold at once; held ms, then let go
 * when release. */
static void hold_by(struct unit *u, unsigned d, unsigned by, uint32_t ms, bool release)
{
	CHECK(to(u, d), "item %u", d);
	CHECK(ui_view_sheet(&u->v) == 0u && u->m.armed == S15_ARM_NONE, "no sheet before %u", d);
	key(u, by, true);
	CHECK(ui_view_sheet(&u->v) == d && u->m.armed != S15_ARM_NONE,
	      "0x%02x: sheet %u open and its hold begun", by, d);
	later(u, ms);
	if (release)
		key(u, by, false);
}

/* Select's control: M4 below a tab's page, knob 1's click on one (where
 * the M keys are the tabs). */
static unsigned select_key(const struct unit *u)
{
	return u->v.top ? K1 : M4;
}

static void sheet_hold(struct unit *u, unsigned d, uint32_t ms, bool release)
{
	hold_by(u, d, select_key(u), ms, release);
}

/* S-15.222: a knob's click on Factory reset (System is a tab's page, its
 * M keys the tabs) opens its sheet and holds at once; the whole hold time
 * confirms, an early release, any other key down or a knob turn cancels; a
 * repeated down neither restarts nor extends it; the control still down
 * after it does nothing more; a control down before the start, or across a
 * screen change, starts nothing. */
static void test_factory_reset(void)
{
	static struct unit u;
	uint8_t down[(S15_NKEYS + 7u) / 8u];

	setup(&u, 0);
	start(&u);
	press(&u, M4);
	/* a knob turn never arms or acts */
	CHECK(to(&u, 7), "Factory reset");
	ui_view_turn(&u.v, 2, 1);
	ui_view_turn(&u.v, 2, -1);
	CHECK(u.m.armed == S15_ARM_NONE && u.r.clears == 0u && ui_view_sheet(&u.v) == 0u,
	      "knob 2 left it");
	/* released early: nothing, and the sheet closes; it showed throughout */
	sheet_hold(&u, 7, S15_HOLD_MS - 1u, false);
	CHECK(ui_view_sheet(&u.v) == 7u && u.m.armed == S15_ARM_RESET && u.r.clears == 0u,
	      "the sheet for the whole hold");
	key(&u, K1, false);
	CHECK(u.r.clears == 0u && u.m.armed == S15_ARM_NONE, "early release: nothing");
	CHECK(ui_view_sheet(&u.v) == 0u, "sheet closed");
	/* each knob's click holds the same way */
	{
		static const unsigned clicks[] = { K1, K2, K3, K4 };

		for (size_t i = 0; i < 4u; i++) {
			hold_by(&u, 7, clicks[i], S15_HOLD_MS - 1u, true);
			CHECK(u.r.clears == 0u && u.m.armed == S15_ARM_NONE &&
			      ui_view_sheet(&u.v) == 0u, "0x%02x released early", clicks[i]);
		}
	}
	/* M1 cancels a hold under way, and changes no tab */
	sheet_hold(&u, 7, 2000, false);
	press(&u, M1);
	CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u &&
	      u.m.screen == S15_SCR_SYSTEM, "M1 canceled");
	later(&u, S15_HOLD_MS);
	key(&u, K1, false);
	CHECK(u.r.clears == 0u, "M1: no reset");
	/* the digit key's own hold shows the sheet; M1 cancels it */
	key(&u, D7, true);
	CHECK(u.m.armed == S15_ARM_RESET && ui_view_sheet(&u.v) == 7u, "7's hold, its sheet");
	press(&u, M1);
	CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u &&
	      u.m.screen == S15_SCR_SYSTEM, "M1 canceled 7's hold");
	later(&u, S15_HOLD_MS);
	key(&u, D7, false);
	CHECK(u.r.clears == 0u, "no reset");
	/* any other key down cancels and does nothing else: the M keys and
	 * the other clicks */
	{
		static const unsigned by[] = { K1, K4 };
		static const unsigned other[] = { M1, M2, M3, M4, K1, K2, K3, K4 };

		for (size_t h = 0; h < 2u; h++)
			for (size_t i = 0; i < sizeof other / sizeof other[0]; i++) {
				if (other[i] == by[h])
					continue;
				hold_by(&u, 7, by[h], 2000, false);
				press(&u, other[i]);
				CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u &&
				      u.m.screen == S15_SCR_SYSTEM &&
				      ui_view_tab(&u.v) == UI_TAB_SYSTEM,
				      "0x%02x canceled 0x%02x's hold", other[i], by[h]);
				later(&u, S15_HOLD_MS);
				key(&u, by[h], false);
				CHECK(u.r.clears == 0u && u.m.screen == S15_SCR_SYSTEM,
				      "0x%02x: no reset", other[i]);
			}
	}
	/* a knob turn cancels, whichever knob */
	for (unsigned k = 1; k <= 4u; k++) {
		sheet_hold(&u, 7, 2000, false);
		ui_view_turn(&u.v, k, k == 2u ? 1 : -1);
		CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u &&
		      ui_view_selected(&u.v) == 7u, "knob %u's turn canceled", k);
		later(&u, S15_HOLD_MS);
		key(&u, K1, false);
		CHECK(u.r.clears == 0u, "turn %u: no reset", k);
	}
	/* and a knob's click cancels 7's own hold */
	key(&u, D7, true);
	CHECK(u.m.armed == S15_ARM_RESET, "7 held");
	press(&u, K2);
	CHECK(u.m.armed == S15_ARM_NONE && u.m.screen == S15_SCR_SYSTEM, "a click canceled 7's hold");
	later(&u, S15_HOLD_MS);
	key(&u, D7, false);
	CHECK(u.r.clears == 0u, "no reset after the click");
	/* a repeated down neither restarts nor extends it */
	hold_by(&u, 7, K3, 3000, false);
	key(&u, K3, true);
	later(&u, S15_HOLD_MS - 3000u - 1u);
	CHECK(u.r.clears == 0u && u.m.armed == S15_ARM_RESET, "not yet");
	key(&u, K3, true);
	later(&u, 1u);
	CHECK(u.r.clears == 1u && u.m.armed == S15_ARM_NONE, "at the first down's time");
	CHECK(ui_view_sheet(&u.v) == 0u, "sheet closed after");
	/* still down after it: nothing more, its release nothing */
	{
		const enum s15_screen after = u.m.screen;

		key(&u, K3, true);
		later(&u, 2u * S15_HOLD_MS);
		key(&u, K3, false);
		later(&u, S15_HOLD_MS);
		CHECK(u.r.clears == 1u && u.m.screen == after && u.m.armed == S15_ARM_NONE &&
		      ui_view_sheet(&u.v) == 0u, "the held click did nothing more");
	}
	/* held through: the reset */
	setup(&u, 0);
	start(&u);
	press(&u, M4);
	sheet_hold(&u, 7, S15_HOLD_MS, true);
	CHECK(u.r.clears == 1u, "reset: %u clears", u.r.clears);
	CHECK(ui_view_sheet(&u.v) == 0u, "sheet closed after");

	/* a click down before the start starts nothing until let go */
	setup(&u, 0);
	memset(down, 0, sizeof down);
	down[K1 / 8u] = (uint8_t)(1u << (K1 % 8u));
	ui_view_keys_down(&u.v, down);
	start(&u);
	press(&u, M4);
	CHECK(to(&u, 7), "Factory reset");
	key(&u, K1, true);
	later(&u, S15_HOLD_MS);
	CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u && u.r.clears == 0u,
	      "down at the start: nothing");
	key(&u, K1, false);
	hold_by(&u, 7, K1, S15_HOLD_MS - 1u, true);
	CHECK(u.r.clears == 0u, "after its release: a hold again, released early");

	/* a click held across a screen change starts nothing there */
	CHECK(to(&u, 5), "Format drive");
	key(&u, K1, true);
	CHECK(u.m.screen == S15_SCR_FORMAT && ui_view_selected(&u.v) == 1u,
	      "Format's screen, on its hold");
	later(&u, S15_HOLD_MS);
	CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u && u.r.format == 0u,
	      "the click still down: nothing");
	key(&u, K1, false);
	CHECK(u.r.format == 0u && u.m.armed == S15_ARM_NONE, "its release: nothing");
}

/* S-15.222: Select on Format holds at once; the hold's time formats. */
static void test_format(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	press(&u, M4);
	CHECK(to(&u, 5), "Format drive");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_FORMAT, "Format screen");
	CHECK(u.v.soft[3].kind == UI_SOFT_SELECT, "M4 selects");
	CHECK(ui_view_selected(&u.v) == 1u, "on Format");
	key(&u, M4, true);
	CHECK(ui_view_sheet(&u.v) == 1u && u.m.armed == S15_ARM_FORMAT, "sheet and hold");
	later(&u, 3000);
	key(&u, M4, false);
	CHECK(u.r.format == 0u && ui_view_sheet(&u.v) == 0u, "early: no format");
	key(&u, M4, true);
	later(&u, S15_HOLD_MS - 1u);
	CHECK(u.r.format == 0u, "not before its time");
	later(&u, 1u);
	key(&u, M4, false);
	CHECK(u.r.format == 1u, "format: %u", u.r.format);
}

static void test_protected_writes(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	press(&u, M3);
	CHECK(to(&u, 2), "Protected writes");
	/* knob 2 never turns it on */
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.m.screen == S15_SCR_SETTINGS && u.r.option_on == 0u, "knob 2 left it");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_OPTION, "option screen");
	/* knob 2 on the screen's item: never a hold */
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.m.armed == S15_ARM_NONE && u.r.option_on == 0u, "a turn: nothing");
	sheet_hold(&u, 2, 1000, true);
	CHECK(u.r.option_on == 0u, "early release");
	sheet_hold(&u, 2, S15_HOLD_MS, true);
	CHECK(u.r.option_on == 1u, "on: %u", u.r.option_on);
}

/* A row of the view whose text starts with t, or NULL. */
static const struct ui_row *row_of(const struct ui_view *v, const char *t)
{
	for (unsigned i = 0; i < v->nrows; i++)
		if (strncmp(v->row[i].text, t, strlen(t)) == 0)
			return &v->row[i];
	return NULL;
}

/* A frame of the screen went out, and the time moved on. */
static void shown(struct unit *u)
{
	ui_view_drawn(&u->v);
	later(u, 1);
}

/* S-15.203 - S-15.205 in the view: the main screen's last section lists the
 * OS files, read only once a frame of the screen went out; a file's row
 * opens its screen, whose holds confirm on a sheet as everywhere, and whose
 * 8 goes back to the main screen. The menu's OS Files item is not shown. */
static void test_os_file(void)
{
	static struct unit u;
	const struct ui_row *r;

	setup(&u, 0);
	start(&u);
	CHECK(item(&u.v, 6) == NULL, "no OS files item");
	r = row_of(&u.v, "Reading /os");
	CHECK(r != NULL && r->section != NULL && strcmp(r->section, "OS files") == 0 &&
	      u.r.lists == 0u && item(&u.v, UI_VIEW_FILE) == NULL, "not read before a frame");
	later(&u, 100);
	CHECK(u.r.lists == 0u, "still not read");
	shown(&u);
	CHECK(u.r.lists == 1u && u.m.screen == S15_SCR_MAIN, "read once, the screen kept");
	r = item(&u.v, UI_VIEW_FILE);
	CHECK(r != NULL && strcmp(r->text, "op-xy-1.1.4.ldr\t4.8 MiB") == 0 &&
	      r->value == UI_VAL_NEXT && r->section != NULL, "the first file: \"%s\"",
	      r != NULL ? r->text : "");
	CHECK(item(&u.v, UI_VIEW_FILE + 1u) != NULL && row_of(&u.v, "Reading") == NULL,
	      "the second");
	shown(&u);
	later(&u, 1000);
	CHECK(u.r.lists == 1u, "not read again on the screen");
	/* Settings and back: not read again */
	press(&u, M3);
	press(&u, M1);
	shown(&u);
	CHECK(u.m.screen == S15_SCR_MAIN && u.r.lists == 1u, "a tab and back: kept");
	/* a file's screen and back */
	CHECK(to(&u, UI_VIEW_FILE + 1u), "the second file");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_OS_FILE && u.m.osf_at == 1u && u.r.lists == 1u,
	      "its screen, the list as read");
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_MAIN, "back on the main screen");
	CHECK(ui_view_selected(&u.v) == UI_VIEW_FILE + 1u, "on its row again");
	shown(&u);
	CHECK(u.r.lists == 2u, "read again after a screen below");
	/* S-15.204: opened on Boot once, Install on 2; install: early release,
	 * then the whole hold, by a knob's click; back to the main screen */
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_OS_FILE, "a file");
	CHECK(ui_view_selected(&u.v) == 1u && item(&u.v, 1) != NULL &&
	      strncmp(item(&u.v, 1)->text, "Boot once", 9) == 0, "opened on Boot once");
	CHECK(item(&u.v, 2) != NULL && strncmp(item(&u.v, 2)->text, "Install", 7) == 0 &&
	      item(&u.v, 5) != NULL && strncmp(item(&u.v, 5)->text, "Remove", 6) == 0,
	      "Install on 2, Remove on 5");
	sheet_hold(&u, 2, 4000, true);
	CHECK(u.r.osw == 0u, "install: early");
	hold_by(&u, 2, K1, S15_HOLD_MS, true);
	CHECK(u.r.osw == 1u, "install: %u", u.r.osw);
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_MAIN, "the result's back: the main screen");
	/* a knob turn starts no hold; remove, then back */
	shown(&u);
	CHECK(to(&u, UI_VIEW_FILE), "the first file");
	press(&u, K1);
	CHECK(ui_view_selected(&u.v) == 1u, "opened on Boot once again");
	CHECK(to(&u, 5), "Remove");
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u, "a turn: nothing");
	sheet_hold(&u, 5, 4999, true);
	CHECK(u.r.removes == 0u, "remove: early");
	sheet_hold(&u, 5, S15_HOLD_MS, true);
	CHECK(u.r.removes == 1u, "remove: %u", u.r.removes);
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_MAIN, "back on the main screen");

	/* none: the screen's words */
	setup(&u, 0);
	u.r.no_files = true;
	start(&u);
	shown(&u);
	CHECK(row_of(&u.v, s15_os_files_none) != NULL && row_of(&u.v, s15_os_files_how) != NULL &&
	      item(&u.v, UI_VIEW_FILE) == NULL, "none");
	r = row_of(&u.v, s15_os_files_none);
	CHECK(r != NULL && r->section != NULL, "under the section's heading");
}

/* The upgrade's selection, keyed through the view as the board routes the
 * view's keys to it. */
static struct s15_select sel;
static struct s15_select_info sel_info;
static struct unit sel_u;

static void sel_emit(void *c, unsigned k, bool down)
{
	(void)c;
	s15_select_key(&sel, k, down, sel_u.now);
	s15_up_select(&sel_u.m, &sel_info, &sel, sel_u.now);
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
	setup(u, 0);
	start(u);
	press(u, M2);
	press(u, K1);
	CHECK(u->m.screen == S15_SCR_UPGRADE, "upgrade");
	s15_up_released(&u->m, 1000);
	s15_up_tick(&u->m, 3000);
	s15_up_phase(&u->m, S15_PH_EXTRACT_FIRMWARE);
	s15_select_open(&sel, &wb_device_opxy, 0x3Fu, NULL, u->now);
	s15_up_select(&u->m, &sel_info, &sel, u->now);
	ui_view_set_emit(&u->v, sel_emit, NULL);
	ui_view_set_select(&u->v, &sel);
	ui_view_sync(&u->v);
	CHECK(item(&u->v, 1) != NULL && item(&u->v, 1)->value != UI_VAL_HOLD,
	      "nothing picked: no hold");
	CHECK(item(&u->v, 2) != NULL && item(&u->v, 2)->value == UI_VAL_PICK, "row 2 a pick");
	CHECK(to(u, 2), "row 2");
	press(u, K1);
	CHECK(sel.selected != 0u && item(&u->v, 2)->on, "row 2 picked");
	CHECK(item(&u->v, 1)->value == UI_VAL_HOLD, "install now holds");
	/* S-15.222: a knob's click on Install opens the sheet and holds */
	CHECK(to(u, 1), "Install selected");
	key(u, K1, true);
	CHECK(ui_view_sheet(&u->v) == 1u && sel.holding, "the click: sheet and hold");
	u->now += 3000;
	key(u, K1, false);
	CHECK(s15_select_tick(&sel, u->now) == S15_SELECT_WAIT && !sel.holding, "early release");
	ui_view_sync(&u->v);
	CHECK(ui_view_sheet(&u->v) == 0u, "the sheet closed");
	key(u, M4, true);
	CHECK(sel.holding, "M4 holds");
	u->now += S15_HOLD_MS;
	CHECK(s15_select_tick(&sel, u->now) == S15_SELECT_INSTALL, "held: install");
}

/* ---- knob 2, keys rows, pass-through, stale keys --------------------- */

static void test_knob2(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	press(&u, M3);
	CHECK(to(&u, 1) && item(&u.v, 1)->value == UI_VAL_SWITCH && item(&u.v, 1)->on,
	      "Developer mode on");
	ui_view_turn(&u.v, 2, 1);	/* toward on: already */
	CHECK(u.r.saves == 0u, "no change");
	ui_view_turn(&u.v, 2, -3);
	CHECK(u.r.saves == 1u && !u.r.saved.dev_mode, "off once");
	ui_view_turn(&u.v, 2, -1);
	CHECK(u.r.saves == 1u, "off already");
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.r.saves == 2u && u.r.saved.dev_mode, "on again");
	/* not on an item that opens a screen */
	CHECK(to(&u, 3), "Display");
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.m.screen == S15_SCR_SETTINGS, "Display not opened");
}

/* S-15.173: the Display screen's Color scheme as a row with its value;
 * knob 2 steps it, either way, through the menu's own
 * change and save, once per turn; the look follows the settings; no other
 * item of the screen moves on knob 2. */
/* S-15.218: the scheme picker. Select on Color scheme opens it on the
 * scheme in force; a turn shows the one selected on the whole screen;
 * Select keeps it, written once through the menu; back leaves the look as
 * it was and writes nothing. */
static void test_display(void)
{
	static struct unit u;
	const struct ui_row *r;

	setup(&u, 0);
	start(&u);
	CHECK(u.v.scheme == UI_SCHEME_MONO, "the look from the settings at the start");
	press(&u, M3);
	CHECK(to(&u, 3), "Display");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_DISPLAY, "Display opened");
	r = item(&u.v, 3);
	CHECK(r != NULL && r->value == UI_VAL_NEXT && !r->turn &&
	      strcmp(r->text, "Color scheme\tMono") == 0, "the scheme's row: \"%s\"",
	      r != NULL ? r->text : "");
	CHECK(item(&u.v, 5) != NULL && strcmp(item(&u.v, 5)->text, "Row spacing\tNormal") == 0,
	      "the row spacing's row");
	CHECK(item(&u.v, 6) != NULL && !item(&u.v, 6)->turn, "the boot logo: no turn");
	CHECK(to(&u, 3), "on the scheme");
	ui_view_turn(&u.v, 2, 3);
	CHECK(u.m.scheme == UI_SCHEME_MONO && u.r.saves == 0u && !u.v.pick, "knob 2: nothing");
	/* the picker: sixteen, the one in force marked and selected */
	press(&u, K1);
	CHECK(u.v.pick && u.m.screen == S15_SCR_DISPLAY && u.v.nitems == UI_SCHEME_COUNT &&
	      ui_view_selected(&u.v) == UI_SCHEME_MONO + 1u && u.v.soft[0].kind == UI_SOFT_BACK &&
	      u.v.soft[3].kind == UI_SOFT_SELECT, "the picker, on Mono");
	for (unsigned i = 0; i < UI_SCHEME_COUNT; i++) {
		const char *name = ui_scheme_name((enum ui_scheme)i);

		r = item(&u.v, i + 1u);
		CHECK(r != NULL && strncmp(r->text, name, strlen(name) ) == 0 &&
		      (strstr(r->text, "In use") != NULL) == (i == UI_SCHEME_MONO),
		      "row %u: \"%s\"", i, r != NULL ? r->text : "");
	}
	/* a turn shows the scheme, writes nothing */
	ui_view_turn(&u.v, 1, 2);
	CHECK(u.v.scheme == UI_SCHEME_NIGHT && u.m.scheme == UI_SCHEME_MONO && u.r.saves == 0u,
	      "Night shown, not kept");
	ui_view_turn(&u.v, 2, 40);
	CHECK(u.v.scheme == UI_SCHEME_MINT && ui_view_selected(&u.v) == UI_SCHEME_COUNT,
	      "knob 2 too, to the last");
	/* back: the look as it was */
	press(&u, M1);
	CHECK(!u.v.pick && u.m.screen == S15_SCR_DISPLAY && u.v.scheme == UI_SCHEME_MONO &&
	      u.m.scheme == UI_SCHEME_MONO && u.r.saves == 0u && ui_view_selected(&u.v) == 3u,
	      "back: Mono, nothing written");
	/* Select keeps it, once */
	press(&u, K1);
	CHECK(u.v.pick && ui_view_selected(&u.v) == UI_SCHEME_MONO + 1u, "on Mono again");
	ui_view_turn(&u.v, 1, 5);
	CHECK(u.v.scheme == UI_SCHEME_GLACIER, "Glacier shown");
	press(&u, M4);
	CHECK(!u.v.pick && u.m.scheme == UI_SCHEME_GLACIER && u.v.scheme == UI_SCHEME_GLACIER &&
	      u.r.saves == 1u && u.r.saved.scheme == UI_SCHEME_GLACIER &&
	      strcmp(item(&u.v, 3)->text, "Color scheme\tGlacier") == 0, "kept: Glacier, saved");
	/* the knob's click keeps as well; the one in force writes nothing */
	press(&u, K1);
	CHECK(strstr(item(&u.v, UI_SCHEME_GLACIER + 1u)->text, "In use") != NULL, "marked");
	press(&u, K1);
	CHECK(!u.v.pick && u.r.saves == 1u, "the same kept: nothing written");
	/* M2 and M3 do nothing there; a host's 3 under the picker steps the
	 * menu's scheme (this start only), and the picker ends */
	press(&u, K1);
	ui_view_turn(&u.v, 1, 1);
	CHECK(u.v.scheme == UI_SCHEME_PHOSPHOR, "Phosphor shown");
	press(&u, M2);
	press(&u, M3);
	CHECK(u.v.pick && u.r.saves == 1u, "M2, M3: nothing");
	s15_menu_host_event(&u.m, digit_key(3), true);
	s15_menu_host_event(&u.m, digit_key(3), false);
	ui_view_sync(&u.v);
	CHECK(!u.v.pick && u.m.scheme == UI_SCHEME_PHOSPHOR && u.v.scheme == UI_SCHEME_PHOSPHOR &&
	      u.r.saves == 1u, "a host's 3: the next after Glacier, the picker gone");
	/* a look set by hand stands until the settings change */
	ui_view_set_look(&u.v, UI_SCHEME_PAPER);
	ui_view_sync(&u.v);
	CHECK(u.v.scheme == UI_SCHEME_PAPER, "set by hand");
	press(&u, K1);
	press(&u, M4);
	CHECK(u.v.scheme == UI_SCHEME_PHOSPHOR && u.r.saves == 1u, "the picker kept the same");
	press(&u, K1);
	ui_view_turn(&u.v, 1, 1);
	press(&u, M4);
	CHECK(u.v.scheme == UI_SCHEME_GRAPE && u.m.scheme == UI_SCHEME_GRAPE && u.r.saves == 2u,
	      "the settings' again");
	/* knob 2 on Settings' items that are no switch: nothing */
	press(&u, M1);
	CHECK(u.m.screen == S15_SCR_SETTINGS, "back on Settings");
	CHECK(to(&u, 4), "Power");
	ui_view_turn(&u.v, 2, 1);
	CHECK(u.m.screen == S15_SCR_SETTINGS && u.r.saves == 2u, "no step off Display");
	/* the factory reset's clear: the defaults, and the look with them */
	press(&u, M4);
	CHECK(to(&u, 7), "factory reset");
	key(&u, K1, true);
	later(&u, S15_HOLD_MS);
	key(&u, K1, false);
	CHECK(u.r.clears == 1u && u.m.scheme == UI_SCHEME_MONO && u.v.scheme == UI_SCHEME_MONO,
	      "the defaults' look after a clear");
}

/* The view's own keys, and the soft keys' bar only where a soft key is. */
static void test_takes(void)
{
	static struct unit u;
	static const unsigned mine[] = { M1, M2, M3, M4, K1, K2, K3, K4 };
	static const unsigned others[] = { D5, D6, D7, D8, 0x00, 0x05, 0x10, 0x16 };

	setup(&u, 0);
	for (size_t i = 0; i < sizeof mine / sizeof mine[0]; i++)
		CHECK(ui_view_takes(&u.v, mine[i]), "takes 0x%02x", mine[i]);
	for (size_t i = 0; i < sizeof others / sizeof others[0]; i++)
		CHECK(!ui_view_takes(&u.v, others[i]), "leaves 0x%02x", others[i]);
	CHECK(!ui_view_takes(&u.v, S15_NKEYS) && !ui_view_takes(&u.v, 0xFFu), "out of range");
}

static void test_keys_row(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	press(&u, M2);
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_UPGRADE, "upgrade");
	s15_console_clear(&u.m.con);
	s15_console_add(&u.m.con, S15_ST_TEXT, "A picture");
	s15_console_add(&u.m.con, S15_ST_KEYS,
			"`6` Restart   `shift` + `2` Other   `8` Cancel");
	u.m.changes++;
	ui_view_sync(&u.v);
	CHECK(u.v.soft[0].kind == UI_SOFT_BACK && strcmp(u.v.soft[0].label, "Cancel") == 0,
	      "8 on M1: \"%s\"", u.v.soft[0].label);
	CHECK(u.v.soft[1].kind == UI_SOFT_KEY && u.v.soft[1].digit == 6u &&
	      strcmp(u.v.soft[1].label, "Restart") == 0, "6 on M2: \"%s\"", u.v.soft[1].label);
	CHECK(u.v.nrows == 2u && strcmp(u.v.row[1].text, "shift + 2 Other") == 0,
	      "the chord stays text: \"%s\"", u.v.row[1].text);
}

static void test_passthrough(void)
{
	static struct unit u;

	setup(&u, 0);
	start(&u);
	/* a key the view does not take: the menu's 5, System */
	press(&u, D5);
	CHECK(u.m.screen == S15_SCR_SYSTEM, "5 opened System");
	CHECK(to(&u, 1), "Key test");
	press(&u, K1);
	CHECK(u.m.keytest && u.v.passthrough, "key test");
	press(&u, M1);
	press(&u, K2);
	ui_view_turn(&u.v, 1, 3);
	CHECK(u.m.keytest, "still in the key test");
}

static void test_stale(void)
{
	static struct unit u;
	uint8_t down[(S15_NKEYS + 7u) / 8u];

	setup(&u, 0);
	memset(down, 0, sizeof down);
	down[M4 / 8] = (uint8_t)(1u << (M4 % 8));
	down[D5 / 8] = (uint8_t)(down[D5 / 8] | 1u << (D5 % 8));
	down[K1 / 8] = (uint8_t)(down[K1 / 8] | 1u << (K1 % 8));
	ui_view_keys_down(&u.v, down);
	start(&u);
	key(&u, M4, false);
	key(&u, D5, false);
	key(&u, K1, false);
	CHECK(u.m.screen == S15_SCR_MAIN && ui_view_tab(&u.v) == UI_TAB_BOOT, "nothing acted");
	press(&u, M4);
	CHECK(u.m.screen == S15_SCR_SYSTEM, "M4 acts after its release");
	/* before the first screen, a key does nothing */
	setup(&u, 0);
	key(&u, M4, true);
	start(&u);
	key(&u, M4, false);
	CHECK(u.m.screen == S15_SCR_MAIN, "a key before the start");
}

/* ---- motion --------------------------------------------------------- */

static void test_motion(void)
{
	static struct unit u;
	uint32_t c;
	int32_t at;

	setup(&u, 0);
	start(&u);
	press(&u, M3);
	CHECK(ui_view_animating(&u.v), "the tab slides");
	later(&u, 1000);
	CHECK(!ui_view_animating(&u.v), "and stops");
	c = ui_view_changes(&u.v);
	later(&u, 1000);
	CHECK(ui_view_changes(&u.v) == c, "no change at rest");
	CHECK(to(&u, 3) && ui_view_tab(&u.v) == UI_TAB_SETTINGS, "Display, the first item");
	later(&u, 1000);
	ui_view_turn(&u.v, 1, 1);
	CHECK(ui_view_changes(&u.v) != c && ui_view_animating(&u.v), "a turn moves");
	/* a turn during the glide goes on from where the highlight is */
	later(&u, 40);
	at = ui_tween_at(&u.v.t_sel, u.now);
	CHECK(at > 0 && at < 1024, "under way: %d", (int)at);
	ui_view_turn(&u.v, 1, 1);
	CHECK(ui_tween_at(&u.v.t_sel, u.now) == at && u.v.t_sel.to == 2 * 1024,
	      "retargeted from %d", (int)at);
	/* time moves it, however few the frames */
	later(&u, 1000);
	CHECK(ui_tween_at(&u.v.t_sel, u.now) == 2 * 1024 && !ui_view_animating(&u.v), "there");
	ui_view_set_motion(&u.v, false);
	ui_view_turn(&u.v, 1, 1);
	CHECK(!ui_view_animating(&u.v), "no motion");
}

/* The highlight follows the selection critically damped: from rest a soft
 * start with no overshoot, about a third of the way after one TE period,
 * over two thirds after two, nearly there at 64 ms and at rest by 90 ms;
 * retargeted, it goes on from where it is with its velocity. */
static void test_follow(void)
{
	static struct unit u;
	int32_t last = 0, at, before, after;

	setup(&u, 0);
	start(&u);
	press(&u, M3);
	later(&u, 1000);
	CHECK(ui_view_selected(&u.v) != 0u && u.v.sel == 0u, "Settings, the first item");
	ui_view_turn(&u.v, 1, 1);
	for (uint32_t ms = 1; ms <= 200u; ms++) {
		later(&u, 1);
		at = ui_tween_at(&u.v.t_sel, u.now);
		CHECK(at >= last && at <= 1024, "%u ms: %d after %d", ms, (int)at, (int)last);
		last = at;
		if (ms == 17u)
			CHECK(at > 320 && at < 420, "one period: %d", (int)at);
		if (ms == 33u)
			CHECK(at > 680 && at < 770, "two: %d", (int)at);
		if (ms == 64u)
			CHECK(at > 950, "64 ms: %d", (int)at);
		if (ms == 90u)
			CHECK(at == 1024 && !ui_view_animating(&u.v), "at rest");
	}
	/* a second turn mid-way: no jump, and still moving forward */
	ui_view_turn(&u.v, 1, 1);
	later(&u, 20);
	before = ui_tween_at(&u.v.t_sel, u.now);
	ui_view_turn(&u.v, 1, 1);
	CHECK(ui_tween_at(&u.v.t_sel, u.now) == before, "retargeted where it is");
	later(&u, 1);
	after = ui_tween_at(&u.v.t_sel, u.now);
	CHECK(after > before + 10, "its velocity kept: %d to %d", (int)before, (int)after);
	/* a fast spin, a step each 12 ms: the highlight keeps up, within two
	 * items, and ends on the item */
	for (unsigned i = 0; i < 5u; i++) {
		ui_view_turn(&u.v, 1, -1);
		later(&u, 12);
		at = ui_tween_at(&u.v.t_sel, u.now);
		CHECK(at - (int32_t)u.v.sel * 1024 < 2 * 1024 && at >= (int32_t)u.v.sel * 1024 - 1024,
		      "spin %u: %d for %u", i, (int)at, u.v.sel);
	}
	later(&u, 300);
	CHECK(ui_tween_at(&u.v.t_sel, u.now) == (int32_t)u.v.sel * 1024 && !ui_view_animating(&u.v),
	      "on the item");
	/* motion off: at once */
	ui_view_set_motion(&u.v, false);
	ui_view_turn(&u.v, 1, 1);
	CHECK(ui_tween_at(&u.v.t_sel, u.now) == (int32_t)u.v.sel * 1024, "no motion");
}

/* Several steps in one turn move the selection by all of them, held at the
 * list's ends; none lost, none doubled, no wrap. */
static void test_turn_steps(void)
{
	static struct unit u;
	unsigned n;

	setup(&u, 0);
	start(&u);
	press(&u, M3);
	later(&u, 1000);
	n = u.v.nitems;
	CHECK(n >= 5u, "Settings has %u items", n);
	ui_view_turn(&u.v, 1, 3);
	CHECK(u.v.sel == 3u, "three steps: %u", u.v.sel);
	ui_view_turn(&u.v, 3, -2);
	CHECK(u.v.sel == 1u, "two back: %u", u.v.sel);
	ui_view_turn(&u.v, 4, 100);
	CHECK(u.v.sel == n - 1u, "held at the end: %u", u.v.sel);
	ui_view_turn(&u.v, 1, 1);
	CHECK(u.v.sel == n - 1u, "no wrap");
	ui_view_turn(&u.v, 1, -100);
	CHECK(u.v.sel == 0u, "held at the start");
	ui_view_turn(&u.v, 1, -1);
	CHECK(u.v.sel == 0u, "no wrap back");
	for (unsigned i = 0; i < n - 1u; i++)
		ui_view_turn(&u.v, 1, 1);
	CHECK(u.v.sel == n - 1u, "one at a time: %u", u.v.sel);
}

/* ---- frames --------------------------------------------------------- */

static uint8_t fb_a[S13C_FRAME_BYTES], fb_b[S13C_FRAME_BYTES];
static struct wb_display disp_a, disp_b;

static void render(struct unit *u, struct wb_display *d)
{
	ui_view_render(&u->v, wb_display_gfx(d), &wb_display_geometry);
}

/* Screen pixel (x, y) of a frame buffer. */
static uint16_t pixel(const uint8_t *fb, unsigned x, unsigned y)
{
	const uint8_t *p = &fb[2u * ((WB_DISPLAY_W - 1u - x) * S13C_FRAME_W + y)];

	return (uint16_t)(p[0] << 8 | p[1]);
}

/* A frame that only a motion changed draws its band alone, and the frames
 * end as one drawn whole would. */
static void test_frames(void)
{
	static struct unit u;

	wb_display_init(&disp_a, fb_a);
	wb_display_init(&disp_b, fb_b);
	for (unsigned scheme = 0; scheme < 2u; scheme++) {
		setup(&u, 0);
		u.boot.settings.scheme = (uint8_t)(scheme == 0u ? UI_SCHEME_MONO : UI_SCHEME_NIGHT);
		start(&u);
		render(&u, &disp_a);
		press(&u, M3);		/* the tab line slides */
		render(&u, &disp_a);
		for (unsigned i = 0; i < 6u; i++) {
			later(&u, 33);
			ui_view_turn(&u.v, 1, i < 3u ? 1 : -1);
			render(&u, &disp_a);
			later(&u, 33);
			render(&u, &disp_a);
		}
		later(&u, 1000);
		render(&u, &disp_a);
		CHECK(u.v.held[0].ok && u.v.held[0].epoch == u.v.epoch, "drawn");
		ui_view_repaint(&u.v);
		render(&u, &disp_b);
		CHECK(memcmp(fb_a, fb_b, sizeof fb_a) == 0, "scheme %u: the bands drew the frame",
		      scheme);
	}

}

/*
 * Two frame buffers: each frame drawn into the buffer that holds the frame
 * before the last, its band covering what moved since that frame, ends as
 * one drawn whole would, through turns, glides, the scroll of a long list,
 * a tab's slide and a sheet.
 */
static uint8_t fb_c[S13C_FRAME_BYTES];
static struct wb_display disp_c;

static unsigned bands;

static void twin_frame(struct unit *u, unsigned *k, unsigned *checked)
{
	struct unit c;
	struct wb_display *d = *k == 0u ? &disp_a : &disp_b;
	const uint8_t *fb = *k == 0u ? fb_a : fb_b;
	const struct ui_view_held *h = &u->v.held[*k];

	bands += h->ok && h->epoch == u->v.epoch && h->menu == s15_menu_changes(&u->m);

	ui_view_set_target(&u->v, *k);
	render(u, d);
	c = *u;
	wire(&c);
	ui_view_repaint(&c.v);
	ui_view_set_target(&c.v, 0);
	render(&c, &disp_c);
	CHECK(memcmp(fb, fb_c, sizeof fb_c) == 0, "frame %u in buffer %u: not as drawn whole",
	      *checked, *k);
	(*checked)++;
	*k ^= 1u;
}

static void test_twin_bands(void)
{
	static struct unit u;
	unsigned k = 0, checked = 0;

	bands = 0;
	wb_display_init(&disp_a, fb_a);
	wb_display_init(&disp_b, fb_b);
	wb_display_init(&disp_c, fb_c);
	setup(&u, 6);
	start(&u);
	twin_frame(&u, &k, &checked);
	twin_frame(&u, &k, &checked);
	press(&u, M4);			/* System: its slide */
	for (unsigned i = 0; i < 4u; i++) {
		later(&u, 17);
		twin_frame(&u, &k, &checked);
	}
	/* turns while the highlight glides, a frame each period */
	for (unsigned i = 0; i < 12u; i++) {
		if (i % 3u == 0u)
			ui_view_turn(&u.v, 1, i < 6u ? 1 : -1);
		later(&u, 17);
		twin_frame(&u, &k, &checked);
	}
	/* a long list: the packs, scrolled */
	CHECK(to(&u, 5), "packs");
	press(&u, K1);
	later(&u, 300);
	twin_frame(&u, &k, &checked);
	twin_frame(&u, &k, &checked);
	for (unsigned i = 0; i < 16u; i++) {
		if (i < 8u)
			ui_view_turn(&u.v, 1, 1);
		later(&u, 17);
		twin_frame(&u, &k, &checked);
	}
	later(&u, 500);
	twin_frame(&u, &k, &checked);
	twin_frame(&u, &k, &checked);
	CHECK(checked == 38u && bands >= 20u, "%u frames, %u bands", checked, bands);
}

/* ---- the scroll: every row can be brought into view ------------------ */

/* A frame drawn, its motion let settle, and a frame again: the list at the
 * scroll it went to. */
static void settle(struct unit *u)
{
	render(u, &disp_a);
	later(u, 1000);
	render(u, &disp_a);
}

/* The rows whole in view at the list's scroll, marked in seen. */
static void mark_seen(const struct unit *u, bool seen_rows[])
{
	const struct ui_view *v = &u->v;
	const int s = v->scroll_to > 0 ? v->scroll_to : 0;

	for (unsigned i = 0; i < v->lay_n; i++)
		if (v->lay_top[i] >= s && v->lay_top[i] + v->lay_h[i] <= s + v->lay_view)
			seen_rows[i] = true;
}

/* Knob 1 from the screen's top to its end and back: every row whole in
 * view at some step, the end reached each way, the scroll at 0 again at the
 * top, and on the way down the selection never past an item not shown. */
static void scroll_walk(struct unit *u, const char *what)
{
	struct ui_view *v = &u->v;
	bool seen_rows[UI_VIEW_ROWS];
	unsigned n, steps;

	memset(seen_rows, 0, sizeof seen_rows);
	wb_display_init(&disp_a, fb_a);
	settle(u);
	if (v->passthrough || v->no_keys)
		return;
	CHECK(v->lay_ok && v->lay_n == v->nrows, "%s: laid out", what);
	n = v->nrows;
	/* to the top first */
	for (steps = 0; steps < 4u * UI_VIEW_ROWS; steps++) {
		mark_seen(u, seen_rows);
		ui_view_turn(v, 1, -1);
		settle(u);
	}
	mark_seen(u, seen_rows);
	CHECK(v->scroll_to <= 0, "%s: at the top, scroll %d", what, v->scroll_to);
	CHECK(v->nitems == 0u || v->sel == 0u, "%s: the first item at the top", what);
	for (steps = 0; steps < 4u * UI_VIEW_ROWS; steps++) {
		const unsigned was = v->sel;

		ui_view_turn(v, 1, 1);
		settle(u);
		CHECK(v->nitems == 0u || v->sel <= was + 1u, "%s: the selection jumped", what);
		mark_seen(u, seen_rows);
	}
	CHECK(v->lay_total <= v->lay_view || v->scroll_to == v->lay_total - v->lay_view,
	      "%s: at the end, scroll %d of %d", what, v->scroll_to, v->lay_total - v->lay_view);
	CHECK(v->nitems == 0u || v->sel + 1u == v->nitems, "%s: the last item at the end", what);
	for (steps = 0; steps < 4u * UI_VIEW_ROWS; steps++) {
		ui_view_turn(v, 1, -1);
		settle(u);
		mark_seen(u, seen_rows);
	}
	CHECK(v->scroll_to <= 0, "%s: back at the top, scroll %d", what, v->scroll_to);
	for (unsigned i = 0; i < n; i++)
		CHECK(seen_rows[i], "%s: row %u (\"%s\") never whole in view", what, i,
		      v->row[i].text);
}

/* Every screen test_screens reaches: on a copy. */
/* S-15.220: at the size in force every row's slot holds its text: as
 * tall as the body face at least, apart from gaps, and no row over the
 * next. S-15.221: Compact, an item 3 pixels over the body face and a text
 * row 2 under it, which its letters still clear. */
static void check_fit(const struct unit *u, const char *what)
{
	struct ui_gfx g;
	int body;

	memset(&g, 0, sizeof g);
	g.size = u->m.text_size;
	body = ui_face_height(&g, UI_FACE_BODY);
	CHECK(u->v.lay_ok && u->v.lay_n == u->v.nrows, "%s: laid out", what);
	for (unsigned i = 0; i < u->v.lay_n; i++) {
		const int least = !u->m.compact ? body :
				  u->v.row[i].kind == UI_ROW_ITEM ? body + 3 : body - 2;

		CHECK(u->v.row[i].kind == UI_ROW_GAP || u->v.lay_h[i] >= least,
		      "%s: row %u, %d high, under %d", what, i, u->v.lay_h[i], least);
		CHECK(i + 1u == u->v.lay_n ||
		      u->v.lay_top[i] + u->v.lay_h[i] <= u->v.lay_top[i + 1u],
		      "%s: row %u over the next", what, i);
	}
}

static void check_scroll(const struct unit *u)
{
	static struct unit c;
	char what[48];

	c = *u;
	wire(&c);
	snprintf(what, sizeof what, "screen %d tab %d size %u%s", (int)c.m.screen,
		 (int)ui_view_tab(&c.v), (unsigned)c.m.text_size, c.m.compact ? " compact" : "");
	scroll_walk(&c, what);
	check_fit(&c, what);
}

/* The screens whose rows outrun the room: Device Info's values above its
 * items, Battery, Developer, the Boot tab with and without OS files. The
 * first item brings every row before it into view, and a turn past it
 * scrolls on, a row at a time. */
static void scroll_at(unsigned size);
static void test_scroll_long(void);

static void test_scroll(void)
{
	for (unsigned k = 0; k < 2u * UI_SIZE_COUNT; k++) {
		compact_now = k >= UI_SIZE_COUNT;	/* S-15.221 */
		scroll_at(k % UI_SIZE_COUNT);
	}
	compact_now = false;
	for (unsigned size = 0; size < UI_SIZE_COUNT; size++) {
		size_now = size;
		test_scroll_long();
	}
	size_now = UI_SIZE_NORMAL;
}

static void scroll_at(unsigned size)
{
	static struct unit u;

	size_now = size;
	wb_display_init(&disp_a, fb_a);
	setup(&u, 0);
	start(&u);
	settle(&u);
	later(&u, 10);
	settle(&u);
	CHECK(u.r.lists == 1u, "the OS files read");
	scroll_walk(&u, "Boot with OS files");
	setup(&u, 0);
	u.r.no_files = true;
	start(&u);
	settle(&u);
	later(&u, 10);
	scroll_walk(&u, "Boot without OS files");

	setup(&u, 0);
	start(&u);
	CHECK(to(&u, 4), "Device info");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_INFO, "Device Info");
	settle(&u);
	/* at Small or Compact it may fit; the rest holds either way */
	CHECK(size == UI_SIZE_SMALL || compact_now || u.v.lay_total > u.v.lay_view,
	      "Device Info outruns the room");
	/* up from its first item: to the top, the values above it shown */
	CHECK(u.v.sel == 0u, "the first item");
	ui_view_turn(&u.v, 1, -1);
	settle(&u);
	ui_view_turn(&u.v, 1, -2 * (int)UI_VIEW_ROWS);
	settle(&u);
	CHECK(u.v.scroll_to <= 0 && u.v.sel == 0u, "Device Info at its top: %d", u.v.scroll_to);
	/* a click while the item is out of view shows it and does nothing */
	if (u.v.scroll_free) {
		press(&u, K1);
		CHECK(u.m.screen == S15_SCR_INFO && !u.v.scroll_free, "shown, not chosen");
	}
	scroll_walk(&u, "Device Info");
	CHECK(to(&u, 2), "Battery");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_BATTERY, "Battery");
	scroll_walk(&u, "Battery");

	setup(&u, 0);
	start(&u);
	CHECK(to(&u, 3), "Developer menu");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_FACTORY, "Developer");
	scroll_walk(&u, "Developer");
}

/* A screen of the given rows ("" a text row, else an item's line), shown
 * on Device Info's second page. */
static void long_screen(struct unit *u, const char *const rows[], size_t n, bool notice)
{
	setup(u, 0);
	start(u);
	CHECK(to(u, 4), "Device info");
	press(u, K1);
	press(u, K1);
	CHECK(u->m.screen == S15_SCR_INFO2, "Device Info's second page");
	u->m.option_on = notice;
	s15_console_clear(&u->m.con);
	for (size_t i = 0; i < n; i++)
		s15_console_add(&u->m.con, rows[i][0] == '\0' ? S15_ST_TEXT : S15_ST_ITEM,
				rows[i][0] == '\0' ? "Some information" : rows[i]);
	u->m.changes++;
	ui_view_sync(&u->v);
}

/* Rows that are no item, more than the room holds: before the first item,
 * between two items, and on a screen without items. */
static void test_scroll_long(void)
{
	static struct unit u;
	static const char *const before[] = { "", "", "", "", "", "", "", "", "1 One" };
	static const char *const between[] = { "1 One", "", "", "", "", "", "", "", "2 Two" };
	static const char *const none[] = { "", "", "", "", "", "", "", "", "" };

	long_screen(&u, before, 9, true);
	settle(&u);
	CHECK(u.v.nitems == 1u && u.v.lay_total > u.v.lay_view && u.v.scroll_to > 0,
	      "the item shown, the rows before it cut");
	ui_view_turn(&u.v, 1, -1);
	settle(&u);
	CHECK(u.v.scroll_free && u.v.scroll_to == u.v.lay_total - u.v.lay_view - u.v.lay_step,
	      "a row back: %d", u.v.scroll_to);
	scroll_walk(&u, "rows before the item");
	long_screen(&u, between, 9, true);
	settle(&u);
	CHECK(u.v.nitems == 2u && u.v.lay_top[u.v.item[1]] > u.v.lay_view,
	      "the items more than a room apart");
	ui_view_turn(&u.v, 1, 1);
	settle(&u);
	CHECK(u.v.sel == 0u && u.v.scroll_free, "a row down, the selection kept");
	scroll_walk(&u, "rows between the items");
	long_screen(&u, none, 9, true);
	settle(&u);
	CHECK(u.v.nitems == 0u && u.v.lay_total > u.v.lay_view, "no item, more than the room");
	scroll_walk(&u, "no item");
}

/* ---- the number keys' digits (S-15.219) ---------------------------- */

#define SHIFT 0x37u
#define TEMPO 0x01u

/* Each item's digit shown: its console row's digit, none for an OS file's
 * row or the scheme picker's. */
static void check_keys(const struct unit *u, const char *what)
{
	const struct ui_view *v = &u->v;

	for (unsigned i = 0; i < v->nitems; i++) {
		const struct ui_row *r = &v->row[v->item[i]];

		if (v->pick || r->digit >= UI_VIEW_FILE)
			CHECK(r->key == 0u, "%s: \"%s\" has digit %u", what, r->text, r->key);
		else
			CHECK(r->key == r->digit && console_item(&u->m, r->digit),
			      "%s: \"%s\" digit %u, the console's %u", what, r->text, r->key,
			      r->digit);
	}
}

static void test_digits(void)
{
	static struct unit u;
	static uint8_t off[S13C_FRAME_BYTES];
	uint8_t down[(S15_NKEYS + 7u) / 8u];

	wb_display_init(&disp_a, fb_a);
	setup(&u, 0);
	/* the keys: shift and tempo on the OP-XY; no project key recorded */
	for (unsigned k = 0; k < S15_NKEYS; k++)
		CHECK(ui_view_digits_key(&u.v, k) == (k == SHIFT || k == TEMPO), "key 0x%02x", k);
	CHECK(!ui_view_digits_key(&u.v, WB_KEY_NONE), "none");
	start(&u);
	CHECK(!ui_view_digits(&u.v), "off at the start");
	settle(&u);
	later(&u, 10);
	settle(&u);
	check_keys(&u, "Boot");
	memcpy(off, fb_a, sizeof off);
	/* each press turns them on or off; the menu has shift as well */
	key(&u, SHIFT, true);
	CHECK(ui_view_digits(&u.v) && u.m.shift, "shift: on, the menu's shift down");
	key(&u, SHIFT, true);
	CHECK(ui_view_digits(&u.v), "a repeated down: no change");
	key(&u, SHIFT, false);
	CHECK(!u.m.shift, "the menu's shift up");
	settle(&u);
	CHECK(memcmp(off, fb_a, sizeof off) != 0, "drawn otherwise");
	/* only the icons' place differs */
	for (unsigned y = 0; y < 198u; y++)
		for (unsigned x = 46; x < 480u; x++)
			if (pixel(off, x, y) != pixel(fb_a, x, y)) {
				CHECK(false, "(%u, %u) changed", x, y);
				y = 198u;
				break;
			}
	press(&u, TEMPO);
	CHECK(!ui_view_digits(&u.v), "tempo: off");
	settle(&u);
	CHECK(memcmp(off, fb_a, sizeof off) == 0, "as before");
	press(&u, TEMPO);
	CHECK(ui_view_digits(&u.v), "tempo: on");
	/* kept on every tab and screen below them */
	press(&u, M3);
	check_keys(&u, "Settings");
	CHECK(ui_view_digits(&u.v), "on in Settings");
	CHECK(to(&u, 3), "Display");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_DISPLAY, "Display");
	check_keys(&u, "Display");
	press(&u, K1);		/* the scheme picker: no digits of the menu's */
	CHECK(u.v.pick, "the picker");
	check_keys(&u, "the picker");
	press(&u, M1);
	press(&u, M1);
	press(&u, M4);
	check_keys(&u, "System");
	CHECK(ui_view_digits(&u.v), "still on");
	press(&u, SHIFT);
	CHECK(!ui_view_digits(&u.v), "off");

	/* never a hold: shift on Factory reset selected arms nothing */
	CHECK(to(&u, 7), "Factory reset");
	key(&u, SHIFT, true);
	CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u, "shift armed nothing");
	later(&u, S15_HOLD_MS);
	key(&u, SHIFT, false);
	CHECK(u.r.clears == 0u, "no reset");
	press(&u, SHIFT);	/* off again */
	CHECK(!ui_view_digits(&u.v), "off");
	/* during a click's hold: each ends it and turns nothing */
	{
		static const unsigned keys[] = { SHIFT, TEMPO };

		for (size_t i = 0; i < 2u; i++) {
			sheet_hold(&u, 7, 2000, false);
			press(&u, keys[i]);
			CHECK(u.m.armed == S15_ARM_NONE && ui_view_sheet(&u.v) == 0u &&
			      !ui_view_digits(&u.v), "0x%02x ended the click's hold, no digits",
			      keys[i]);
			later(&u, S15_HOLD_MS);
			key(&u, K1, false);
			CHECK(u.r.clears == 0u, "0x%02x: no reset", keys[i]);
		}
	}
	/* during the number key's own hold */
	key(&u, D7, true);
	CHECK(u.m.armed == S15_ARM_RESET, "7 held");
	press(&u, TEMPO);
	CHECK(u.m.armed == S15_ARM_NONE && !ui_view_digits(&u.v), "tempo ended 7's hold");
	later(&u, S15_HOLD_MS);
	key(&u, D7, false);
	CHECK(u.r.clears == 0u, "no reset after tempo");
	/* during a long operation: nothing */
	s15_menu_hold(&u.m);
	press(&u, SHIFT);
	CHECK(!ui_view_digits(&u.v), "held: nothing");
	s15_menu_release(&u.m);
	/* the key test draws itself: nothing */
	CHECK(to(&u, 1), "Key test");
	press(&u, K1);
	CHECK(u.m.keytest && u.v.passthrough, "key test");
	press(&u, TEMPO);
	CHECK(!ui_view_digits(&u.v), "key test: nothing");

	/* down at the start: nothing until up and down again */
	setup(&u, 0);
	memset(down, 0, sizeof down);
	down[SHIFT / 8u] = (uint8_t)(1u << (SHIFT % 8u));
	ui_view_keys_down(&u.v, down);
	start(&u);
	key(&u, SHIFT, true);
	key(&u, SHIFT, false);
	CHECK(!ui_view_digits(&u.v), "down at the start: nothing");
	press(&u, SHIFT);
	CHECK(ui_view_digits(&u.v), "after its release");
	/* before the first screen: nothing */
	setup(&u, 0);
	key(&u, TEMPO, true);
	start(&u);
	key(&u, TEMPO, false);
	CHECK(!ui_view_digits(&u.v), "before the first screen: nothing");
	/* the OP-1F: shift alone */
	ui_view_init(&u.v, &u.m, &wb_device_op1f);
	for (unsigned k = 0; k < S15_NKEYS; k++)
		CHECK(ui_view_digits_key(&u.v, k) == (k == wb_device_op1f.keys.shift),
		      "OP-1F key 0x%02x", k);
}

/* No header: a tab's page starts its rows at the top; protected writes on
 * shows its notice at the top of every screen, in the danger color. */
static void test_top(void)
{
	static struct unit u;
	const struct ui_palette *p;

	wb_display_init(&disp_a, fb_a);
	setup(&u, 0);
	u.boot.settings.scheme = UI_SCHEME_AMBER;
	start(&u);
	p = ui_palette(UI_SCHEME_AMBER);
	render(&u, &disp_a);
	CHECK(pixel(fb_a, 300, 3) == p->bg, "no header on Boot");
	press(&u, M3);
	CHECK(to(&u, 2), "Protected writes");
	press(&u, K1);
	sheet_hold(&u, 2, S15_HOLD_MS, true);
	later(&u, 1000);
	CHECK(u.r.option_on == 1u, "on");
	render(&u, &disp_a);
	CHECK(pixel(fb_a, 300, 4) == p->danger, "the notice");
	if (u.m.screen != S15_SCR_SETTINGS)
		press(&u, M1);
	CHECK(u.m.screen == S15_SCR_SETTINGS, "Settings");
	later(&u, 1000);
	render(&u, &disp_a);
	CHECK(pixel(fb_a, 300, 4) == p->danger, "the notice on Settings");
	/* every item one row: a dim line the menu writes under one is a row */
	CHECK(to(&u, 4), "Power");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_POWER, "Power");
	{
		bool dim = false;

		for (unsigned i = 0; i < u.v.nrows; i++)
			dim |= u.v.row[i].kind == UI_ROW_TEXT && u.v.row[i].style == S15_ST_DIM;
		CHECK(dim, "the dim lines are rows");
	}
	/* a hold's sheet keeps its line */
	press(&u, M1);
	press(&u, M4);
	CHECK(to(&u, 7), "factory reset");
	key(&u, K1, true);
	CHECK(ui_view_sheet(&u.v) == 7u && u.v.sheet_help[0] != '\0', "the sheet's line");
	key(&u, K1, false);
	CHECK(ui_view_sheet(&u.v) == 0u && u.r.clears == 0u, "let go: closed");
	/* Device Info names the running slot, which no header shows */
	press(&u, M1);
	press(&u, M1);
	CHECK(to(&u, 4), "Device info");
	press(&u, K1);
	CHECK(u.m.screen == S15_SCR_INFO, "Device Info");
	{
		bool slot = false;

		for (unsigned i = 0; i < u.v.nrows; i++)
			slot |= u.v.row[i].kind == UI_ROW_TEXT &&
				strncmp(u.v.row[i].text, "Running\tSlot ", 13) == 0;
		CHECK(slot, "the running slot");
	}
}

int main(void)
{
	test_screens();
	test_goto();
	test_tabs();
	test_selection_kept();
	test_factory_reset();
	test_format();
	test_protected_writes();
	test_os_file();
	test_select();
	test_knob2();
	test_display();
	test_takes();
	test_keys_row();
	test_passthrough();
	test_stale();
	test_motion();
	test_follow();
	test_turn_steps();
	test_frames();
	test_twin_bands();
	test_top();
	test_scroll();
	test_digits();
	return check_done("test_ui_view");
}
