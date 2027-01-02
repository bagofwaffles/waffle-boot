/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Renders held-mode screens (S-15) and the hand-over frame (S-15.132)
 * with the bootloader's own drawing code into raw frame buffers, one file
 * per screen, for tools/ui-shots.sh to turn into the pictures of docs/ui/.
 * Host only; not part of the image.
 *
 *     ui-shots <directory> [mono]
 *
 * With `mono` the view's Amber frames are drawn in Mono, for the README's
 * tour; recovery has one look and stays in it.
 *
 * The view-*.raw frames are the boot menu as the view (waffle/ui/view.h)
 * draws it, keyed through the view.
 *
 * Each <directory>/<name>.raw is the frame window of S-13c.014 in
 * S-13c.015's byte order (224 columns by 480 rows, RGB565 high byte
 * first), as the panel would receive it.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The installer's screens (src/testos/installer_logic.c), its pure part. */
#define OPXY_TESTOS_CHECK 1
#define OPXY_TESTOS_INSTALLER 1
#include "../src/testos/check_logic.c"
#include "../src/testos/installer_logic.c"

#include "front/display/draw.h"
#include "front/start/start.h"
#include "waffle/boot/device.h"
#include "waffle/display/display.h"
#include "waffle/flash/logo.h"
#include "waffle/ui/form.h"
#include "waffle/ui/menu.h"
#include "waffle/ui/view.h"

/* This tree's version, from tools/ui-shots.sh: the pictures show it, slot 2
 * one patch older and an offered upgrade one patch newer. */
#if !defined(SHOT_MAJOR) || !defined(SHOT_MINOR) || !defined(SHOT_PATCH)
#error "build with tools/ui-shots.sh, which gives the version"
#endif
#if SHOT_PATCH < 1
#error "the samples need a patch of at least 1"
#endif
static char ver[24], ver_next[24];

static uint8_t fb[S13C_FRAME_BYTES];
static struct wb_display disp;
static struct s15_boot boot;
static struct s15_menu menu;
static unsigned npacks;
static const char *const packs[] = {
	"Bass Essentials", "Field Recordings Vol 2", "drums-808", "Tape Loops",
	"Choir Pads", "Modular Bleeps", "Granular Textures",
};

static void e_usb(void *c, enum s15_usb_set s) { (void)c; (void)s; }
static void e_none(void *c) { (void)c; }
static void e_leds(void *c, bool start) { (void)c; (void)start; }
static bool e_refused(void *c) { (void)c; return false; }

static bool e_dir(void *c, const char *path)
{
	(void)c;
	return npacks != 0u && strcmp(path, "/yaffs2/content/dlc") == 0;
}

static bool e_pack(void *c, size_t i, char name[S15_NAME_MAX + 1])
{
	(void)c;
	if (i >= npacks)
		return false;
	snprintf(name, S15_NAME_MAX + 1, "%s", packs[i]);
	return true;
}

static size_t e_manifest(void *c, const char *dir, uint8_t *buf, size_t max)
{
	(void)c; (void)dir; (void)buf; (void)max;
	return 0;
}

static bool e_remove(void *c, const char *path) { (void)c; (void)path; return true; }
static bool e_format(void *c) { (void)c; return true; }
static void e_osw(void *c, struct s15_osw_end *end);
static void e_option(void *c, bool on) { (void)c; (void)on; }
static bool lost;	/* the slave stopped answering */
static bool e_lost(void *c) { (void)c; return lost; }
/* S-15.190: the board's sequence would leave held mode; the starting
 * view stays. */
static void e_continue(void *c) { (void)c; }

static enum s15_store_save e_settings(void *c, const struct s15_settings *s,
				      struct s15_settings *now)
{
	(void)c;
	*now = *s;
	return S15_STORE_SAVED;
}

static bool os_none;	/* /os holds no OS file */

/* S-15.203: three OS files in /os, or none. */
static bool e_os_files(void *c, struct s15_os_files *out)
{
	static const char *const names[] = { "op-xy-1.2.0.ldr", "op-xy-1.1.4.ldr",
					     "my-test-build.ldr" };
	static const uint32_t sizes[] = { 5452595u, 5390336u, 831488u };

	(void)c;
	for (unsigned i = 0; i < 3u && !os_none; i++)
		s15_os_files_offer(out, names[i]);
	for (unsigned i = 0; i < out->n; i++)
		for (unsigned j = 0; j < 3u; j++)
			if (strcmp(out->name[i], names[j]) == 0)
				out->size[i] = sizes[j];
	return true;
}

static void e_os_file(void *c, const char *path, unsigned place)
{
	(void)c; (void)path; (void)place;
}

/* S-15.231: the save part of the way, where its shot goes, and done. */
static const char *save_dir;
static int save_bad;
static void e_os_save(void *c, struct s15_os_saved *out);

static enum s15_store_save e_clear(void *c)
{
	(void)c;
	return S15_STORE_SAVED;
}

/* The boot logo: none stored, or one; a picture dropped on the disk, made
 * here and converted as the unit converts one (waffle/flash/logo.h). */
static bool logo_stored;
static struct wb_logo_work g_work;	/* the conversion's working memory */
static uint16_t logo_pic[300u * 120u], logo_px[480u * 222u];
static uint8_t logo_data[WB_LOGO_DATA_MAX];
static struct wb_logo logo;

static void e_logo_state(void *c, struct s15_logo *out)
{
	(void)c;
	out->state = logo_stored ? S15_LOGO_CUSTOM : S15_LOGO_BUILTIN;
	out->room = 126976u;
	out->stored = logo_stored ? 3911u : 0u;
}

/* Rows of amber squares, a waffle, on black, with a gray rule under them. */
static void e_logo_load(void *c, struct s15_logo_pic *out)
{
	enum wb_logo_way way;
	uint32_t need;

	(void)c;
	for (unsigned y = 0; y < 120u; y++)
		for (unsigned x = 0; x < 300u; x++) {
			const bool sq = x % 30u >= 4u && x % 30u < 26u && y % 30u >= 4u && y % 30u < 26u &&
					y < 90u;
			const bool rule = y >= 104u && y < 108u;

			logo_pic[y * 300u + x] = sq ? ((x / 30u + y / 30u) % 3u == 0u ? 0xFFFFu : 0xFD84u) :
						 rule ? 0x8C71u : 0x0000u;
		}
	memset(out, 0, sizeof *out);
	out->room = 126976u;
	if (!wb_logo_convert(&g_work, logo_pic, 300u, 120u, out->room, logo_data, sizeof logo_data, &logo,
			     &way, &need) ||
	    !wb_logo_draw(&logo, logo_data, logo_px)) {
		out->result = S15_LOGO_BIG;
		out->size = need;
		return;
	}
	out->result = S15_LOGO_READY;
	out->size = logo.len;
	out->px = logo_px;
}

static enum s15_store_save e_logo_save(void *c)
{
	(void)c;
	return S15_STORE_SAVED;
}

/* S-15.206: a key saved, or forgotten */
static enum s15_store_save e_key_save(void *c, const uint8_t *key, size_t n, bool *set)
{
	(void)c;
	(void)key;
	*set = n != 0u;
	return S15_STORE_SAVED;
}

/* S-07.089: the power settings, given to no PSoC here */
static void e_power(void *c, bool confirm, uint8_t minutes)
{
	(void)c;
	(void)confirm;
	(void)minutes;
}

static bool e_power_ready(void *c)
{
	(void)c;
	return true;
}

static const struct s15_env_ops env = {
	e_usb, e_none, e_leds, e_refused, e_dir, e_pack, e_manifest,
	e_remove, e_none, e_format, e_osw, e_none, e_none, e_none, e_option,
	e_settings, NULL, e_lost, e_continue, NULL, NULL, e_clear, NULL, NULL,
	e_logo_state, e_none, e_logo_load, e_logo_save, e_logo_save,
	e_os_files, e_os_file, e_key_save, e_power, e_power_ready, NULL, e_os_save,
};

/* S-15.163: the image read lost the slave, as on a unit. */
static void start_lost(void)
{
	boot.start.why = S15_START_IMAGE_READ;
	boot.start.part = 1;
	boot.start.value = 1281;
	boot.start.limit = 128;
	boot.start.lost = true;
	boot.start.cmd = 0x12;
	boot.start.at = 4;	/* S09_AT_REPLY_BROKE */
	lost = true;
}

static void setup(void)
{
	memset(&boot, 0, sizeof boot);
	os_none = false;
	boot.version = ver;
	boot.reason = 10;
	boot.unit_serial = "XY-0000000";
	boot.chip_serial = "0000-0000-00";
	boot.psoc_serial = "00000000";
	boot.os_version = "1.1.4";
	boot.sw_version = "1.1.4";
	boot.ble_version = "0.9.2";
	boot.psoc_version = "0.4.1";
	boot.provisioned = true;
	boot.start_log = S15_LOG_OK;
	boot.start_log_slot = 1;	/* the running slot, selected */
	boot.start_log_used = 41;
	boot.start_log_erase = 256;
	s15_settings_defaults(&boot.settings, &wb_device_opxy);
	boot.settings.scheme = UI_SCHEME_MONO;	/* the console's shots are in gray (S-15.173), but settings-color */
	boot.settings.dev_mode = true;	/* the shots show the developer menu */
	boot.running_known = true;	/* the status bar names slot 2 */
	boot.running_slot = 1;
	npacks = 0;
	lost = false;
	logo_stored = false;
}

static uint32_t now_ms;		/* the menu's clock (S-15.015) */
static enum ui_nav view_nav;	/* S-15.223: vstart()'s navigation style */
static bool view_mono;		/* vstart() draws Amber's frames in Mono */

static void start(void)
{
	s15_menu_init(&menu, &wb_device_opxy, &boot, &env, NULL);
	now_ms = 0;
	s15_menu_tick(&menu, now_ms);
	s15_menu_start(&menu);
}

static void press(unsigned key)
{
	s15_menu_key(&menu, key, true);
	s15_menu_key(&menu, key, false);
}

/* S-15.015: key down, held for ms and not released. */
static void hold_for(unsigned key, uint32_t ms)
{
	s15_menu_key(&menu, key, true);
	now_ms += ms;
	s15_menu_tick(&menu, now_ms);
}

/* Held for the whole time, then released: the hold's action. */
static void hold(unsigned key)
{
	hold_for(key, S15_HOLD_MS);
	s15_menu_key(&menu, key, false);
}

static int write_raw(const char *dir, const char *name)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s.raw", dir, name);
	f = fopen(path, "wb");
	if (f == NULL || fwrite(fb, 1, sizeof fb, f) != sizeof fb) {
		fprintf(stderr, "ui-shots: cannot write %s\n", path);
		if (f != NULL)
			fclose(f);
		return 1;
	}
	return fclose(f) != 0;
}

static int shot(const char *dir, const char *name)
{
	s15_menu_render(&menu, &wb_display_geometry, wb_display_draw(&disp));
	return write_raw(dir, name);
}

/* S-15.094: the OS write e_osw() plays, and where its shot goes. */
static enum { OSW_RUN, OSW_DONE, OSW_FAILED } osw_how;
static const char *osw_dir;
static int osw_bad;

/* A 1843200-byte image to boot partition 2 of 4 MiB; the run's shot is
 * taken at the Write step's 45%, the failure is a sector read back wrong. */
static void e_osw(void *c, struct s15_osw_end *end)
{
	static const uint32_t a[S15_OSW_STEP_COUNT] = { 1843200u, 3601u, 2u, 0, 0, 0, 2u };
	static const uint32_t b[S15_OSW_STEP_COUNT] = { 0, 8192u, 0, 0, 0, 0, 0 };

	(void)c;
	for (unsigned s = 0; s < S15_OSW_STEP_COUNT; s++) {
		s15_osw_step(&menu, (enum s15_osw_step)s);
		if (osw_how == OSW_RUN && s == S15_OSW_STEP_WRITE) {
			s15_osw_progress(&menu, 45, 100);
			osw_bad |= shot(osw_dir, "oswrite-run");
		}
		if (osw_how == OSW_FAILED && s == S15_OSW_STEP_VERIFY) {
			end->result = S15_OSW_FAILED;
			end->why = S15_OSW_WHY_MISMATCH;
			end->emmc = S15_OSW_EMMC_UNCHANGED;
			end->part = end->target = 2u;
			end->value = 3600u;
			return;
		}
		s15_osw_done(&menu, a[s], b[s]);
	}
	end->result = S15_OSW_OK;
	end->target = 2u;
}

/* ---- the view (waffle/ui/view.h) ---- */

static struct ui_view view;
#ifndef SHOT_SIZE
#define SHOT_SIZE UI_SIZE_LARGE
#endif
/* The text size vstart() sets (S-15.220), the default's; SHOT_SIZE draws
 * every view shot at another size, to look over a size by eye. */
static unsigned view_size = SHOT_SIZE;
#ifndef SHOT_COMPACT
#define SHOT_COMPACT 1
#endif
/* The row spacing vstart() sets (S-15.221), the default's Compact;
 * SHOT_COMPACT 0 draws every view shot at Normal. */
static bool view_compact = SHOT_COMPACT;
static struct s15_select *view_sel;	/* the selection the view's keys reach */
static const struct s15_select_info *view_info;

/* The view's keys: to the menu, and to the selection while it shows, as
 * the board routes them. */
static void view_emit(void *c, unsigned key, bool down)
{
	(void)c;
	if (view_sel != NULL && menu.screen == S15_SCR_UPGRADE) {
		s15_select_key(view_sel, key, down, now_ms);
		s15_up_select(&menu, view_info, view_sel, now_ms);
		return;
	}
	s15_menu_event(&menu, key, down);
}

/* The menu started under a view, with this look in its settings (the view
 * follows them), motion off: each frame is the screen at rest. */
static void vstart(enum ui_scheme scheme)
{
	boot.settings.nav = (uint8_t)view_nav;
	boot.settings.scheme = (uint8_t)(view_mono && scheme == UI_SCHEME_AMBER ? UI_SCHEME_MONO : scheme);
	boot.settings.text_size = (uint8_t)view_size;
	boot.settings.compact = view_compact;
	start();
	ui_view_init(&view, &menu, &wb_device_opxy);
	ui_view_set_motion(&view, false);
	ui_view_set_emit(&view, view_emit, NULL);
	view_sel = NULL;
	ui_view_tick(&view, now_ms);
	/* a first frame, after which the main screen reads its OS files */
	ui_view_render(&view, wb_display_gfx(&disp), &wb_display_geometry);
	ui_view_tick(&view, now_ms);
}

static void vtime(uint32_t ms)
{
	now_ms += ms;
	s15_menu_tick(&menu, now_ms);
	ui_view_tick(&view, now_ms);
}

/* The unit's keys: M1 to M4 are 0x06 to 0x09, knob 1 to 4's clicks 0x0A
 * to 0x0D. */
static void vpress(unsigned key)
{
	ui_view_key(&view, key, true);
	ui_view_key(&view, key, false);
}

static void vturn(unsigned knob, int steps)
{
	ui_view_turn(&view, knob, steps);
}

/* Knob 1 to the item of digit d. */
static void vto(unsigned d)
{
	for (unsigned i = 0; i < 16u && ui_view_selected(&view) != d; i++)
		vturn(1, ui_view_selected(&view) < d ? 1 : -1);
	for (unsigned i = 0; i < 16u && ui_view_selected(&view) != d; i++)
		vturn(1, -1);
	for (unsigned i = 0; i < 16u && ui_view_selected(&view) != d; i++)
		vturn(1, 1);
}

static int vshot(const char *dir, const char *name)
{
	ui_view_tick(&view, now_ms);
	ui_view_render(&view, wb_display_gfx(&disp), &wb_display_geometry);
	return write_raw(dir, name);
}

static void e_os_save(void *c, struct s15_os_saved *out)
{
	(void)c;
	s15_os_save_progress(&menu, 45, 100);
	if (save_dir != NULL)
		save_bad |= vshot(save_dir, "view-os-saving");
	out->ok = true;
	(void)snprintf(out->name, sizeof out->name, "os-1.2.1.ldr");
}

/* The Battery page's values, read while the unit runs on its battery. */
static void battery_read(void)
{
	struct s15_battery b;

	memset(&b, 0, sizeof b);
	b.report = b.supply = b.gauge = S15_GOT_OK;
	b.present = true;
	b.charge = 87u;
	b.mv = 3987u;
	b.ma = -312;
	b.temp = 27;
	b.limit_ma = 500u;
	b.remaining_mah = 4410u;
	b.full_mah = 5000u;
	b.design_mah = 5307u;
	s15_menu_battery(&menu, &b);
}

/* The upgrade's selection open, a package for every row. */
static void vselect(void)
{
	static struct s15_select_info info;
	static struct s15_select sel;
	static const char *const have[S15_STEP_COUNT] = {
		[S15_STEP_OS] = "1.1.4", [S15_STEP_BLE] = "0.9.2",
		[S15_STEP_KEYBOARD] = "0.4.1",
	};
	static const char *const pkg[S15_STEP_COUNT] = {
		[S15_STEP_CONTENT] = "Bass Essentials", [S15_STEP_OS] = "1.1.5",
		[S15_STEP_BLE] = "0.9.3", [S15_STEP_BLE_BOOTLOADER] = "2.0.1",
		[S15_STEP_KEYBOARD] = "0.4.2",
	};

	for (unsigned i = 0; i < S15_STEP_COUNT; i++) {
		info.row[i].kind = S15_ROW_PICK;
		info.row[i].installed = have[i];
		info.row[i].package = pkg[i];
	}
	info.row[S15_STEP_BOOTLOADER].installed = ver;
	info.row[S15_STEP_BOOTLOADER].package = ver_next;
	info.slot = 1;
	info.valid = true;
	setup(); vstart(UI_SCHEME_AMBER);
	vpress(0x07);
	if (view_nav == UI_NAV_PAGES)
		vpress(0x0E);
	else
		vpress(0x0A);
	s15_up_released(&menu, 100000);
	s15_up_tick(&menu, 102000);
	s15_up_phase(&menu, S15_PH_EXTRACT_FIRMWARE);
	now_ms = 0;
	s15_select_open(&sel, &wb_device_opxy, (uint8_t)(S15_SELECT_BIT(S15_STEP_OS) |
				S15_SELECT_BIT(S15_STEP_CONTENT)), NULL, now_ms);
	s15_up_select(&menu, &info, &sel, now_ms);
	view_sel = &sel;
	view_info = &info;
	ui_view_set_select(&view, &sel);
}

/* A panel bus that keeps the pixel bytes of the last memory write. */
static uint8_t line_px[S13C_ROWS * 2u * WB_LOGO_LINE_H];
static size_t line_at;

static void b_on(void *c, bool on) { (void)c; (void)on; }
static void b_cmd(void *c, uint8_t cmd) { (void)c; line_at = cmd == S13C_RAMWR ? 0u : sizeof line_px; }
static void b_data(void *c, const uint8_t *p, size_t n)
{
	(void)c;
	for (size_t i = 0; i < n && line_at < sizeof line_px; i++)
		line_px[line_at++] = p[i];
}
static void b_repeat(void *c, const uint8_t *p, size_t n, uint32_t k) { (void)c; (void)p; (void)n; (void)k; }
static int b_read(void *c, uint8_t cmd, uint8_t *o, size_t n) { (void)c; (void)cmd; memset(o, 0, n); return 0; }
static bool b_idle(void *c) { (void)c; return false; }
static int b_te(void *c, uint32_t us) { (void)c; (void)us; return 0; }
static uint64_t b_now(void *c) { (void)c; return 1000000u; }
static void b_delay(void *c, uint32_t us) { (void)c; (void)us; }

/* S-13c.025: the boot menu's line under the logo, as the panel keeps it. */
static void loading_shot(void)
{
	static const struct s13c_bus b = {
		.reset = b_on, .select = b_on, .cmd = b_cmd, .data = b_data, .repeat = b_repeat,
		.read = b_read, .frame_busy = b_idle, .te_wait = b_te, .now_us = b_now,
		.delay_us = b_delay,
	};
	static uint8_t own[S13C_FRAME_BYTES];
	struct wb_display d;

	wb_display_handover_frame(NULL, fb);
	wb_display_init(&d, own);
	wb_display_adopt(&d, &b, &wb_device_opxy, 2u);
	if (wb_display_logo_line(&d, "Loading boot menu...") != S13C_OK)
		return;
	for (unsigned r = 0; r < S13C_ROWS; r++)
		memcpy(&fb[2u * ((size_t)r * S13C_FRAME_W + WB_LOGO_LINE_Y)],
		       &line_px[(size_t)r * 2u * WB_LOGO_LINE_H], 2u * WB_LOGO_LINE_H);
}

static int view_shots(const char *d)
{
	static const struct {
		const char *name;
		enum ui_scheme scheme;
	} looks[] = {
		{ "view-settings", UI_SCHEME_AMBER },
		{ "view-settings-mono", UI_SCHEME_MONO },
		{ "view-settings-paper", UI_SCHEME_PAPER },
		{ "view-settings-night", UI_SCHEME_NIGHT },
	};
	const enum ui_scheme A = UI_SCHEME_AMBER;
	int bad = 0;

	/* the tabs: Boot (with the developer menu and OS files), Install,
	 * Settings in each look, System */
	setup(); vstart(A);
	bad |= vshot(d, "view-boot");
	/* the main screen in each scheme past Night */
	for (unsigned s = UI_SCHEME_EMBER; s < UI_SCHEME_COUNT; s++) {
		char name[32] = "view-boot-";
		const char *n = ui_scheme_name((enum ui_scheme)s);
		size_t o = strlen(name);

		for (size_t i = 0; n[i] != '\0' && o + 1u < sizeof name; i++)
			name[o++] = (char)(n[i] >= 'A' && n[i] <= 'Z' ? n[i] - 'A' + 'a' : n[i]);
		name[o] = '\0';
		setup(); vstart((enum ui_scheme)s);
		bad |= vshot(d, name);
	}
	/* shift down: the number keys' digits in the icons' place (S-15.219) */
	setup(); vstart(A);
	vpress(0x37);
	bad |= vshot(d, "view-boot-digits");
	/* the main screen at the other text sizes, and the main screen and
	 * Device Info with the Normal row spacing (S-15.220, S-15.221); every
	 * other view shot is at the defaults, Large and Compact */
	if (view_size == UI_SIZE_LARGE && view_compact) {
		view_size = UI_SIZE_SMALL;
		setup(); vstart(A);
		bad |= vshot(d, "view-boot-small");
		view_size = UI_SIZE_NORMAL;
		setup(); vstart(A);
		bad |= vshot(d, "view-boot-normal");
		view_size = UI_SIZE_LARGE;
		view_compact = false;
		setup(); vstart(A);
		bad |= vshot(d, "view-boot-rows-normal");
		setup(); boot.slave = S15_SLAVE_ABSENT; vstart(A);
		vto(4);
		vpress(0x0A);
		bad |= vshot(d, "view-info-rows-normal");
		view_compact = true;
	}
	setup(); vstart(A);
	vpress(0x07);
	bad |= vshot(d, "view-install");
	for (size_t i = 0; i < sizeof looks / sizeof looks[0]; i++) {
		setup(); vstart(looks[i].scheme);
		vpress(0x08);
		vturn(1, 2);
		bad |= vshot(d, looks[i].name);
	}
	setup(); npacks = 3; vstart(A);
	vpress(0x09);
	bad |= vshot(d, "view-system");
	vpress(0x37);
	bad |= vshot(d, "view-system-digits");
	vpress(0x37);
	/* S-15.231: the installed OS saved */
	save_dir = d;
	vto(4);
	vpress(0x0A);
	save_dir = NULL;
	bad |= save_bad;
	bad |= vshot(d, "view-os-saved");
	vpress(0x06);
	/* the factory reset's sheet as knob 1's click goes down on it, then
	 * held 2.5 of the 5 s (S-15.222) */
	vto(7);
	ui_view_key(&view, 0x0A, true);
	bad |= vshot(d, "view-system-sheet");
	vtime(2500);
	bad |= vshot(d, "view-system-held");
	ui_view_key(&view, 0x0A, false);
	/* held the whole 5 s: the result */
	ui_view_key(&view, 0x0A, true);
	vtime(S15_HOLD_MS);
	ui_view_key(&view, 0x0A, false);
	bad |= vshot(d, "view-result");

	/* protected writes on: the notice; Settings' Display and Power */
	setup(); vstart(A);
	vpress(0x08);
	vto(2);
	vpress(0x0A);		/* the option's screen */
	ui_view_key(&view, 0x09, true);	/* Select held: Turn on */
	vtime(S15_HOLD_MS);
	ui_view_key(&view, 0x09, false);
	vpress(0x06);		/* Back to Settings */
	bad |= vshot(d, "view-protected");
	setup(); vstart(A);
	vpress(0x08);
	vto(3);
	vpress(0x0A);
	bad |= vshot(d, "view-display");
	/* Boot logo: a picture dropped and released, shown for its save, and
	 * with M4 held (S-02.112) */
	setup(); vstart(A);
	vpress(0x08);
	vto(3);
	vpress(0x0A);
	vto(6);
	vpress(0x0A);
	s15_up_released(&menu, now_ms);
	now_ms += 2000u;
	s15_menu_tick(&menu, now_ms);
	s15_up_tick(&menu, now_ms);
	bad |= vshot(d, "view-logo");
	ui_view_key(&view, 0x09, true);
	vtime(3000);
	bad |= vshot(d, "view-logo-held");
	ui_view_key(&view, 0x09, false);
	setup(); vstart(A);
	vpress(0x08);
	vto(3);
	vpress(0x0A);
	/* the scheme picker (S-15.218), Glacier selected and shown */
	vto(3);
	vpress(0x0A);
	vturn(1, 6);
	bad |= vshot(d, "view-display-picker");
	setup(); vstart(A);
	vpress(0x08);
	vto(4);
	vpress(0x0A);
	vturn(1, 1);
	bad |= vshot(d, "view-power");

	/* Boot's screens: Device Info, OS files and one of them, the
	 * developer menu */
	setup(); boot.slave = S15_SLAVE_ABSENT; vstart(A);
	vto(4);
	vpress(0x0A);
	bad |= vshot(d, "view-info");
	vto(2);
	vpress(0x0A);
	battery_read();
	bad |= vshot(d, "view-battery");
	setup(); vstart(A);
	vto(UI_VIEW_FILE + 1u);
	bad |= vshot(d, "view-os-files");
	vpress(0x0A);
	bad |= vshot(d, "view-os-file");
	setup(); os_none = true; vstart(A);
	bad |= vshot(d, "view-os-files-none");
	setup(); vstart(A);
	vto(3);
	vpress(0x0A);
	vturn(1, 2);
	bad |= vshot(d, "view-developer");
	/* the trusted key offered */
	vto(7);
	vpress(0x0A);
	(void)s15_menu_key_offer(&menu, (const uint8_t *)"my bench key", 12u);
	bad |= vshot(d, "view-trusted-key");

	/* System's Format drive, and the result after it */
	setup(); vstart(A);
	vpress(0x09);
	vto(5);
	vpress(0x0A);
	bad |= vshot(d, "view-format");

	/* the host link's approval over the main screen */
	setup(); vstart(A);
	(void)s15_menu_approve_open(&menu);
	bad |= vshot(d, "view-approve");

	/* the upgrade: waiting, a run, done, failed */
	setup(); vstart(A);
	vpress(0x07);
	vpress(0x0A);
	bad |= vshot(d, "view-upgrade-wait");
	setup(); boot.reason = 30; vstart(A);
	s15_up_run_start(&menu, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&menu, S15_STEP_CONTENT);
	s15_up_step_result(&menu, S15_STEP_CONTENT, S15_RES_OK, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_OS);
	s15_up_step_progress(&menu, S15_STEP_OS, 64, 100);
	bad |= vshot(d, "view-upgrade-run");
	s15_up_step_result(&menu, S15_STEP_OS, S15_RES_OK, "1.2.0", false, NULL);
	s15_up_step_start(&menu, S15_STEP_BOOTLOADER);
	s15_up_step_result(&menu, S15_STEP_BOOTLOADER, S15_RES_SKIPPED, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE);
	s15_up_step_result(&menu, S15_STEP_BLE, S15_RES_ALREADY, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE_BOOTLOADER);
	s15_up_step_result(&menu, S15_STEP_BLE_BOOTLOADER, S15_RES_FAILURE, NULL,
			   false, "no slot answer");
	s15_up_run_end(&menu, S15_OUT_FAILED, 0);
	bad |= vshot(d, "view-upgrade-failed");
	setup(); boot.reason = 30; vstart(A);
	s15_up_run_start(&menu, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&menu, S15_STEP_CONTENT);
	s15_up_step_result(&menu, S15_STEP_CONTENT, S15_RES_OK, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_OS);
	s15_up_step_result(&menu, S15_STEP_OS, S15_RES_OK, "1.2.0", false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE);
	s15_up_step_result(&menu, S15_STEP_BLE, S15_RES_OK, "0.9.3", false, NULL);
	s15_up_run_end(&menu, S15_OUT_DONE, 0);
	bad |= vshot(d, "view-upgrade-done");

	/* the selection, protected writes on: the rows, two picked */
	vselect();
	bad |= vshot(d, "view-upgrade-select");
	vto(2);
	vpress(0x0A);
	vto(3);
	vpress(0x0A);
	vto(1);
	ui_view_key(&view, 0x09, true);	/* Select held: Install */
	now_ms += 2000u;
	s15_up_select(&menu, view_info, view_sel, now_ms);
	bad |= vshot(d, "view-upgrade-held");
	ui_view_key(&view, 0x09, false);
	view_sel = NULL;

	/* Continue to the OS: the starting screen, no key */
	setup(); vstart(A);
	(void)s15_menu_continue(&menu);
	bad |= vshot(d, "view-starting");

	/* the key test (S-15.062): some keys tested, one down */
	setup(); vstart(A);
	vpress(0x12);
	vto(1);
	vpress(0x0A);
	for (unsigned k = 0x06; k < 0x12; k++)
		vpress(k);
	ui_view_key(&view, 0x20, true);
	bad |= vshot(d, "view-keytest");
	ui_view_key(&view, 0x20, false);
	/* the same on the OP-1F, its keys at once: the menu's digits 5 and 1,
	 * M1 to M4, the number keys and the knobs' clicks tested */
	{
		const struct wb_dev_keys *k = &wb_device_op1f.keys;

		setup(); boot.settings.scheme = (uint8_t)A;
		s15_menu_init(&menu, &wb_device_op1f, &boot, &env, NULL);
		s15_menu_start(&menu);
		ui_view_init(&view, &menu, &wb_device_op1f);
		ui_view_set_motion(&view, false);
		press(k->digit[4][0]);
		press(k->digit[0][1]);
		for (unsigned i = 0; i < 8u; i++)
			for (unsigned j = 0; j < 3u; j++)
				if (k->digit[i][j] != WB_KEY_NONE)
					press(k->digit[i][j]);
		s15_menu_key(&menu, 0x2Bu, true);
		bad |= vshot(d, "view-keytest-op1f");
		s15_menu_key(&menu, 0x2Bu, false);
	}
	/* S-13c.025: the line under the logo at the boot menu's start */
	loading_shot();
	bad |= write_raw(d, "loading");
	return bad;
}

/* The menu's own digits, whatever keys the style gives them. */
static void go(const char *digits)
{
	for (; *digits != '\0'; digits++) {
		const unsigned key = 0x0Du + (unsigned)(*digits - '0');

		s15_menu_event(&menu, key, true);
		s15_menu_event(&menu, key, false);
		ui_view_tick(&view, now_ms);
	}
}

/* S-15.223: Boot, Display, an OS file, a hold under way, Device info, the
 * upgrade's wait and another scheme, in one of the navigation styles. */
static int nav_shots(const char *d, enum ui_nav nav, const char *style)
{
	char name[40];
	int bad = 0;

#define NAME(x) (snprintf(name, sizeof name, "view-%s-%s", style, x), name)
	view_nav = nav;
	setup(); vstart(UI_SCHEME_AMBER);
	bad |= vshot(d, NAME("boot"));
	setup(); vstart(UI_SCHEME_GLACIER);
	bad |= vshot(d, NAME("boot-glacier"));
	setup(); vstart(UI_SCHEME_AMBER);
	go("23");
	bad |= vshot(d, NAME("display"));
	setup(); npacks = 3; vstart(UI_SCHEME_AMBER);
	go("5");
	s15_menu_event(&menu, 0x14, true);
	vtime(2500);
	bad |= vshot(d, NAME("held"));
	s15_menu_event(&menu, 0x14, false);
	/* an OS file's screen; Unfold has its actions in the file's row */
	setup(); vstart(UI_SCHEME_AMBER);
	if (nav == UI_NAV_BUTTONS)
		go("61");
	else
		(void)s15_menu_os_file(&menu, 0);
	if (nav != UI_NAV_UNFOLD)
		bad |= vshot(d, NAME("os-file"));
	setup(); boot.slave = S15_SLAVE_ABSENT; vstart(UI_SCHEME_AMBER);
	go("4");
	bad |= vshot(d, NAME("info"));
	if (nav != UI_NAV_BUTTONS) {
		vselect();
		bad |= vshot(d, NAME("select"));
		view_sel = NULL;
	}
	if (nav == UI_NAV_KNOB) {
		/* the sections, turned to Settings */
		setup(); vstart(UI_SCHEME_AMBER);
		vturn(1, -1);
		vpress(0x0A);
		vturn(1, 2);
		bad |= vshot(d, NAME("sections"));
	}
	if (nav == UI_NAV_UNFOLD) {
		/* a file's row turned to Install, then held; a scheme turned to */
		setup(); vstart(UI_SCHEME_AMBER);
		vturn(2, 1);
		vturn(3, 1);
		bad |= vshot(d, NAME("file"));
		ui_view_key(&view, 0x0B, true);
		vtime(2500);
		bad |= vshot(d, NAME("file-held"));
		ui_view_key(&view, 0x0B, false);
		setup(); vstart(UI_SCHEME_AMBER);
		vturn(1, 2);
		vpress(0x0B);
		vturn(2, 2);
		vturn(3, 6);
		bad |= vshot(d, NAME("scheme"));
	}
	view_nav = UI_NAV_TABS;
#undef NAME
	return bad;
}

/* Recovery's own composer (src/front/recovery/screen.c) over a sample unit:
 * slot 1 running and the boot slot with this version, slot 2 checked with
 * the patch before it, both with the running front, USB connected. ui
 * NULL is the main screen; p the protocol's state. */
static struct fr_rec_status rec_st;
static struct fr_proto rec_p;

static void recovery_unit(void)
{
	static const uint16_t v[2][4] = { { SHOT_MAJOR, SHOT_MINOR, SHOT_PATCH, 0 },
					   { SHOT_MAJOR, SHOT_MINOR, SHOT_PATCH - 1, 0 } };

	memset(&rec_st, 0, sizeof rec_st);
	memset(&rec_p, 0, sizeof rec_p);
	rec_st.why = FR_WHY_KEYS;
	rec_st.running.established = true;
	rec_st.running.slot = 0;
	rec_st.selector_ok = true;
	rec_st.sel.index = 0;
	rec_st.sel.verified = 1;
	for (unsigned k = 0; k < 2u; k++) {
		rec_st.slot[k].good = true;
		rec_st.slot[k].has_desc = true;
		rec_st.slot[k].has_front = true;
		rec_st.slot[k].bootable = true;
		rec_st.slot[k].kind = FR_KIND_WB;
		memcpy(rec_st.slot[k].desc.bl_version, v[k], sizeof v[k]);
	}
	rec_st.own_desc = true;
	rec_st.desc = rec_st.slot[0].desc;
	fr_rec_target(&rec_st);
	rec_p.st = &rec_st;
	rec_p.phase = FR_PH_IDLE;
	rec_p.w.target = FR_NO_SLOT;
}

static void recovery_shot(struct fr_screen *s, const struct fr_ui *ui)
{
	fr_rec_screen(s, &rec_st, &rec_p, true, ui);
}

/* A TE slot's version, for the slot line; no TE bytes are used. */
static const uint16_t te[4] = { 1000, 0, 20, 0 };

/* The logo line over fb, as src/front/start/start.c's loading_line() paints
 * it under the logo frame (S-13c.025). */
static void loading_line(void)
{
	static uint8_t band[FR_LINE_BYTES];

	fr_paint_line(band, "Loading recovery menu...");
	for (unsigned r = 0; r < WB_DISPLAY_W; r++)
		memcpy(&fb[2u * ((size_t)r * S13C_FRAME_W + FR_LINE_Y)],
		       &band[2u * (size_t)r * FR_LINE_H], 2u * FR_LINE_H);
}

/* A front screen into fb: its painter's own frame (S-13c.023). */
static void front_shot(const struct fr_screen *s)
{
	_Static_assert(sizeof fb == FR_FRAME_BYTES, "one frame");
	fr_paint(fb, s);
}

/* The installer: the checks under way, the key check with com pressed, the
 * trial offered and with its key held, the trial written, the commit offered
 * and with its key held, done, and a locked install; the key check and the
 * offer on the OP-1F. */
static int installer_shots(const char *dir)
{
	static const struct {
		const char *name;
		uint8_t phase, lock, trial;
		unsigned hold_digit, hold_fill;
		uint8_t device;
	} shots[] = {
		{ "installer-checks", INST_CHECKING, 0, 0, 0, 0, WB_DEV_OPXY },
		{ "installer-keys", INST_GUIDED, 0, 0, 0, 0, WB_DEV_OPXY },
		{ "installer-ready", INST_READY, 0, 0, 0, 0, WB_DEV_OPXY },
		{ "installer-ready-held", INST_READY, 0, 0, INST_DIGIT_WRITE, 600u, WB_DEV_OPXY },
		{ "installer-trial", INST_TRIAL_WRITTEN, 0, INST_TRIAL_WAITING, 0, 0, WB_DEV_OPXY },
		{ "installer-commit", INST_COMMIT_READY, 0, INST_TRIAL_REACHED, 0, 0, WB_DEV_OPXY },
		{ "installer-commit-held", INST_COMMIT_READY, 0, INST_TRIAL_REACHED, INST_DIGIT_WRITE,
		  300u, WB_DEV_OPXY },
		{ "installer-return-held", INST_COMMIT_READY, 0, INST_TRIAL_REACHED, INST_DIGIT_LEAVE,
		  450u, WB_DEV_OPXY },
		{ "installer-done", INST_DONE, 0, 0, 0, 0, WB_DEV_OPXY },
		{ "installer-locked", INST_LOCKED, INST_LOCK_FAILED, 0, 0, 0, WB_DEV_OPXY },
		{ "installer-keys-op1f", INST_GUIDED, 0, 0, 0, 0, WB_DEV_OP1F },
	};
	char note[40];
	int bad = 0;

	snprintf(note, sizeof note, "waffle-boot v%s", ver);
	for (size_t k = 0; k < sizeof shots / sizeof shots[0]; k++) {
		struct tchk_line l[S15_ROWS];
		struct s15_console con;
		struct inst_screen sc;
		struct inst_keys keys;
		struct ui_form f;

		memset(&sc, 0, sizeof sc);
		sc.phase = shots[k].phase;
		sc.version = ver;
		sc.target = 1u;
		sc.lock = shots[k].lock;
		sc.last_rc = 0xFFu;
		sc.os = shots[k].phase == INST_DONE ? INST_OS_ACTIVE : INST_OS_CHECKED;
		sc.trial = shots[k].trial;
		sc.hold_digit = shots[k].hold_digit;
		sc.hold_fill = shots[k].hold_fill;
		sc.keys_seen = shots[k].phase == INST_GUIDED ? 1u : 0u;
		sc.device = shots[k].device;
		sc.last_key = 0xFFu;
		s15_console_init(&con, NULL);
		if (sc.phase == INST_CHECKING) {
			/* the suite's own lines while it runs */
			s15_console_add(&con, S15_ST_HEAD, tchk_first_lines[0]);
			for (unsigned i = 1; i < TCHK_FIRST_LINES; i++)
				s15_console_add(&con, S15_ST_TEXT, tchk_first_lines[i]);
			s15_console_add(&con, S15_ST_STEP_RUN, "Bridge\ttesting");
		} else {
			const unsigned n = inst_screen_lines(&sc, l);

			for (unsigned i = 0; i < n; i++)
				s15_console_add(&con, (enum s15_style)l[i].style, l[i].s);
		}
		inst_screen_keys(&sc, &keys);
		memset(&f, 0, sizeof f);
		f.title = keys.title;
		f.note = note;
		f.con = &con;
		f.scheme = (uint8_t)s15_scheme_default(sc.device == WB_DEV_OP1F ? &wb_device_op1f :
										&wb_device_opxy);
		if (keys.any) {
			f.soft = keys.soft;
			f.hint = inst_hold_hint;
			f.ask = keys.ask;
			f.help = keys.help;
			f.held = keys.held;
			f.fill = keys.fill;
		}
		ui_form_render(&f, wb_display_gfx(&disp), &wb_display_geometry);
		bad |= write_raw(dir, shots[k].name);
	}
	return bad;
}

int main(int argc, char **argv)
{
	const char *d;
	int bad = 0;

	view_mono = argc == 3 && strcmp(argv[2], "mono") == 0;
	if (argc != 2 && !view_mono) {
		fprintf(stderr, "usage: ui-shots <directory> [mono]\n");
		return 2;
	}
	snprintf(ver, sizeof ver, "%u.%u.%u", SHOT_MAJOR, SHOT_MINOR, SHOT_PATCH);
	snprintf(ver_next, sizeof ver_next, "%u.%u.%u", SHOT_MAJOR, SHOT_MINOR, SHOT_PATCH + 1);
	d = argv[1];
	wb_display_init(&disp, fb);

	/* S-15.132: the frame the OS hand-over shows */
	wb_display_handover_frame(NULL, fb);
	bad |= write_raw(d, "handover");

	/* recovery (S-02.084): the main screen, the slot menu (M4), the
	 * sheet of a try with M2 held 3 s, the countdown before a host's
	 * write of slot 2, that write received and written, the slot row's
	 * other kinds, the slot menu after a trial start, and the sheet of a
	 * switch to a slot that is not waffle-boot */
	{
		static struct fr_screen rs;
		struct fr_ui ui;

		recovery_unit();
		recovery_shot(&rs, NULL);
		front_shot(&rs);
		bad |= write_raw(d, "recovery");

		fr_ui_reset(&ui);
		ui.screen = FR_UI_SLOTS;
		recovery_shot(&rs, &ui);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-slots");

		ui.screen = FR_UI_HOLD;
		ui.act = FR_ACT_TRY;
		ui.cell = 1;
		ui.hold_pm = 600;
		recovery_shot(&rs, &ui);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-confirm");

		rec_p.phase = FR_PH_COUNTDOWN;
		rec_p.w.way = FR_WAY_PLAIN;
		rec_p.w.target = 1;
		rec_p.has_version = true;
		rec_p.version[0] = SHOT_MAJOR;
		rec_p.version[1] = SHOT_MINOR;
		rec_p.version[2] = SHOT_PATCH + 1;
		rec_p.count_left = 9;
		rec_p.count_pm = 420;
		recovery_shot(&rs, NULL);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-countdown");

		/* a 360 KiB image for slot 2, 40% received, then written
		 * with the slot's bytes 60% programmed */
		recovery_unit();
		rec_p.phase = FR_PH_RECEIVING;
		rec_p.plan_way = FR_WAY_PLAIN;
		rec_p.plan_target = 1;
		rec_p.len = 360u * 1024u;
		rec_p.got = 144u * 1024u;
		recovery_shot(&rs, NULL);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-receiving");

		rec_p.phase = FR_PH_WRITING;
		rec_p.w.way = FR_WAY_PLAIN;
		rec_p.w.act = FR_ACT_NONE;
		rec_p.w.target = 1;
		rec_p.w.state = FR_WS_SLOT;
		rec_p.w.n = rec_p.len;
		rec_p.w.pos = rec_p.len / 5u * 3u;
		recovery_shot(&rs, NULL);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-writing");

		/* S-02.106: slot 2 holds a build of the TE table, then a
		 * bootloader of no known kind; slot information only */
		recovery_unit();
		rec_st.slot[1].kind = FR_KIND_TE_BUILD;
		rec_st.slot[1].has_desc = false;
		rec_st.slot[1].has_front = false;
		memcpy(rec_st.slot[1].te_version, te, sizeof te);
		fr_rec_target(&rec_st);
		recovery_shot(&rs, NULL);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-te");

		fr_ui_reset(&ui);
		ui.screen = FR_UI_HOLD;
		ui.act = FR_ACT_SWITCH;
		ui.cell = 2;
		ui.hold_pm = 200;
		recovery_shot(&rs, &ui);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-switch");

		rec_st.slot[1].kind = FR_KIND_UNKNOWN;
		memset(rec_st.slot[1].te_version, 0, sizeof te);
		recovery_shot(&rs, NULL);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-unknown");

		/* the slot menu after slot 2's trial start came up: its keep,
		 * and no switch to it */
		recovery_unit();
		rec_st.slot[1].good = false;
		rec_st.slot[1].tried = true;
		rec_st.slot[1].started = true;
		rec_st.slot[1].has_log = true;
		rec_st.slot[1].log0 = FR_LOG0_MARKED;
		fr_rec_target(&rec_st);
		fr_ui_reset(&ui);
		ui.screen = FR_UI_SLOTS;
		recovery_shot(&rs, &ui);
		front_shot(&rs);
		bad |= write_raw(d, "recovery-keep");
	}

	/* the boot logo: Display's 6 (Settings, 3) with one stored, the disk's
	 * screen; a picture dropped and released, shown for its save */
	setup(); logo_stored = true; start();
	press(0x07); press(0x08); press(0x13);
	bad |= shot(d, "logo");
	setup(); start();
	press(0x07); press(0x08); press(0x13);
	s15_up_released(&menu, now_ms);
	now_ms += 2000u;
	s15_menu_tick(&menu, now_ms);
	s15_up_tick(&menu, now_ms);
	bad |= shot(d, "logo-view");

	/* S-13c.025: the line under the logo on the way into recovery */
	{
		static struct fr_screen ls;

		fr_screen_logo(&ls);
		front_shot(&ls);
		loading_line();
		bad |= write_raw(d, "recovery-loading");
	}

	setup(); start();
	bad |= shot(d, "main");

	/* protected writes on (Settings, 2, then 2 held for 5 s), then 8 back */
	setup(); boot.start.why = S15_START_ENCRYPTED; boot.start.part = 1;
	boot.slave = S15_SLAVE_ABSENT; start();
	press(0x07); press(0x07); hold(0x07); press(0x15);
	bad |= shot(d, "main-states");

	/* S-15.163: a plain start that failed, then Device Info (4) and
	 * System (5) with the slave lost */
	setup(); start_lost(); start();
	bad |= shot(d, "main-failed");
	press(0x09);
	bad |= shot(d, "info-failed");
	press(0x15); press(0x12);
	bad |= shot(d, "system-lost");

	setup(); start();
	press(0x07);
	bad |= shot(d, "settings");
	press(0x08);		/* Display: the color and the boot logo */
	bad |= shot(d, "display");
	press(0x15);
	press(0x09);		/* S-15.209: Power, Auto-off at 30 min */
	press(0x07); press(0x07);
	bad |= shot(d, "power");
	press(0x15);
	press(0x07);		/* S-15.140: the option's screen */
	bad |= shot(d, "option");
	hold_for(0x07, 2000);	/* 2 of the 5 s */
	bad |= shot(d, "option-held");

	/* the host link's approval over the main screen, then 1 held 2 of the 5 s */
	setup(); start();
	(void)s15_menu_approve_open(&menu);
	bad |= shot(d, "approve");
	hold_for(0x06, 2000);
	bad |= shot(d, "approve-held");

	/* S-15.173: Settings with the color on, the one shot in color */
	setup(); boot.settings.scheme = UI_SCHEME_AMBER; start();
	press(0x07);
	bad |= shot(d, "settings-color");

	setup(); boot.slave = S15_SLAVE_ABSENT;
	start();
	press(0x09);
	bad |= shot(d, "info");
	press(0x06);		/* S-15.082: the second page */
	bad |= shot(d, "info2");
	press(0x15);
	press(0x07);		/* S-15.208: the Battery page, discharging */
	battery_read();
	bad |= shot(d, "battery");

	setup(); npacks = 3; start();
	press(0x12);
	bad |= shot(d, "system");
	hold_for(0x14, 2000);
	bad |= shot(d, "system-armed");

	setup(); start();
	press(0x12);
	press(0x06);
	s15_menu_key(&menu, 0x10, true); s15_menu_key(&menu, 0x10, false);
	s15_menu_key(&menu, 0x20, true);
	bad |= shot(d, "keytest");

	setup(); start();
	press(0x08);
	bad |= shot(d, "developer");

	/* S-15.206: the Trusted Key screen with a computer's offer, then the
	 * key saved */
	press(0x14);
	(void)s15_menu_key_offer(&menu, (const uint8_t *)"my bench key", 12u);
	bad |= shot(d, "trusted-key");
	hold(0x06);
	bad |= shot(d, "trusted-key-set");

	/* S-15.203 - S-15.205: the OS files, one of them, Install held 2 of
	 * the 5 s */
	setup(); start();
	press(0x13);
	bad |= shot(d, "os-files");
	press(0x07);
	bad |= shot(d, "os-file");
	hold_for(0x07, 2000);		/* 2, Install */
	bad |= shot(d, "os-file-held");

	/* S-15.094: the OS write running, done, failed */
	osw_dir = d;
	osw_how = OSW_RUN;
	setup(); start();
	press(0x08); hold(0x12);
	osw_how = OSW_DONE;
	setup(); start();
	press(0x08); hold(0x12);
	bad |= shot(d, "oswrite-done");
	osw_how = OSW_FAILED;
	setup(); start();
	press(0x08); hold(0x12);
	bad |= shot(d, "oswrite-failed");
	bad |= osw_bad;

	setup(); npacks = 7; start();
	press(0x12); press(0x08); hold_for(0x06, 2000);
	bad |= shot(d, "packs");

	setup(); start();
	press(0x12); press(0x12);
	bad |= shot(d, "format");

	setup(); start();
	press(0x06);
	bad |= shot(d, "upgrade-wait");

	setup(); boot.reason = 30; start();
	s15_up_run_start(&menu, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&menu, S15_STEP_CONTENT);
	s15_up_step_result(&menu, S15_STEP_CONTENT, S15_RES_OK, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_OS);
	s15_up_step_progress(&menu, S15_STEP_OS, 64, 100);
	bad |= shot(d, "upgrade-run");
	s15_up_step_result(&menu, S15_STEP_OS, S15_RES_OK, "1.2.0", false, NULL);
	s15_up_step_start(&menu, S15_STEP_BOOTLOADER);
	s15_up_step_result(&menu, S15_STEP_BOOTLOADER, S15_RES_SKIPPED, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE);
	s15_up_step_result(&menu, S15_STEP_BLE, S15_RES_ALREADY, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE_BOOTLOADER);
	s15_up_step_result(&menu, S15_STEP_BLE_BOOTLOADER, S15_RES_FAILURE, NULL,
			   false, "no slot answer");
	s15_up_run_end(&menu, S15_OUT_FAILED, 0);
	bad |= shot(d, "upgrade-failed");

	/* S-15.190: Continue to the OS at the host's request (S-10c.076): the
	 * restarting line under the main screen */
	setup(); start();
	(void)s15_menu_continue(&menu);
	bad |= shot(d, "continue-restarting");

	/* a run done: the content, the OS and the BLE installed, the BLE
	 * bootloader already installed, the backplane left at No */
	setup(); boot.reason = 30; start();
	s15_up_run_start(&menu, S15_RUN_FIRMWARE, "1.2.0", NULL, false, false);
	s15_up_step_start(&menu, S15_STEP_CONTENT);
	s15_up_step_result(&menu, S15_STEP_CONTENT, S15_RES_OK, NULL, false, NULL);
	s15_up_step_start(&menu, S15_STEP_OS);
	s15_up_step_result(&menu, S15_STEP_OS, S15_RES_OK, "1.2.0", false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE);
	s15_up_step_result(&menu, S15_STEP_BLE, S15_RES_OK, "0.9.3", false, NULL);
	s15_up_step_start(&menu, S15_STEP_BLE_BOOTLOADER);
	s15_up_step_result(&menu, S15_STEP_BLE_BOOTLOADER, S15_RES_ALREADY, NULL,
			   false, NULL);
	s15_up_step_start(&menu, S15_STEP_KEYBOARD);
	s15_up_step_result(&menu, S15_STEP_KEYBOARD, S15_RES_SKIPPED_UNSELECTED,
			   NULL, false, NULL);
	s15_up_run_end(&menu, S15_OUT_DONE, 0);
	bad |= shot(d, "upgrade-done");

	/* S-15.116: the selection, protected writes on (Settings, 2, then 2
	 * held for 5 s): as it opens; two rows picked, the bootloader among
	 * them; then key 1 held for 2 s */
	{
		static struct s15_select_info info;
		struct s15_select sel;
		static const char *const have[S15_STEP_COUNT] = {
			[S15_STEP_OS] = "1.1.4", [S15_STEP_BLE] = "0.9.2",
			[S15_STEP_KEYBOARD] = "0.4.1",
		};
		static const char *const pkg[S15_STEP_COUNT] = {
			[S15_STEP_CONTENT] = "Bass Essentials", [S15_STEP_OS] = "1.1.5",
			[S15_STEP_BLE] = "0.9.3", [S15_STEP_BLE_BOOTLOADER] = "2.0.1",
			[S15_STEP_KEYBOARD] = "0.4.2",
		};

		for (unsigned i = 0; i < S15_STEP_COUNT; i++) {
			info.row[i].kind = S15_ROW_PICK;
			info.row[i].installed = have[i];
			info.row[i].package = pkg[i];
		}
		info.row[S15_STEP_BOOTLOADER].installed = ver;
		info.row[S15_STEP_BOOTLOADER].package = ver_next;
		info.slot = 1;
		info.stock = false;
		setup(); start();
		press(0x07); press(0x07); hold(0x07); press(0x15); press(0x06);
		s15_up_released(&menu, 100000);
		s15_up_tick(&menu, 102000);
		s15_up_phase(&menu, S15_PH_EXTRACT_FIRMWARE);
		s15_select_open(&sel, &wb_device_opxy, 0x3Fu, NULL, 0);
		s15_up_select(&menu, &info, &sel, 0);
		bad |= shot(d, "upgrade-select");

		info.row[S15_STEP_KEYBOARD].kind = S15_ROW_UP_TO_DATE;
		s15_select_open(&sel, &wb_device_opxy, (uint8_t)(S15_SELECT_BIT(S15_STEP_OS) |
						S15_SELECT_BIT(S15_STEP_CONTENT) |
						S15_SELECT_BIT(S15_STEP_BOOTLOADER)), NULL, 0);
		s15_select_key(&sel, 0x07, true, 0);
		s15_select_key(&sel, 0x07, false, 0);
		s15_select_key(&sel, 0x14, true, 0);
		s15_select_key(&sel, 0x14, false, 0);
		s15_up_select(&menu, &info, &sel, 8000);
		bad |= shot(d, "upgrade-picked");

		s15_select_key(&sel, 0x06, true, 10000);
		s15_up_select(&menu, &info, &sel, 12000);
		bad |= shot(d, "upgrade-held");

		/* canceled: nothing installed, 6 and 8 */
		s15_up_canceled(&menu);
		bad |= shot(d, "upgrade-canceled");

		/* S-15.197: the prompt for a package whose signature does not
		 * match; then a valid package's selection */
		s15_select_prompt_open(&sel, &wb_device_opxy, NULL, 0);
		s15_up_select(&menu, &info, &sel, 0);
		bad |= shot(d, "upgrade-sig-prompt");
		info.valid = true;
		info.row[S15_STEP_KEYBOARD].kind = S15_ROW_PICK;
		s15_select_open(&sel, &wb_device_opxy, 0x3Fu, NULL, 0);
		s15_up_select(&menu, &info, &sel, 0);
		bad |= shot(d, "upgrade-signed");
	}

	bad |= view_shots(d);
	bad |= nav_shots(d, UI_NAV_BUTTONS, "buttons");
	bad |= nav_shots(d, UI_NAV_PAGES, "pages");
	bad |= nav_shots(d, UI_NAV_KNOB, "knob");
	bad |= nav_shots(d, UI_NAV_UNFOLD, "unfold");
	bad |= installer_shots(d);
	return bad;
}
