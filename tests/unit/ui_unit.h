/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * A boot menu, its view and a fake environment that records what the menu
 * does, for the view's tests: one unit, copied to try a key.
 */
#ifndef WAFFLE_TESTS_UI_UNIT_H
#define WAFFLE_TESTS_UI_UNIT_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "waffle/boot/device.h"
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
	const uint16_t *logo_px;	/* a dropped picture, or none */
	unsigned logo_saves;
	unsigned usb[32], n_usb;
	unsigned format, osw, clears, option_on, option_off, removes, os_file, saves, volcal;
	unsigned leds;
	unsigned lists;		/* the OS files read */
	bool no_files;
	unsigned files;		/* that many OS files in place of the two */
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

static inline struct rec *R(void *c) { return (struct rec *)c; }

static inline void e_usb(void *c, enum s15_usb_set s)
{
	if (R(c)->n_usb < 32u)
		R(c)->usb[R(c)->n_usb++] = (unsigned)s;
}

static inline void e_volcal(void *c) { R(c)->volcal++; }
static inline void e_none(void *c) { (void)c; }
static inline void e_leds(void *c, bool start) { (void)start; R(c)->leds++; }
static inline bool e_false(void *c) { (void)c; return false; }

static inline bool e_dir(void *c, const char *path)
{
	return R(c)->npacks != 0u && strcmp(path, "/yaffs2/content/dlc") == 0;
}

static inline bool e_pack(void *c, size_t i, char name[S15_NAME_MAX + 1])
{
	if (i >= R(c)->npacks)
		return false;
	snprintf(name, S15_NAME_MAX + 1, "pack-%u", (unsigned)i + 1u);
	return true;
}

static inline size_t e_manifest(void *c, const char *dir, uint8_t *buf, size_t max)
{
	(void)c; (void)dir; (void)buf; (void)max;
	return 0;
}

static inline bool e_remove(void *c, const char *path) { (void)path; R(c)->removes++; return true; }
static inline bool e_format(void *c) { R(c)->format++; return true; }

static inline void e_osw(void *c, struct s15_osw_end *end)
{
	R(c)->osw++;
	end->result = S15_OSW_OK;
	end->target = 2u;
}

static inline void e_option(void *c, bool on)
{
	if (on)
		R(c)->option_on++;
	else
		R(c)->option_off++;
}

static inline enum s15_store_save e_settings(void *c, const struct s15_settings *s,
				      struct s15_settings *now)
{
	R(c)->saves++;
	R(c)->saved = *s;
	*now = *s;
	return S15_STORE_SAVED;
}

static inline enum s15_store_save e_clear(void *c) { R(c)->clears++; return S15_STORE_SAVED; }

static inline void e_logo_state(void *c, struct s15_logo *out)
{
	(void)c;
	out->state = S15_LOGO_BUILTIN;
	out->room = 126976u;
	out->stored = 0;
}

static inline void e_logo_load(void *c, struct s15_logo_pic *out)
{
	memset(out, 0, sizeof *out);
	out->result = R(c)->logo_px != NULL ? S15_LOGO_READY : S15_LOGO_NONE;
	out->px = R(c)->logo_px;
	out->size = 4096u;
	out->room = 8192u;
}

static inline enum s15_store_save e_logo_save(void *c)
{
	R(c)->logo_saves++;
	return S15_STORE_SAVED;
}

static inline enum s15_store_save e_saved(void *c) { (void)c; return S15_STORE_SAVED; }

static inline bool e_os_files(void *c, struct s15_os_files *out)
{
	R(c)->lists++;
	if (R(c)->no_files)
		return true;
	for (unsigned i = 0; i < R(c)->files; i++) {
		char name[24];

		snprintf(name, sizeof name, "os-%02u.ldr", i);
		s15_os_files_offer(out, name);
	}
	if (R(c)->files == 0u) {
		s15_os_files_offer(out, "op-xy-1.2.0.ldr");
		s15_os_files_offer(out, "op-xy-1.1.4.ldr");
	}
	for (unsigned i = 0; i < out->n; i++)
		out->size[i] = 5000000u;
	return true;
}

static inline void e_os_file(void *c, const char *path, unsigned place)
{
	(void)path; (void)place;
	R(c)->os_file++;
}

static inline enum s15_store_save e_key_save(void *c, const uint8_t *key, size_t n, bool *set)
{
	(void)c; (void)key;
	*set = n != 0u;
	return S15_STORE_SAVED;
}

static inline void e_power(void *c, bool confirm, uint8_t minutes)
{
	(void)c; (void)confirm; (void)minutes;
}

static inline bool e_true(void *c) { (void)c; return true; }

/* The pointers of a unit, after it was made or copied. */
static inline void wire(struct unit *u)
{
	u->m.env = &u->env;
	u->m.boot = &u->boot;
	u->env.ctx = &u->r;
	u->v.menu = &u->m;
}

/* The text size setup() gives (S-15.220). */
static unsigned size_now;
static bool compact_now;	/* S-15.221: the row spacing setup() sets */
static unsigned nav_now;	/* S-15.223: the navigation style setup() sets */

static inline void setup(struct unit *u, unsigned npacks)
{
	static const struct s15_env_ops env = {
		.usb_set = e_usb, .volcal_reset = e_volcal, .keytest_leds = e_leds,
		.volume_refused = e_false, .dir_exists = e_dir, .pack_dir = e_pack,
		.read_manifest = e_manifest, .remove_tree = e_remove, .erase_os_fat = e_none,
		.format = e_format, .os_write = e_osw, .reset_w7 = e_none,
		.system_info = e_none, .scan_now = e_none, .option = e_option,
		.settings_save = e_settings, .slave_lost = e_false, .continue_os = e_none,
		.settings_clear = e_clear, .logo_state = e_logo_state, .logo_disk = e_none,
		.logo_load = e_logo_load, .logo_save = e_logo_save, .logo_remove = e_saved,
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
	u->boot.settings.nav = (uint8_t)nav_now;
	u->boot.running_known = true;
	u->boot.running_slot = 1;
	s15_menu_init(&u->m, &wb_device_opxy, &u->boot, &u->env, NULL);
	ui_view_init(&u->v, &u->m, &wb_device_opxy);
	wire(u);
}

static inline void start(struct unit *u)
{
	s15_menu_tick(&u->m, u->now);
	s15_menu_start(&u->m);
	ui_view_tick(&u->v, u->now);
}

static inline void later(struct unit *u, uint32_t ms)
{
	u->now += ms;
	s15_menu_tick(&u->m, u->now);
	ui_view_tick(&u->v, u->now);
}

static inline void key(struct unit *u, unsigned k, bool down)
{
	ui_view_key(&u->v, k, down);
}

static inline void press(struct unit *u, unsigned k)
{
	key(u, k, true);
	key(u, k, false);
}

/* Knob 1 to the item of digit d; false when there is none. */
static inline bool to(struct unit *u, unsigned d)
{
	for (unsigned i = 0; i < 2u * UI_VIEW_ROWS; i++) {
		if (ui_view_selected(&u->v) == d)
			return true;
		ui_view_turn(&u->v, 1, i < UI_VIEW_ROWS ? -1 : 1);
	}
	return ui_view_selected(&u->v) == d;
}

/* The item of digit d, or NULL. */
static inline const struct ui_row *item(const struct ui_view *v, unsigned d)
{
	for (unsigned i = 0; i < v->nitems; i++)
		if (v->row[v->item[i]].digit == d)
			return &v->row[v->item[i]];
	return NULL;
}

/* Whether the console shows a row of digit d in an item's style. */
static inline bool console_item(const struct s15_menu *m, unsigned d)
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
static inline unsigned digit_key(unsigned d)
{
	for (unsigned i = 0; i < 3u; i++) {
		const unsigned k = wb_device_opxy.keys.digit[d - 1u][i];

		if (k != WB_KEY_NONE && !(d <= 4u && i == wb_device_opxy.keys.digit_knob))
			return k;
	}
	return WB_KEY_NONE;
}

#endif
