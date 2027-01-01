/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15 held mode: the menu's rules on every key of every screen and state
 * (test_rules), the screens of tests/vectors/s15/ui/screens.json, and the
 * behavior the requirements state.
 *
 * The effect of a key is read back from what the menu does, never from
 * the menu's own account of it: the fake environment records every
 * operation, and a recording log captures every line the console appends
 * (S-15.004).
 *
 * Requirements: S-15.004, S-15.010, S-15.011, S-15.012, S-15.013, S-15.014, S-15.015,
 * S-15.020, S-15.031, S-15.032, S-15.042, S-15.043, S-15.050, S-15.051,
 * S-15.052, S-15.060, S-15.061, S-15.062, S-15.065, S-15.071, S-15.072,
 * S-15.073, S-15.081, S-15.082, S-15.092, S-15.093, S-15.094, S-15.095, S-15.100,
 * S-15.102, S-15.103, S-15.104, S-15.105, S-15.115, S-15.140, S-15.161,
 * S-15.170, S-15.172, S-15.175, S-15.180, S-15.190, S-15.194, S-15.195, S-15.208,
 * S-05.033, S-16.012,
 * S-16.123, S-16.161.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "waffle/boot/device.h"
#include "waffle/log/log.h"
#include "waffle/ui/menu.h"
#include "waffle/ui/prompt.h"
#include "s14_check.h"
#define S15V_SCREENS
#define S15V_PROMPT_KEYS

#define S15V_UPGRADE
#define S15V_OSW
#define S15V_DEVICE_1F
#include "vectors/s15_vectors.h"

/* ---- the fake environment ------------------------------------------- */

#define MAXREC 64
#define ROWLEN (S15_LINE + 16)    /* a row as rows() writes it */

struct fake {
	/* file system */
	bool refused;
	bool lost;                        /* the slave stopped answering */
	bool format_fails;                /* S-15.072: a failed format */
	bool refused_after;               /* the remount's result */
	bool dlc;
	unsigned npacks;
	const char *pack_names[9];
	const char *manifests[9];
	const char *fail_remove;          /* a path whose removal fails */
	enum s15_os_write osw;            /* the result when osw_case is NULL */
	const struct s15v_osw *osw_case;  /* the write the fake plays (S-15.094) */
	struct s15_osw_end osw_in;        /* *end as the menu passed it */
	char osw_progress[ROWLEN];        /* the last row after the Write step's progress */
	bool osw_same;                    /* an equal value did not change the screen */
	/* records */
	enum s15_usb_set usb[MAXREC];
	unsigned n_usb;
	char removed[MAXREC][300];
	unsigned n_removed;
	unsigned volcal, leds_start, leds_end, erase_fat, format, os_write,
		 reset_w7, sysinfo, scan;
	bool restart_line;                /* shown before the board's reset */
	int option;                       /* -1 none, 0 off, 1 on */
	unsigned saves;                   /* settings_save calls */
	struct s15_settings saved;        /* the last one's settings */
	unsigned powers;                  /* S-07.089: power_set calls */
	bool power_no;                    /* S-15.209: the PSoC keeps no power settings */
	unsigned keys_reads;              /* S-15.015: the keys asked for at a hold's end */
	unsigned keys_late;               /* a key whose release waits until then, + 1 */
	bool keys_dead;                   /* no answer */
	bool power_c; uint8_t power_m;    /* the last one's values */
	unsigned dir_checks, vol_checks;
	unsigned order;                   /* sequence counter */
	unsigned sysinfo_at, disk_at;
	bool disk_shows_screen, disk_shows_usb;
	/* S-15.190: continue to the OS */
	unsigned cont;                    /* continue_os calls */
	bool cont_view;                   /* the restarting view shown at the call */
	unsigned leds_end_at_cont;        /* the key test's ends by then */
	/* S-15.172: what a save gives, and the start in boot menu a start
	 * then reads when it was not saved */
	enum s15_store_save store_rc;
	bool store_after;
	/* S-15.194: Start /os.ldr once; what the check gives */
	unsigned once_checks, once;
	bool once_view;                   /* the restarting view shown at the call */
	enum s15_once once_rc;
	struct s15_os_file once_file;
	/* S-02.105: the factory reset's clears and what they give */
	unsigned clears;
	enum s15_store_save clear_rc;
	/* S-15.082: the start log read again, and what it reads then */
	unsigned log_reads;
	bool log_change;
	/* S-15.191: the scans before a write, when each came in the order,
	 * and whether the console's last line was the checking line then */
	unsigned files_scans, files_at;
	bool files_line;
	unsigned usb_at_files;            /* USB sets started before the scan */
	unsigned removed_at_files;        /* removals made before it */
	unsigned saves_at_files;
	/* S-15.203: the OS files of /os the list reads, and the file the
	 * menu last named for a write or a start */
	bool osf_fails;
	unsigned osf_n, osf_more, osf_reads;
	const char *osf_names[16];
	uint32_t osf_sizes[16];
	char osf_path[S15_OS_NAME_MAX + 16u];
	unsigned osf_place, osf_named;
	unsigned os_saves;		/* S-15.231 */
	struct s15_os_saved os_saved;	/* what the fake answers */
	/* S-15.206: the trusted key's saves, the key last given, what they give */
	unsigned key_saves;
	uint8_t key[S15_KEY_MAX];
	size_t key_n;
	enum s15_store_save key_rc;
	bool key_stored;                  /* a key is stored after the save */
};

static struct fake F;
static unsigned n_app;    /* lines appended, recorded by the log below */

static struct s15_menu M;

static void f_usb(void *c, enum s15_usb_set s)
{
	(void)c;
	if (F.n_usb < MAXREC)
		F.usb[F.n_usb++] = s;
	if (s == S15_USB_DISK) {
		struct s15_frame fr;

		F.disk_at = ++F.order;
		/* S-15.100: what a frame drawn while the set starts shows */
		s15_menu_frame(&M, &fr);
		F.disk_shows_screen = M.screen == S15_SCR_UPGRADE;
		F.disk_shows_usb = (fr.status & S15_STATUS_USB) != 0u;
	}
}

static void f_volcal(void *c) { (void)c; F.volcal++; }

static void f_leds(void *c, bool start)
{
	(void)c;
	if (start)
		F.leds_start++;
	else
		F.leds_end++;
}

static bool f_refused(void *c) { (void)c; F.vol_checks++; return F.refused; }
static bool f_lost(void *c) { (void)c; return F.lost; }

static bool f_dir_exists(void *c, const char *path)
{
	(void)c;
	F.dir_checks++;
	return strcmp(path, "/yaffs2/content/dlc") == 0 && F.dlc;
}

static bool f_pack_dir(void *c, size_t i, char name[S15_NAME_MAX + 1])
{
	(void)c;
	if (!F.dlc || i >= F.npacks)
		return false;
	snprintf(name, S15_NAME_MAX + 1, "%s", F.pack_names[i]);
	return true;
}

static size_t f_manifest(void *c, const char *dir, uint8_t *buf, size_t max)
{
	(void)c;
	for (unsigned i = 0; i < F.npacks; i++)
		if (strcmp(F.pack_names[i], dir) == 0 && F.manifests[i] != NULL) {
			size_t n = strlen(F.manifests[i]);

			n = n < max ? n : max;
			memcpy(buf, F.manifests[i], n);
			return n;
		}
	return 0;
}

/* The long calls hold the keys, as the board's do (board/ui/services.c). */
static bool f_remove(void *c, const char *path)
{
	(void)c;
	s15_menu_hold(&M);
	if (F.n_removed < MAXREC)
		snprintf(F.removed[F.n_removed++], 300, "%s", path);
	if (F.fail_remove != NULL && strcmp(path, F.fail_remove) == 0)
		return false;
	if (strcmp(path, "/yaffs2/content/dlc") == 0) {
		F.dlc = false;
		F.npacks = 0;
	}
	if (strncmp(path, "/yaffs2/content/dlc/", 20) == 0)
		for (unsigned i = 0; i < F.npacks; i++)
			if (strcmp(path + 20, F.pack_names[i]) == 0) {
				for (unsigned j = i; j + 1 < F.npacks; j++) {
					F.pack_names[j] = F.pack_names[j + 1];
					F.manifests[j] = F.manifests[j + 1];
				}
				F.npacks--;
				break;
			}
	return true;
}

static void f_erase(void *c) { (void)c; s15_menu_hold(&M); F.erase_fat++; }
static struct s15_boot BOOT;

static bool f_format(void *c)
{
	(void)c;
	s15_menu_hold(&M);
	F.format++;
	/* the remount scans the erased volume (S-12.057) */
	if (BOOT.files_way == S15_FILES_RESTORED)
		BOOT.files_way = S15_FILES_NO_CKPT;
	F.refused = F.refused_after;	/* the remount after every format */
	return !F.format_fails;
}
static void f_os_write(void *c, struct s15_osw_end *end);
/* The restart: its line is the console's last when the board is called. */
static void f_reset(void *c)
{
	size_t n = 0;
	const char *s = M.con.count != 0u ?
			s15_console_row(&M.con, M.con.count - 1u, &n) : "";

	(void)c;
	F.reset_w7++;
	F.restart_line = n == strlen(s15_restarting) &&
			 memcmp(s, s15_restarting, n) == 0;
}
static void f_sysinfo(void *c) { (void)c; F.sysinfo++; F.sysinfo_at = ++F.order; }
static void f_scan(void *c) { (void)c; F.scan++; }
static void f_option(void *c, bool on) { (void)c; F.option = on; }

static enum s15_store_save f_settings(void *c, const struct s15_settings *s,
				      struct s15_settings *now)
{
	(void)c;
	F.saves++;
	F.saved = *s;
	*now = *s;
	if (F.store_rc != S15_STORE_SAVED)
		now->start_menu = F.store_after;
	return F.store_rc;
}

/* S-07.089: the power settings given to the PSoC */
static void f_power(void *c, bool confirm, uint8_t minutes)
{
	(void)c;
	F.powers++;
	F.power_c = confirm;
	F.power_m = minutes;
}

static bool f_power_ready(void *c)
{
	(void)c;
	return !F.power_no;
}

/* S-15.015: the keys read as a hold's time ends: what waited on the link, here
 * one key's release, comes as a key event; keys_dead: no answer. */
static bool f_keys_read(void *c)
{
	(void)c;
	F.keys_reads++;
	if (F.keys_late != 0u) {
		const unsigned k = F.keys_late - 1u;

		F.keys_late = 0;
		s15_menu_key(&M, k, false);
	}
	return !F.keys_dead;
}

static void f_continue(void *c)
{
	size_t n = 0;
	const char *s = M.con.count != 0u ?
			s15_console_row(&M.con, M.con.count - 1u, &n) : "";

	(void)c;
	F.cont++;
	F.cont_view = M.screen == S15_SCR_STARTING && !M.keytest &&
		      n == strlen(s15_cont_restarting) &&
		      memcmp(s, s15_cont_restarting, n) == 0;
	F.leds_end_at_cont = F.leds_end;
}


/* S-15.082: a read of the start log that finds one more start each time. */
static void f_logread(void *c)
{
	(void)c;
	F.log_reads++;
	if (F.log_change)
		BOOT.start_log_used++;
}

/* S-12.062: the board's scan; the mount is a scanned one afterwards. */
static void f_files(void *c)
{
	size_t n = 0;
	const char *s = M.con.count != 0u ?
			s15_console_row(&M.con, M.con.count - 1u, &n) : "";

	(void)c;
	s15_menu_hold(&M);
	F.files_scans++;
	F.files_at = ++F.order;
	F.usb_at_files = F.n_usb;
	F.removed_at_files = F.n_removed;
	F.saves_at_files = F.saves;
	F.files_line = n == strlen(s15_checking_files) &&
		       memcmp(s, s15_checking_files, n) == 0;
	BOOT.files_way = S15_FILES_FOR_WRITE;
}

/* S-15.206 */
static enum s15_store_save f_key_save(void *c, const uint8_t *key, size_t n, bool *set)
{
	(void)c;
	F.key_saves++;
	F.key_n = n;
	if (n != 0u && n <= sizeof F.key)
		memcpy(F.key, key, n);
	if (F.key_rc == S15_STORE_SAVED)
		F.key_stored = n != 0u;
	*set = F.key_stored;
	return F.key_rc;
}

static enum s15_store_save f_clear(void *c)
{
	(void)c;
	F.clears++;
	return F.clear_rc;
}

/* S-15.194 */
static enum s15_once f_once_check(void *c, struct s15_os_file *file)
{
	(void)c;
	F.once_checks++;
	*file = F.once_file;
	return F.once_rc;
}

static void f_once(void *c)
{
	size_t n = 0;
	const char *s = M.con.count != 0u ?
			s15_console_row(&M.con, M.con.count - 1u, &n) : "";

	(void)c;
	F.once++;
	F.once_view = M.screen == S15_SCR_STARTING &&
		      n == strlen(s15_once_restarting) &&
		      memcmp(s, s15_once_restarting, n) == 0;
}

/* S-15.203 */
static bool f_os_files(void *c, struct s15_os_files *out)
{
	(void)c;
	F.osf_reads++;
	if (F.osf_fails)
		return false;
	for (unsigned i = 0; i < F.osf_n; i++) {
		s15_os_files_offer(out, F.osf_names[i]);
	}
	for (unsigned i = 0; i < out->n; i++)
		for (unsigned j = 0; j < F.osf_n; j++)
			if (strcmp(out->name[i], F.osf_names[j]) == 0)
				out->size[i] = F.osf_sizes[j];
	out->more += F.osf_more;
	return true;
}

static void f_os_file(void *c, const char *path, unsigned place)
{
	(void)c;
	F.osf_named++;
	snprintf(F.osf_path, sizeof F.osf_path, "%s", path != NULL ? path : "");
	F.osf_place = place;
}

/* S-15.231: the save the fake plays, and what the menu showed in it. */
static void expect_screen(const char *name);
static void f_os_save(void *c, struct s15_os_saved *out)
{
	uint32_t changes;

	(void)c;
	F.os_saves++;
	CHECK(M.busy, "S-15.231 no key acts while it runs");
	s15_os_save_progress(&M, 45, 100);
	changes = s15_menu_changes(&M);
	s15_os_save_progress(&M, 450, 1000);
	CHECK(s15_menu_changes(&M) == changes, "S-15.231 drawn when the percent moves");
	expect_screen("os_saving");
	*out = F.os_saved;
}

static const struct s15_env_ops env = {
	f_usb, f_volcal, f_leds, f_refused, f_dir_exists, f_pack_dir,
	f_manifest, f_remove, f_erase, f_format, f_os_write, f_reset,
	f_sysinfo, f_scan, f_option, f_settings, NULL, f_lost, f_continue,
	f_logread, f_files, f_clear, f_once_check, f_once,
	NULL, NULL, NULL, NULL, NULL, f_os_files, f_os_file, f_key_save, f_power,
	f_power_ready, f_keys_read, f_os_save,
};

/* A board with no boot store, no continue_os for the host and no file
 * start (the test OS). */
static const struct s15_env_ops env_bare = {
	f_usb, f_volcal, f_leds, f_refused, f_dir_exists, f_pack_dir,
	f_manifest, f_remove, f_erase, f_format, f_os_write, f_reset,
	f_sysinfo, f_scan, f_option, NULL, NULL, f_lost, NULL,
	NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
	NULL, NULL, NULL,
};

static void clear_records(void)
{
	F.n_usb = F.n_removed = 0;
	F.volcal = F.leds_start = F.leds_end = F.erase_fat = F.format = 0;
	F.os_write = F.reset_w7 = F.sysinfo = F.scan = 0;
	F.once_checks = F.once = 0;
	F.once_view = false;
	F.option = -1;
	F.saves = 0;
	F.powers = 0;
	F.dir_checks = F.vol_checks = 0;
	F.order = F.sysinfo_at = F.disk_at = 0;
	F.cont = 0;
	F.clears = 0;
}

static void reset_fake(void)
{
	n_app = 0;
	memset(&F, 0, sizeof F);
	F.osw = S15_OSW_OK;
	F.once_rc = S15_ONCE_FILE;	/* no /os.ldr unless a test puts one */
	F.once_file.why = S15_OSW_WHY_MISSING;
	F.once_file.value = 2u;
	clear_records();
}

static bool usb_called(enum s15_usb_set s)
{
	for (unsigned i = 0; i < F.n_usb; i++)
		if (F.usb[i] == s)
			return true;
	return false;
}

static bool removed(const char *path)
{
	for (unsigned i = 0; i < F.n_removed; i++)
		if (strcmp(F.removed[i], path) == 0)
			return true;
	return false;
}

/* ---- a log that records appended lines ------------------------------ */

#define MAXLINES 128
static char app[MAXLINES][100];
static unsigned n_log_frames;

static bool rec_send(void *c, uint8_t route, uint8_t id, const uint8_t *p,
		     size_t len)
{
	size_t tl = s14_tag_len(p + 4, len - 4u), n = len - 4u - tl;

	(void)c;
	(void)route;
	(void)id;
	n_log_frames++;
	if (n_app < MAXLINES) {
		n = n < 99 ? n : 99;
		memcpy(app[n_app], p + 4 + tl, n);
		app[n_app][n] = '\0';
		n_app++;
	}
	return true;
}

static const struct s14_link_ops rec_link = { rec_send, NULL };
static struct s14_log LOG;

static bool appended(const char *s)
{
	for (unsigned i = 0; i < n_app; i++)
		if (strcmp(app[i], s) == 0)
			return true;
	return false;
}

/* ---- menus ------------------------------------------------------------- */

static void default_boot(void)
{
	memset(&BOOT, 0, sizeof BOOT);
	BOOT.version = "0.3.1";
	BOOT.reason = 10;
	BOOT.unit_serial = "AB123456";
	BOOT.chip_serial = "0011223344556677";
	BOOT.psoc_serial = "PSOC0001";
	BOOT.os_version = "1.2.0";
	BOOT.sw_version = "1.2.0";
	BOOT.ble_version = "1.0.1";
	BOOT.psoc_version = "1.0.7";
	BOOT.provisioned = true;
	BOOT.start_log = S15_LOG_OK;
	BOOT.start_log_used = 41;
	BOOT.start_log_erase = 256;
	s15_settings_defaults(&BOOT.settings, &wb_device_opxy);
	BOOT.settings.dev_mode = true;	/* most tests use the developer menu */
}

/* The menu's clock (S-15.015), as the board gives it: ms since start(). */
static uint32_t T;
/* The device held mode runs on; the OP-XY but in test_op1f(). */
static const struct wb_device *menu_dev = &wb_device_opxy;

static void start(void)
{
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, menu_dev, &BOOT, &env, &LOG);
	T = 0;
	s15_menu_tick(&M, T);
	s15_menu_start(&M);
}

/* The time passes by ms. */
static void tick(uint32_t ms)
{
	T += ms;
	s15_menu_tick(&M, T);
}

/* A key event, then the board's pass: it reads what a long operation left
 * and releases the keys (opxy_held_settle()). */
static void ev(unsigned key, bool down)
{
	s15_menu_event(&M, key, down);
	s15_menu_release(&M);
}

static void press(unsigned key)
{
	ev(key, true);
	ev(key, false);
}

/* S-15.015: key held for the hold's time, then released. */
static void hold(unsigned key)
{
	ev(key, true);
	tick(S15_HOLD_MS);
	ev(key, false);
}

/* The console's shown rows, as screens.json writes lines ("style:text",
 * or the text alone in the style text). */
static size_t rows(const char **out, char buf[S15_ROWS][ROWLEN])
{
	unsigned i;

	for (i = 0; i < M.con.count; i++) {
		size_t n;
		const char *s = s15_console_row(&M.con, i, &n);
		enum s15_style st = s15_console_row_style(&M.con, i);

		if (st == S15_ST_TEXT)
			snprintf(buf[i], ROWLEN, "%.*s", (int)n, s);
		else
			snprintf(buf[i], ROWLEN, "%s:%.*s", s15_style_names[st],
				 (int)n, s);
		out[i] = buf[i];
	}
	return i;
}

/* The last shown row, as rows() writes it. */
static const char *last_row(char *buf)
{
	const char *got[S15_ROWS];
	char b[S15_ROWS][ROWLEN];
	size_t n = rows(got, b);

	snprintf(buf, ROWLEN, "%s", n ? got[n - 1u] : "");
	return buf;
}

/* The row k from the end (0: the last), as rows() writes it. */
static const char *row_back(char *buf, size_t k)
{
	const char *got[S15_ROWS];
	char b[S15_ROWS][ROWLEN];
	size_t n = rows(got, b);

	snprintf(buf, ROWLEN, "%s", n > k ? got[n - 1u - k] : "");
	return buf;
}

/* The idle disk form's back line closes the console (S-15.103). */
static bool back_last(void)
{
	char b[ROWLEN];

	return strcmp(last_row(b), "back:8 Back to Main Menu") == 0 &&
	       strcmp(row_back(b, 1), "") == 0;
}

/* A row of the console now, as rows() writes it. */
static bool on_screen(const char *s)
{
	const char *got[S15_ROWS];
	char b[S15_ROWS][ROWLEN];
	size_t n = rows(got, b);

	for (size_t i = 0; i < n; i++)
		if (strcmp(got[i], s) == 0)
			return true;
	return false;
}

/* S-15.140: the option's item, idle and held. */
#define OPTION_IDLE "item:2 Turn on (hold to select)"
#define OPTION_ARMED "armed:2 Turn on (hold to select)"

/* ---- the OS write the fake plays (S-15.094) ---------------------------- */

static int named(const char *const *names, size_t n, const char *s)
{
	for (size_t i = 0; i < n; i++)
		if (strcmp(names[i], s) == 0)
			return (int)i;
	return -1;
}

static const char *const osw_steps[] = { "read", "check", "target", "erase", "write", "verify", "activate" };
static const char *const osw_whys[] = {
	"", "refused", "missing", "directory", "read", "memory", "too_small", "too_large", "no_room",
	"select", "emmc_read", "emmc_write", "erase", "mismatch", "", "flush", "reads_differ", "not_os",
};
static const char *const osw_emmc_states[] = { "untouched", "unchanged", "bad_header",
					       "both_active", "unconfirmed" };

/* The steps of a case: each done with the values its row names, the one
 * that failed left open; progress on the steps that count it. */
static void osw_play(const struct s15v_osw *c, struct s15_osw_end *end)
{
	int stop = named(osw_steps, S15V_N(osw_steps), c->stop);
	bool failed = c->why[0] != '\0';

	for (unsigned s = 0; s < S15_OSW_STEP_COUNT && !(failed && stop < 0); s++) {
		bool counted = s == S15_OSW_STEP_READ || s == S15_OSW_STEP_ERASE ||
			       s == S15_OSW_STEP_WRITE || s == S15_OSW_STEP_VERIFY;

		s15_osw_step(&M, (enum s15_osw_step)s);
		if (counted) {
			s15_osw_progress(&M, 1, 2);
			if (s == S15_OSW_STEP_WRITE) {
				uint32_t changes = s15_menu_changes(&M);

				last_row(F.osw_progress);
				s15_osw_progress(&M, 2, 4);	/* still 50% */
				F.osw_same = s15_menu_changes(&M) == changes;
			}
		}
		if (failed && (int)s == stop)
			break;
		if (counted)
			s15_osw_progress(&M, 2, 2);
		s15_osw_done(&M, s == S15_OSW_STEP_READ ? c->length :
				 s == S15_OSW_STEP_CHECK ? (c->length + 511u) / 512u + 1u :
				 s == S15_OSW_STEP_TARGET || s == S15_OSW_STEP_ACTIVATE ? c->target : 0u,
			     s == S15_OSW_STEP_CHECK ? c->boot_size / 512u : 0u);
	}
	end->result = strcmp(c->result, "ok") == 0 ? S15_OSW_OK :
		      strcmp(c->result, "unreadable") == 0 ? S15_OSW_UNREADABLE : S15_OSW_FAILED;
	end->why = (enum s15_osw_why)named(osw_whys, S15V_N(osw_whys), c->why);
	end->emmc = (enum s15_osw_emmc)named(osw_emmc_states, S15V_N(osw_emmc_states), c->emmc);
	end->part = c->part;
	end->target = c->target;
	end->value = c->value;
	end->limit = c->limit;
	end->select0_failed = c->select0_failed;
}

static void f_os_write(void *c, struct s15_osw_end *end)
{
	(void)c;
	s15_menu_hold(&M);
	F.os_write++;
	F.osw_in = *end;
	if (F.osw_case != NULL)
		osw_play(F.osw_case, end);
	else
		end->result = F.osw;
}

static const struct s15v_screen *screen_vec(const char *name)
{
	for (size_t i = 0; i < S15V_N(s15v_screens); i++)
		if (strcmp(s15v_screens[i].name, name) == 0)
			return &s15v_screens[i];
	return NULL;
}

/* The console equals a screen of screens.json. */
static void expect_screen(const char *name)
{
	const char *got[S15_ROWS];
	char buf[S15_ROWS][ROWLEN];
	size_t n = rows(got, buf), i;
	const struct s15v_screen *s = screen_vec(name);

	CHECK(s != NULL, "no screen %s", name);
	if (s == NULL)
		return;
	for (i = 0; i < n && s->lines[i] != NULL; i++)
		CHECK(strcmp(got[i], s->lines[i]) == 0,
		      "%s row %zu: '%s', want '%s'", name, i, got[i],
		      s->lines[i]);
	CHECK(s->lines[i] == NULL && i == n, "%s: %zu rows", name, n);
}

/* The newest rows of the console end with these lines. */
static void expect_tail(const char *name)
{
	const char *got[S15_ROWS];
	char buf[S15_ROWS][ROWLEN];
	size_t n = rows(got, buf), k = 0, i;
	const struct s15v_screen *s = screen_vec(name);

	if (s == NULL)
		return;
	while (s->lines[k] != NULL)
		k++;
	CHECK(n >= k, "%s: tail of %zu rows", name, k);
	for (i = 0; i < k && n >= k; i++)
		CHECK(strcmp(got[n - k + i], s->lines[i]) == 0,
		      "%s tail row %zu: '%s'", name, i, got[n - k + i]);
}

/* The title bar names the screen as screens.json's titles. */
static void expect_title(const char *screen)
{
	struct s15_frame f;
	const char *want = NULL;

	for (size_t i = 0; i < S15V_N(s15v_titles); i++)
		if (strcmp(s15v_titles[i].screen, screen) == 0)
			want = s15v_titles[i].title;
	s15_menu_frame(&M, &f);
	CHECK(want != NULL && f.title != NULL && strcmp(f.title, want) == 0,
	      "title of %s: '%s'", screen, f.title ? f.title : "");
}

/* S-15.082: Device Info's second page, the start log read again each time
 * it opens; 8 goes back to the first page, no other key leaves it. */
static void info2_with(enum s15_log st, unsigned slot, unsigned used,
		       unsigned unfinished, const char *name)
{
	reset_fake(); default_boot();
	BOOT.start_log = (uint8_t)st;
	BOOT.start_log_slot = (uint8_t)slot;
	BOOT.start_log_used = (uint16_t)used;
	BOOT.start_log_unfinished = (uint16_t)unfinished;
	start();
	press(0x09);
	press(0x06);
	CHECK(M.screen == S15_SCR_INFO2 && F.log_reads == 1u, "S-15.082 %s opened", name);
	expect_screen(name);
}

static void test_info2(void)
{
	reset_fake(); default_boot(); BOOT.version = "1.0.0"; start();
	press(0x00);
	CHECK(F.log_reads == 0u, "S-15.082 the first page reads no log");
	press(0x06);
	expect_screen("info2");
	expect_title("info2");
	CHECK(F.log_reads == 1u, "S-15.082 read as it opens");
	press(0x06);                /* only 8 leaves it */
	press(0x0d);
	press(0x12);
	press(0x00);
	CHECK(M.screen == S15_SCR_INFO2 && F.log_reads == 1u, "S-15.082 other keys stay");
	press(0x15);
	CHECK(M.screen == S15_SCR_INFO, "S-15.082 8 back to Device Info");
	expect_screen("info");
	/* opened again: read again, and the new count shown */
	F.log_change = true;
	press(0x0a);                /* knob 1's click is digit 1 too */
	CHECK(F.log_reads == 2u && BOOT.start_log_used == 42u, "S-15.082 read again");
	{
		const char *got[S15_ROWS];
		char buf[S15_ROWS][ROWLEN];

		CHECK(rows(got, buf) > 1u &&
		      strcmp(got[1], "kv:Starts logged\t42 of 16384") == 0,
		      "S-15.082 the new count");
	}
	press(0x15);
	press(0x15);
	expect_screen("main_plain");
	info2_with(S15_LOG_OK, 1u, 3u, 2u, "info2_slot2");
	info2_with(S15_LOG_FULL, 0u, 0u, 0u, "info2_full");
	info2_with(S15_LOG_ODD, 0u, 0u, 0u, "info2_odd");
	info2_with(S15_LOG_NONE, 1u, 0u, 0u, "info2_none");
	info2_with(S15_LOG_UNREAD, 0u, 0u, 0u, "info2_unread");
	/* a board with no read: the page shows what held mode began with */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	press(0x09);
	press(0x06);
	expect_screen("info2");
}

/* S-15.208: the Battery page, from Device Info's 2: opened with nothing
 * read, the board told once; the values the board gives replace the rows
 * that change, unlogged; only 8 leaves it, for Device Info. */
static struct s15_battery batt_values(int32_t ma, uint8_t charge, uint16_t mv, int16_t temp)
{
	struct s15_battery b;

	memset(&b, 0, sizeof b);
	b.report = S15_GOT_OK;
	b.present = true;
	b.charge = charge;
	b.mv = mv;
	b.ma = ma;
	b.temp = temp;
	b.supply = S15_GOT_OK;
	b.limit_ma = 500u;
	b.gauge = S15_GOT_OK;
	b.remaining_mah = 4410u;
	b.full_mah = 5000u;
	b.design_mah = 5307u;
	return b;
}

static void test_battery(void)
{
	struct s15_battery b;
	unsigned lines_logged;
	bool once, again;

	reset_fake(); default_boot(); BOOT.version = "1.0.0"; start();
	CHECK(!s15_menu_battery_shown(&M) && !s15_menu_battery_opened(&M),
	      "S-15.208 not shown before it opens");
	press(0x00);
	press(0x07);
	CHECK(M.screen == S15_SCR_BATTERY && s15_menu_battery_shown(&M), "S-15.208 2 opens it");
	expect_screen("battery_unread");
	expect_title("battery");
	once = s15_menu_battery_opened(&M);
	again = s15_menu_battery_opened(&M);
	CHECK(once && !again, "S-15.208 the opening told once");
	lines_logged = n_app;
	b = batt_values(-312, 87u, 3987u, 27);
	s15_menu_battery(&M, &b);
	expect_screen("battery_discharging");
	CHECK(n_app == lines_logged, "S-15.004 the values' rows not logged");
	b = batt_values(980, 42u, 3912u, -3);
	b.limit_ma = 1500u;
	b.remaining_mah = 2100u;
	s15_menu_battery(&M, &b);
	expect_screen("battery_charging");
	b = batt_values(3, 100u, 4180u, 30);
	b.supplying = true;
	b.gauge = S15_GOT_NO_REPLY;
	s15_menu_battery(&M, &b);
	expect_screen("battery_full_supplying");
	b = batt_values(0, 0u, 0u, 0);
	b.present = false;
	b.supply = S15_GOT_NO_REPLY;
	b.remaining_mah = 0u;
	b.full_mah = 5307u;
	s15_menu_battery(&M, &b);
	expect_screen("battery_absent");
	/* only 8 leaves it; Device Info's 2 opens it afresh */
	press(0x06);
	press(0x07);
	press(0x0d);
	press(0x12);
	CHECK(M.screen == S15_SCR_BATTERY && n_app == lines_logged, "S-15.208 other keys stay");
	press(0x15);
	CHECK(M.screen == S15_SCR_INFO && !s15_menu_battery_shown(&M), "S-15.208 8 back to Device Info");
	expect_screen("info");
	b = batt_values(-312, 87u, 3987u, 27);
	s15_menu_battery(&M, &b);
	expect_screen("info");
	press(0x07);
	expect_screen("battery_unread");
	CHECK(s15_menu_battery_opened(&M), "S-15.208 a new opening told");
	/* the approval over it, and back to it */
	CHECK(s15_menu_approve_open(&M) && M.screen == S15_SCR_APPROVE,
	      "S-15.198 the approval opens over the Battery page");
	press(0x15);
	CHECK(s15_menu_approve_result(&M) == S15_APPROVE_REFUSED &&
	      M.screen == S15_SCR_BATTERY && s15_menu_battery_opened(&M),
	      "S-15.198 the Battery page again, opened afresh");
}

/* ---- the boot prompt: S-15.180 ---------------------------------------- */

/* The boot prompt, which is shown before held mode and whose keys
 * ui/prompt.h reads: a screen of its own past ui/menu.h's. */
#define SCR_PROMPT 100u

/* The prompt's next screen and effect for one key event on a prompt with
 * no key down when it opened. */
static void prompt_transition(unsigned key, bool down, unsigned *next,
			      const char **effect)
{
	struct s15_prompt p;

	s15_prompt_open(&p, &wb_device_opxy, NULL);
	s15_prompt_key(&p, key, down);
	switch (s15_prompt_choice(&p)) {
	case S15_PROMPT_START:
		*next = SCR_PROMPT;
		*effect = "start_os";
		break;
	case S15_PROMPT_HELD:
		*next = S15_SCR_MAIN;
		*effect = "held_mode";
		break;
	case S15_PROMPT_WAIT:
	default:
		*next = SCR_PROMPT;
		*effect = "none";
		break;
	}
}

/* ---- the menu's rules: every screen and state, every key ---------- */

enum { OPT_OFF, OPT_PENDING, OPT_ON };
enum { MTP_OFF, MTP_VENDOR, MTP_STANDARD };

/* A screen with the flags that change what its keys do. */
struct rstate {
	const char *name; unsigned screen;
	bool devmode, packs, armed; unsigned opt;      /* Main, system, settings, option, upgrade (opt) */
	bool color;                                   /* Display (S-15.173); true elsewhere */
	unsigned pending;                              /* Packs; the option's screen: 1 while
							  the key that opened it is down */
	bool refused, fpend;                           /* Format */
	unsigned mtp; bool osw_done, osw_written;      /* Factory; the OS write's result shown */
	bool macos;                                   /* Settings and factory (S-15.174); true elsewhere */
	bool midi, idle, begun;                        /* Upgrade */
};

static const struct rstate rstates[] = {
	{ "devmode=0,screen=main", S15_SCR_MAIN, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "devmode=1,screen=main", S15_SCR_MAIN, true, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "pending=0,screen=packs", S15_SCR_PACKS, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "pending=1,screen=packs", S15_SCR_PACKS, false, false, false, OPT_OFF, true, 1u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "pending=2,screen=packs", S15_SCR_PACKS, false, false, false, OPT_OFF, true, 2u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "screen=info", S15_SCR_INFO, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "screen=info2", S15_SCR_INFO2, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "screen=battery", S15_SCR_BATTERY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=0,packs=0,screen=system", S15_SCR_SYSTEM, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=1,packs=0,screen=system", S15_SCR_SYSTEM, false, false, true, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=1,packs=0,pending=2,screen=system", S15_SCR_SYSTEM, false, false, true, OPT_OFF, true, 2u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=0,packs=1,screen=system", S15_SCR_SYSTEM, false, true, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=1,packs=1,screen=system", S15_SCR_SYSTEM, false, true, true, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=0,devmode=0,macos=0,opt=off,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_OFF, false, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=0,devmode=0,macos=1,opt=off,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_OFF, false, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=1,devmode=0,macos=0,opt=off,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=1,devmode=0,macos=1,opt=off,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=0,devmode=0,macos=0,opt=on,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_ON, false, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=0,devmode=0,macos=1,opt=on,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_ON, false, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=1,devmode=0,macos=0,opt=on,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=1,devmode=0,macos=1,opt=on,screen=settings", S15_SCR_SETTINGS, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=0,devmode=1,macos=0,opt=off,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_OFF, false, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=0,devmode=1,macos=1,opt=off,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_OFF, false, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=1,devmode=1,macos=0,opt=off,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=1,devmode=1,macos=1,opt=off,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=0,devmode=1,macos=0,opt=on,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_ON, false, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=0,devmode=1,macos=1,opt=on,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_ON, false, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=1,devmode=1,macos=0,opt=on,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "color=1,devmode=1,macos=1,opt=on,screen=settings", S15_SCR_SETTINGS, true, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=0,screen=display", S15_SCR_DISPLAY, false, false, false, OPT_OFF, false, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "color=1,screen=display", S15_SCR_DISPLAY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "power=0,screen=power", S15_SCR_POWER, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "power=1,screen=power", S15_SCR_POWER, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "opener=up,screen=option", S15_SCR_OPTION, true, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "opener=down,screen=option", S15_SCR_OPTION, true, false, false, OPT_OFF, true, 1u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "opt=pending,screen=option", S15_SCR_OPTION, true, false, false, OPT_PENDING, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "fpend=0,refused=0,screen=format", S15_SCR_FORMAT, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "fpend=0,refused=1,screen=format", S15_SCR_FORMAT, false, false, false, OPT_OFF, true, 0u, true, false, MTP_OFF, false, false, true, false, false, false },
	{ "fpend=1,refused=0,screen=format", S15_SCR_FORMAT, false, false, false, OPT_OFF, true, 0u, false, true, MTP_OFF, false, false, true, false, false, false },
	{ "fpend=1,refused=1,screen=format", S15_SCR_FORMAT, false, false, false, OPT_OFF, true, 0u, true, true, MTP_OFF, false, false, true, false, false, false },
	{ "screen=result", S15_SCR_RESULT, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "macos=0,mtp=off,screen=factory", S15_SCR_FACTORY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, false, false, false, false },
	{ "macos=1,mtp=off,screen=factory", S15_SCR_FACTORY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=1,mtp=off,screen=factory", S15_SCR_FACTORY, false, false, true, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "mtp=vendor,screen=factory", S15_SCR_FACTORY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_VENDOR, false, false, true, false, false, false },
	{ "mtp=standard,screen=factory", S15_SCR_FACTORY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_STANDARD, false, false, true, false, false, false },
	{ "mtp=off,osw=done,screen=factory", S15_SCR_FACTORY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, true, false, true, false, false, false },
	{ "mtp=off,osw=written,screen=factory", S15_SCR_FACTORY, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, true, true, false, false, false },
	{ "form=disk,idle=0,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "form=disk,idle=0,opt=on,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "form=disk,idle=1,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, true, false },
	{ "form=disk,idle=1,opt=on,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, false, true, false },
	{ "begun=1,form=disk,idle=0,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, true },
	{ "begun=1,form=disk,idle=0,opt=on,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, false, false, true },
	{ "begun=1,form=disk,idle=1,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, true, true },
	{ "begun=1,form=disk,idle=1,opt=on,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, false, true, true },
	{ "form=midi,idle=0,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, true, false, false },
	{ "form=midi,idle=0,opt=on,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, true, false, false },
	{ "form=midi,idle=1,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, true, true, false },
	{ "form=midi,idle=1,opt=on,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_ON, true, 0u, false, false, MTP_OFF, false, false, true, true, true, false },
	{ "canceled=1,form=disk,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, true, false },
	{ "canceled=1,form=midi,opt=off,screen=upgrade", S15_SCR_UPGRADE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, true, true, false },
	{ "screen=os_files", S15_SCR_OS_FILES, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "files=0,screen=os_files", S15_SCR_OS_FILES, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "screen=os_file", S15_SCR_OS_FILE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=1,pending=2,screen=os_file", S15_SCR_OS_FILE, false, false, true, OPT_OFF, true, 2u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "armed=1,pending=3,screen=os_file", S15_SCR_OS_FILE, false, false, true, OPT_OFF, true, 3u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "screen=os_done", S15_SCR_OS_DONE, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
	{ "screen=boot_prompt", SCR_PROMPT, false, false, false, OPT_OFF, true, 0u, false, false, MTP_OFF, false, false, true, false, false, false },
};


#define NO_KEY 0xFFu

/* S-15.015: the key a state's hold is held with, or NO_KEY. */
static unsigned held_key(const struct rstate *st)
{
	if (st->screen == S15_SCR_SYSTEM && st->armed)
		return st->pending == 2u ? 0x07u : 0x14u;	/* S-15.061 */
	if (st->screen == S15_SCR_FACTORY && st->armed)
		return 0x12u;		/* S-15.094 */
	if (st->screen == S15_SCR_PACKS && st->pending != 0u)
		return st->pending == 1u ? 0x06u : 0x07u;
	if (st->screen == S15_SCR_FORMAT && st->fpend)
		return 0x06u;
	if (st->screen == S15_SCR_OPTION && st->opt == OPT_PENDING)
		return 0x0fu;
	if (st->screen == S15_SCR_OS_FILE && st->armed)
		return st->pending == 2u ? 0x07u : 0x08u;	/* S-15.204 */
	return NO_KEY;
}

static void setup_state(const struct rstate *st)
{
	reset_fake();
	default_boot();
	BOOT.settings.dev_mode = !((st->screen == S15_SCR_MAIN ||
				    st->screen == S15_SCR_SETTINGS) && !st->devmode);
	BOOT.settings.scheme = st->color ? UI_SCHEME_AMBER : UI_SCHEME_MONO;
	BOOT.settings.mtp_macos = st->macos && st->mtp != MTP_STANDARD;
	/* S-15.210, S-15.211: both on, or both off */
	BOOT.settings.power_confirm = strstr(st->name, "power=1") != NULL;
	BOOT.settings.auto_off = BOOT.settings.power_confirm ? 60u : 0u;
	F.dlc = st->packs || st->screen == S15_SCR_PACKS;
	if (F.dlc) {
		F.npacks = 2;
		F.pack_names[0] = "p1";
		F.pack_names[1] = "p2";
	}
	F.refused = st->refused;
	/* S-15.203: two OS files in /os, none for files=0 */
	if (strstr(st->name, "files=0") == NULL) {
		F.osf_n = 2;
		F.osf_names[0] = "a.ldr";
		F.osf_names[1] = "b.ldr";
		F.osf_sizes[0] = F.osf_sizes[1] = 5u << 20;
	}
	if (st->screen == S15_SCR_UPGRADE)
		BOOT.reason = st->midi ? 40 : 30;
	start();
	switch (st->screen) {
	case S15_SCR_PACKS:
		press(0x12);
		press(0x08);
		if (st->pending != 0u)
			ev(held_key(st), true);		/* S-15.015: held */
		break;
	case S15_SCR_INFO:
		press(0x00);
		break;
	case S15_SCR_INFO2:
		press(0x00);
		press(0x06);
		break;
	case S15_SCR_BATTERY:
		press(0x00);
		press(0x07);
		break;
	case S15_SCR_SYSTEM:
		press(0x12);
		if (st->armed)
			ev(held_key(st), true);
		break;
	case S15_SCR_RESULT:
		press(0x12);
		hold(0x14);			/* a factory reset's result */
		break;
	case S15_SCR_SETTINGS:
		press(0x07);
		break;
	case S15_SCR_DISPLAY:
		press(0x07);
		press(0x08);
		break;
	case S15_SCR_POWER:
		press(0x07);
		press(0x09);			/* M4: digit 4, not the white knob */
		break;
	case S15_SCR_OPTION:
		/* S-15.140: opened by 0x07, which stays down for opener=down;
		 * held by a new down of 0x0F */
		press(0x07);
		ev(0x07, true);
		if (st->pending == 0u)
			ev(0x07, false);
		if (st->opt == OPT_PENDING)
			ev(held_key(st), true);
		break;
	case S15_SCR_FORMAT:
		press(0x12);
		press(0x12);
		if (st->fpend)
			ev(held_key(st), true);
		break;
	case S15_SCR_FACTORY:
		press(0x08);
		if (st->mtp == MTP_VENDOR || st->mtp == MTP_STANDARD)
			press(0x07);
		else if (st->osw_done || st->osw_written) {
			F.osw = st->osw_written ? S15_OSW_OK : S15_OSW_FAILED;
			hold(0x12);			/* S-15.094: the write, done */
		} else if (st->armed) {
			ev(held_key(st), true);
		}
		CHECK((M.osw == S15_OSW_VIEW_DONE) == (st->osw_done || st->osw_written),
		      "setup %s: osw", st->name);
		break;
	case S15_SCR_UPGRADE:
		if (!st->idle)
			M.activity = S15_ACT_RUN;
		M.begun = st->begun;
		if (strstr(st->name, "canceled=1") != NULL) {
			/* S-11.096: a selection canceled after a scan */
			M.activity = S15_ACT_SCAN;
			s15_up_canceled(&M);
		}
		break;
	case S15_SCR_OS_FILES:
		press(0x13);
		break;
	case S15_SCR_OS_FILE:
		press(0x13);
		press(0x06);
		if (st->armed)
			ev(held_key(st), true);		/* S-15.015: held */
		break;
	case S15_SCR_OS_DONE:
		press(0x13);
		press(0x06);
		hold(0x08);			/* S-15.205: a removal's result */
		break;
	case S15_SCR_MAIN:
	case S15_SCR_NONE:
	default:
		break;
	}
	CHECK(M.screen == st->screen, "setup %s", st->name);
	if (st->screen == S15_SCR_SETTINGS || st->screen == S15_SCR_UPGRADE)
		M.option_on = st->opt == OPT_ON;
	clear_records();
	n_app = 0;
}

#define MAXTOK 8
struct toks {
	char t[MAXTOK][64];
	unsigned n;
};

static void add(struct toks *t, const char *s)
{
	if (t->n < MAXTOK)
		snprintf(t->t[t->n++], sizeof t->t[0], "%s", s);
}

/* M.armed before the event, for the OS file's holds, the calibration's reset
 * and the developer menu's OS write. */
static enum s15_arm os_armed_before;

static enum s15_arm os_armed(void)
{
	return M.armed == S15_ARM_OS_INSTALL || M.armed == S15_ARM_OS_REMOVE ||
	       M.armed == S15_ARM_VOLCAL || M.armed == S15_ARM_OS_WRITE ?
	       M.armed : S15_ARM_NONE;
}

/* What happened, from the records. */
static void observe(struct toks *t, const struct rstate *st,
		    unsigned key, enum s15_screen before, bool armed_before,
		    bool pending_before, bool fpend_before, bool osw_before,
		    bool pack_before)
{
	char want[48], b[ROWLEN];
	bool reset_ran = removed("/yaffs2/user");
	bool armed_now = M.armed == S15_ARM_RESET;
	/* armed by its key (a redraw of an armed screen is not an arming):
	 * the held row is its label alone */
	bool arm = armed_now && key == 0x14u && appended("7 Factory reset");

	(void)st;
	t->n = 0;
	/* Opening the main screen starts its USB set, opening the system menu
	 * looks at the volume for content/dlc; drawing either again does
	 * neither. */
	if (M.screen == S15_SCR_MAIN && usb_called(S15_USB_MAIN))
		add(t, "open");
	else if (M.screen == S15_SCR_SYSTEM && M.screen != before &&
		 F.vol_checks != 0u)
		add(t, "open");
	else if (M.screen != before && M.screen != S15_SCR_MAIN &&
		 M.screen != S15_SCR_SYSTEM && M.screen != S15_SCR_UPGRADE &&
		 M.screen != S15_SCR_RESULT)
		add(t, "open");
	if (M.screen == S15_SCR_SYSTEM && before == S15_SCR_PACKS &&
	    F.vol_checks == 0u)
		add(t, "redraw");
	/* S-15.094: the developer menu drawn again from the OS write's screen */
	if (M.screen == S15_SCR_FACTORY && osw_before && M.osw == S15_OSW_VIEW_NONE &&
	    appended("5 Write /os.ldr to boot partition (hold to select)"))
		add(t, "redraw");
	if (usb_called(S15_USB_DISK))
		add(t, "open_disk");
	if (armed_before && ((!armed_now && !reset_ran) || arm))
		add(t, "disarm");
	if (arm)
		add(t, "arm");
	/* S-15.140: the option's screen drawn from another, its item held,
	 * its hold canceled with the screen drawn idle again */
	if (appended(s15_option_prompt[0]) && before != S15_SCR_OPTION)
		add(t, "option_prompt");
	if (before == S15_SCR_OPTION && !pending_before && on_screen(OPTION_ARMED) &&
	    strcmp(last_row(b), "step-run:Release to cancel\t0%\t5 s") == 0)
		add(t, "option_arm");
	if (pending_before && F.option != 1 && M.armed != S15_ARM_OPTION &&
	    M.screen == S15_SCR_OPTION && on_screen(OPTION_IDLE) &&
	    strcmp(last_row(b), "back:8 Back to Settings") == 0)
		add(t, "option_cancel");
	if (F.option == 1)
		add(t, "option_on");
	if (F.option == 0)
		add(t, "option_off");
	if (reset_ran)
		add(t, "factory_reset");
	/* S-15.172: a save, for the setting it changed */
	if (F.saves != 0u && F.saved.dev_mode != BOOT.settings.dev_mode)
		add(t, F.saved.dev_mode ? "dev_mode_on" : "dev_mode_off");
	if (F.saves != 0u && F.saved.scheme != BOOT.settings.scheme)
		add(t, s15_scheme_gray(F.saved.scheme) ? "color_off" : "color_on");
	if (F.saves != 0u && F.saved.mtp_macos != BOOT.settings.mtp_macos)
		add(t, F.saved.mtp_macos ? "mtp_macos" : "mtp_windows");
	for (unsigned n = 1; n <= 7; n++) {
		/* drawn now, and drawn held */
		snprintf(want, sizeof want, "%u p%u", n, n);
		if (appended(want)) {
			snprintf(want, sizeof want, "armed:%u p%u", n, n);
			if (!on_screen(want))
				want[0] = '\0';
		}
		if (want[0] == 'a')
			snprintf(t->t[t->n < MAXTOK ? t->n++ : 0], 24, "pending:%u", n);
		snprintf(want, sizeof want, "/yaffs2/content/dlc/p%u", n);
		if (removed(want))
			snprintf(t->t[t->n < MAXTOK ? t->n++ : 0], 24, "remove:%u", n);
	}
	if (F.leds_start)
		add(t, "keytest");
	if (F.volcal)
		add(t, "psoc:48 01");
	if (pack_before && M.armed != S15_ARM_PACK && F.n_removed == 0u &&
	    M.screen == S15_SCR_PACKS)
		add(t, "pack_cancel");
	if (appended("1 Format drive") && M.armed == S15_ARM_FORMAT)
		add(t, "format_confirm");
	if (F.format)
		add(t, "format");
	if (fpend_before && M.armed != S15_ARM_FORMAT && !F.format &&
	    M.screen == S15_SCR_FORMAT)
		add(t, "format_cancel");
	if (usb_called(S15_USB_SERIAL))
		add(t, "usb:serial");
	if (usb_called(S15_USB_MTP_VENDOR))
		add(t, "usb:MTP vendor");
	if (usb_called(S15_USB_MTP))
		add(t, "usb:MTP");
	if (F.os_write)
		add(t, "os_write");
	if (F.reset_w7) {
		add(t, "shutdown");
		add(t, "reset:W7");
	}
	if (F.scan)
		add(t, "scan_now");
	if (F.cont)
		add(t, "continue");
	if (F.once_checks)
		add(t, "once_check");
	if (F.once)
		add(t, "once");
	if (F.saves != 0u && F.saved.start_menu != BOOT.settings.start_menu)
		add(t, F.saved.start_menu ? "start_menu_on" : "start_menu_off");
	/* S-15.210, S-15.211: a power setting saved and given to the PSoC */
	if (F.saves != 0u && F.saved.power_confirm != BOOT.settings.power_confirm)
		add(t, F.saved.power_confirm ? "confirm_on" : "confirm_off");
	if (F.saves != 0u && F.saved.auto_off != BOOT.settings.auto_off) {
		snprintf(want, sizeof want, "auto_off:%u", (unsigned)F.saved.auto_off);
		add(t, want);
	}
	if (F.powers != 0u) {
		snprintf(want, sizeof want, "psoc:a0 %02x %02x", F.power_c ? 1u : 0u,
			 (unsigned)F.power_m);
		add(t, want);
	}
	/* S-15.204: an OS file's hold begun, or canceled with its screen
	 * drawn idle again; S-15.205: its removal */
	if (os_armed_before == S15_ARM_NONE && os_armed() != S15_ARM_NONE)
		add(t, M.armed == S15_ARM_OS_INSTALL ? "os_arm:2" :
		       M.armed == S15_ARM_OS_REMOVE ? "os_arm:3" :
		       M.armed == S15_ARM_VOLCAL ? "volcal_arm" : "osw_arm");
	if ((os_armed_before == S15_ARM_VOLCAL && M.armed == S15_ARM_NONE && F.volcal == 0u &&
	     M.screen == S15_SCR_SYSTEM &&
	     on_screen("item:2 Reset volume calibration (hold to select)")) ||
	    (os_armed_before == S15_ARM_OS_WRITE && M.armed == S15_ARM_NONE &&
	     F.os_write == 0u && M.screen == S15_SCR_FACTORY &&
	     on_screen("item:5 Write /os.ldr to boot partition (hold to select)")))
		add(t, "os_cancel");
	if (os_armed_before != S15_ARM_NONE && M.armed == S15_ARM_NONE &&
	    M.screen == S15_SCR_OS_FILE && F.os_write == 0u && F.n_removed == 0u &&
	    on_screen("item:2 Install\tReplaces the OS at restart"))
		add(t, "os_cancel");
	for (unsigned i = 0; i < F.n_removed; i++)
		if (strncmp(F.removed[i], "/yaffs2/os/", 11) == 0)
			add(t, "os_remove");
}


/* S-15.011 */
static unsigned digit_of(unsigned key)
{
	if (key >= 0x06u && key <= 0x11u)
		return (key - 0x06u) % 4u + 1u;
	if (key >= 0x12u && key <= 0x15u)
		return key - 0x12u + 5u;
	return 0u;
}

static bool tok(const struct toks *t, const char *s)
{
	for (unsigned i = 0; i < t->n; i++)
		if (strcmp(t->t[i], s) == 0)
			return true;
	return false;
}

static bool tok_has(const struct toks *t, const char *s)
{
	for (unsigned i = 0; i < t->n; i++)
		if (strstr(t->t[i], s) != NULL)
			return true;
	return false;
}

/* Exactly one token, s. */
static bool only(const struct toks *t, const char *s)
{
	return t->n == 1u && tok(t, s);
}

/* The rules of S-15 and of the style guide's "Menus and keys"
 * (wiki/Screen-Style-Guide.md), each checked on every key event of every
 * state. */
enum rule {
	R_UP_NONE,            /* S-15.010: a key up has no effect */
	R_MAIN_INFO,          /* Help and digit 4 open Device Info */
	R_MAIN_SYSTEM,        /* Digit 5 opens System; 8 does nothing */
	R_BACK,               /* 8 leaves every screen below the main one */
	R_INFO_ONLY_8,        /* S-15.081: 8 back, 1 the second page */
	R_INFO2_ONLY_8,       /* S-15.082 */
	R_MAIN_SAFE,          /* S-15.031: nothing destructive, no setting */
	R_DEV_MODE,           /* S-15.170: the developer menu's setting */
	R_MTP_TARGET,         /* S-15.174 */
	R_COLOR,              /* S-15.173 */
	R_WHITE_KNOB,         /* S-15.015: the white knob confirms nothing */
	R_RESET_CONFIRMED,    /* S-15.050 */
	R_FROM_SYSTEM,        /* S-15.060: format and packs only from System */
	R_UPGRADE_EXIT,       /* S-15.103 */
	R_OPTION_KEYS,        /* S-15.140 */
	R_UPGRADE_GATE,       /* S-15.103: the com key and digit 6 */
	R_FORMAT_KEYS,        /* S-15.071 */
	R_MTP_BUSY,           /* S-15.092, S-15.093 */
	R_OSW_RESULT,         /* S-15.092, S-15.094, S-15.190 */
	R_PACKS_BACK,         /* S-15.042: 8 draws System again */
	R_SCREEN,             /* S-15.014: always a screen that exists */
	R_PROMPT,             /* S-15.180 */
	R_CANCEL_ONLY,        /* S-15.015: during a hold another key only cancels */
	R_PACK_KEYS,          /* S-15.042 */
	R_RESULT_BACK,        /* a result's view: digit 8 alone */
	R_CONTINUE,           /* S-15.190: digit 6 on a written OS's result, the main screen's 7 */
	R_START_MENU,         /* S-15.175: Settings' digit 6 alone */
	R_HOLD,               /* S-15.015: the hold's time runs the action once */
	R_OS_ONCE,            /* S-15.194: the developer menu's digit 3, an OS file's 2 */
	R_OS_FILES,           /* S-15.203 - S-15.205 */
	R_BATTERY_ONLY_8,     /* S-15.208 */
	R_POWER,              /* S-15.209 - S-15.211: Settings' 4, the Power screen's 1 and 2 */
	R_N
};

static const char *const rule_names[R_N] = {
	"up_none", "main_info", "main_system", "back", "info_only_8", "info2_only_8",
	"main_safe", "dev_mode", "mtp_target", "color", "white_knob",
	"reset_confirmed", "from_system", "upgrade_exit", "option_keys",
	"upgrade_gate", "format_keys", "mtp_busy", "osw_result",
	"packs_back", "screen", "prompt", "cancel_only", "pack_keys",
	"result_back", "continue", "start_menu", "hold", "os_once", "os_files",
	"battery_only_8", "power",
};

static unsigned rule_bad[R_N], rule_seen[R_N];

/* One rule's check: counted always, printed for its first few failures. */
static void rule(enum rule r, bool ok, const char *state, unsigned key,
		 bool down, const struct toks *got)
{
	rule_seen[r]++;
	if (!ok && rule_bad[r]++ >= 3u) {
		check_count++;
		check_failures++;
		return;
	}
	CHECK(ok, "rule %s: %s key 0x%02x %s: screen %u, %u tokens%s%s",
	      rule_names[r], state, key, down ? "down" : "up", (unsigned)M.screen,
	      got->n, got->n ? " first " : "", got->n ? got->t[0] : "");
}

static void rules_prompt(void)
{
	for (unsigned key = 0; key < 72u; key++) {
		for (int edge = 0; edge < 2; edge++) {
			struct toks none = { .n = 0 };
			unsigned next;
			const char *effect;
			const char *want = "none";

			prompt_transition(key, edge == 0, &next, &effect);
			if (edge == 0 && digit_of(key) == 1u)
				want = "start_os";
			else if (edge == 0 && digit_of(key) == 2u)
				want = "held_mode";
			rule(R_PROMPT, strcmp(effect, want) == 0 &&
			     next == (strcmp(want, "held_mode") == 0 ?
				      (unsigned)S15_SCR_MAIN : SCR_PROMPT),
			     "screen=boot_prompt", key, edge == 0, &none);
		}
	}
}

/* S-15.015: a state's hold runs nothing before its time, its action once
 * at it, and nothing more after: not the time, not the key's release. */
static void rules_hold(const struct rstate *st)
{
	const unsigned hk = held_key(st);
	enum s15_screen before;
	struct toks got;
	char want[24], b[ROWLEN];
	bool ab, pb, fb, kb, ok;

	setup_state(st);
	before = M.screen;
	ab = M.armed == S15_ARM_RESET;
	pb = M.armed == S15_ARM_OPTION;
	fb = M.armed == S15_ARM_FORMAT;
	kb = M.armed == S15_ARM_PACK;
	os_armed_before = os_armed();
	tick(S15_HOLD_MS - 1u);
	observe(&got, st, NO_KEY, before, ab, pb, fb, false, kb);
	rule(R_HOLD, got.n == 0u && M.screen == before && M.armed != S15_ARM_NONE &&
	     strcmp(last_row(b), "step-run:Release to cancel\t99%\t1 s") == 0,
	     st->name, hk, true, &got);
	tick(1u);
	observe(&got, st, NO_KEY, before, ab, pb, fb, false, kb);
	snprintf(want, sizeof want, "remove:%u", st->pending);
	/* S-15.061: the request, its result's view */
	ok = st->screen == S15_SCR_SYSTEM && st->pending == 2u ? tok(&got, "psoc:48 01") &&
	     F.volcal == 1u && F.n_removed == 0u && M.screen == S15_SCR_RESULT :
	     st->screen == S15_SCR_SYSTEM ? tok(&got, "factory_reset") :
	     /* S-15.094: the write, its result shown */
	     st->screen == S15_SCR_FACTORY ? tok(&got, "os_write") && F.os_write == 1u &&
	     M.screen == S15_SCR_FACTORY && M.osw == S15_OSW_VIEW_DONE :
	     st->screen == S15_SCR_PACKS ? tok(&got, want) :
	     st->screen == S15_SCR_FORMAT ? tok(&got, "format") :
	     /* S-15.204: the write, its result's view; S-15.205: the removal */
	     st->screen == S15_SCR_OS_FILE ? (st->pending == 2u ?
	     tok(&got, "os_write") && M.screen == S15_SCR_FACTORY &&
	     M.osw == S15_OSW_VIEW_DONE && strcmp(F.osf_path, "") == 0 :
	     tok(&got, "os_remove") && M.screen == S15_SCR_OS_DONE) :
	     /* S-15.140: on, and Settings drawn with it on */
	     tok(&got, "option_on") && M.option_on && M.screen == S15_SCR_SETTINGS &&
	     on_screen("item-on:2 Protected writes\tOn");
	rule(R_HOLD, ok && M.armed == S15_ARM_NONE, st->name, hk, true, &got);
	clear_records();
	n_app = 0;
	before = M.screen;
	os_armed_before = S15_ARM_NONE;
	tick(S15_HOLD_MS);
	ev(hk, false);
	observe(&got, st, hk, before, false, false, false, false, false);
	rule(R_HOLD, got.n == 0u && M.screen == before, st->name, hk, false, &got);
}

/* The order a line was logged in, or MAXLINES when it was not. */
static unsigned app_at(const char *s)
{
	for (unsigned i = 0; i < n_app; i++)
		if (strcmp(app[i], s) == 0)
			return i;
	return MAXLINES;
}

/*
 * S-15.191, S-12.062: on a mount restored from a checkpoint, the scan
 * before the session's first write, under its line, when a write screen
 * opens: before the disk or the MTP drive is offered, before a factory
 * reset's or a pack's removal, at a host's begin. Once only; never for a
 * format or a settings change; never on a scanned mount.
 */
static void test_files_scan(void)
{
	struct s15_buf b;

	/* Install firmware: the scan, then the screen as always, then the disk */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	press(0x06);
	CHECK(F.files_scans == 1u && F.files_line && F.files_at < F.disk_at &&
	      appended(s15_checking_files), "S-15.191 Install firmware: the scan first");
	CHECK(M.screen == S15_SCR_UPGRADE, "S-15.191 then the upgrade screen");
	expect_screen("upgrade_disk");
	press(0x15);
	press(0x06);
	CHECK(F.files_scans == 1u, "S-12.062 once per session");

	/* on a scanned mount nothing is checked, and the screen is the same */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_NO_CKPT; start();
	press(0x06);
	CHECK(F.files_scans == 0u && !appended(s15_checking_files),
	      "S-12.062 a scanned mount: no scan");
	expect_screen("upgrade_disk");
	reset_fake(); default_boot(); start();
	press(0x06);
	CHECK(F.files_scans == 0u, "S-12.062 no mount reported: no scan");

	/* a boot into the upgrade screen, the MIDI form too */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; BOOT.reason = 40;
	start();
	CHECK(F.files_scans == 1u && F.files_line && M.screen == S15_SCR_UPGRADE,
	      "S-15.191 the MIDI form opens after the scan");
	expect_screen("upgrade_midi");

	/* MTP: the scan before the drive's USB set */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	press(0x08);
	clear_records();
	press(0x07);
	CHECK(F.files_scans == 1u && F.files_line && F.usb_at_files == 0u &&
	      (usb_called(S15_USB_MTP) || usb_called(S15_USB_MTP_VENDOR)),
	      "S-15.191 MTP: the scan before the drive");
	expect_screen("factory_mtp");

	/* the factory reset: the scan, then the removals */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	press(0x12);
	hold(0x14);
	CHECK(F.files_scans == 1u && F.files_line && F.removed_at_files == 0u &&
	      F.n_removed == 3u && app_at(s15_checking_files) < app_at("Removing..."),
	      "S-15.191 factory reset: the scan before the removals");

	/* a pack's removal */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED;
	F.dlc = true; F.npacks = 1;
	F.pack_names[0] = "bass_pack"; F.manifests[0] = "{\"name\": \"Bass\"}";
	start();
	press(0x12);
	press(0x08);
	hold(0x06);
	CHECK(F.files_scans == 1u && F.files_line && F.removed_at_files == 0u &&
	      removed("/yaffs2/content/dlc/bass_pack"), "S-15.191 a pack's removal");

	/* a host's begin: the scan while the host waits for its reply */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	s15_up_transfer_begin(&M, 1000u);
	CHECK(F.files_scans == 1u && F.files_line && M.screen == S15_SCR_UPGRADE,
	      "S-15.191 a host's begin");
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	s15_check_files(&M);
	s15_check_files(&M);
	CHECK(F.files_scans == 1u, "S-15.191 a host's own write: once");

	/* no scan for a format (it erases), a settings change, or the OS write */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	press(0x12);
	press(0x12);
	hold(0x06);
	CHECK(F.format == 1u && F.files_scans == 0u, "S-12.062 a format: no scan");
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	press(0x07);
	press(0x08);
	press(0x08);
	CHECK(F.saves == 1u && F.files_scans == 0u, "S-12.062 a setting saved: no scan");
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; start();
	press(0x08);
	hold(0x12);
	CHECK(F.os_write == 1u && F.files_scans == 0u, "S-12.062 the OS write: no scan");

	/* a slave that stopped answering: no scan is asked of it */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED; F.lost = true;
	start();
	press(0x06);
	CHECK(F.files_scans == 0u, "S-15.191 the slave lost: no scan");

	/* S-15.192: Device Info 2's Files row */
	reset_fake(); default_boot(); BOOT.files_way = S15_FILES_RESTORED;
	BOOT.files_objects = 1007u;
	start();
	press(0x09);
	press(0x06);
	expect_screen("info2_files");
	s15_files_text(&b, S15_FILES_CKPT_STALE, 9u);
	CHECK(strcmp(b.s, "Scanned (checkpoint stale)") == 0, "S-15.192 stale");
	s15_files_text(&b, S15_FILES_NO_CKPT, 9u);
	CHECK(strcmp(b.s, "Scanned (no checkpoint)") == 0, "S-15.192 none");
	s15_files_text(&b, S15_FILES_CKPT_UNREADABLE, 9u);
	CHECK(strcmp(b.s, "Scanned (checkpoint unreadable)") == 0, "S-15.192 unreadable");
	s15_files_text(&b, S15_FILES_CKPT_INVALID, 9u);
	CHECK(strcmp(b.s, "Scanned (checkpoint not valid)") == 0, "S-15.192 not valid");
	s15_files_text(&b, S15_FILES_FOR_WRITE, 9u);
	CHECK(strcmp(b.s, "Scanned (before a write)") == 0, "S-15.192 for a write");
	s15_files_text(&b, 99u, 9u);
	CHECK(strcmp(b.s, "Not mounted") == 0, "S-15.192 other");
}

static void test_rules(void)
{
	unsigned osw_rows = 0;

	memset(rule_bad, 0, sizeof rule_bad);
	memset(rule_seen, 0, sizeof rule_seen);
	for (size_t s = 0; s < sizeof rstates / sizeof rstates[0]; s++) {
		const struct rstate *st = &rstates[s];

		if (st->screen == SCR_PROMPT) {
			rules_prompt();
			continue;
		}
		if (held_key(st) != NO_KEY)
			rules_hold(st);
		for (unsigned key = 0; key < 72u; key++) {
			for (int edge = 0; edge < 2; edge++) {
				bool down = edge == 0;
				unsigned d = digit_of(key);
				enum s15_screen before, next;
				bool ab, pb, fb, ob, kb, armed_st;
				struct toks got;
				const char *n = st->name;
				const unsigned hk = held_key(st);

				setup_state(st);
				before = M.screen;
				ab = M.armed == S15_ARM_RESET;
				pb = M.armed == S15_ARM_OPTION;
				fb = M.armed == S15_ARM_FORMAT;
				kb = M.armed == S15_ARM_PACK;
				armed_st = M.armed != S15_ARM_NONE;
				ob = M.osw != S15_OSW_VIEW_NONE;
				os_armed_before = os_armed();
				ev(key, down);
				observe(&got, st, key, before, ab, pb, fb, ob, kb);
				next = M.screen;

				rule(R_SCREEN, next != S15_SCR_NONE && next != S15_SCR_APPROVE &&
				     (next <= S15_SCR_OS_DONE || next == S15_SCR_KEY ||
				      next == S15_SCR_KEY_DONE || next == S15_SCR_BATTERY ||
				      next == S15_SCR_POWER),
				     n, key, down, &got);
				/* any other key down, or the held key's release,
				 * cancels; its repeated down and precomp do nothing */
				if (armed_st && ((down && key != hk && key != 0x17u) ||
						 (!down && key == hk)))
					rule(R_CANCEL_ONLY, next == before &&
					     M.armed == S15_ARM_NONE && got.n == 1u &&
					     (tok(&got, "disarm") || tok(&got, "pack_cancel") ||
					      tok(&got, "format_cancel") ||
					      tok(&got, "option_cancel") ||
					      tok(&got, "os_cancel")), n, key, down, &got);
				else if (armed_st && down)
					rule(R_CANCEL_ONLY, next == before && got.n == 0u &&
					     M.armed != S15_ARM_NONE, n, key, down, &got);
				if (before == S15_SCR_RESULT && down)
					rule(R_RESULT_BACK, d == 8u ? next == S15_SCR_SYSTEM &&
					     only(&got, "open") : next == S15_SCR_RESULT &&
					     got.n == 0u, n, key, down, &got);
				if (before == S15_SCR_PACKS && down && !armed_st) {
					bool arms = d >= 1u && d <= 2u &&
						    !(key >= 0x0au && key <= 0x0du);
					char want[24];

					snprintf(want, sizeof want, "pending:%u", d);
					rule(R_PACK_KEYS, arms ? only(&got, want) :
					     !tok_has(&got, "pending") && !tok_has(&got, "remove"),
					     n, key, down, &got);
				}
				if (!down && !(armed_st && key == hk))
					rule(R_UP_NONE, got.n == 0u && next == before,
					     n, key, down, &got);

				if (before == S15_SCR_MAIN) {
					if (down && (key == 0x00u || d == 4u))
						rule(R_MAIN_INFO, next == S15_SCR_INFO &&
						     only(&got, "open"), n, key, down, &got);
					if (down && key == 0x12u)
						rule(R_MAIN_SYSTEM, next == S15_SCR_SYSTEM &&
						     only(&got, "open"), n, key, down, &got);
					if (down && key == 0x15u)
						rule(R_MAIN_SYSTEM, next == S15_SCR_MAIN &&
						     got.n == 0u, n, key, down, &got);
					rule(R_MAIN_SAFE, !tok_has(&got, "factory_reset") &&
					     !tok(&got, "arm") && !tok_has(&got, "format") &&
					     !tok_has(&got, "remove") && !tok_has(&got, "option") &&
					     !tok_has(&got, "dev_mode") && !tok_has(&got, "color") &&
					     !tok_has(&got, "mtp_") && !tok_has(&got, "start_menu"),
					     n, key, down, &got);
					/* S-15.203: digit 6 opens the OS files */
					if (down && d == 6u)
						rule(R_OS_FILES, next == S15_SCR_OS_FILES &&
						     only(&got, "open"), n, key, down, &got);
					/* S-15.031: digit 7 continues to the OS */
					if (down && d == 7u)
						rule(R_CONTINUE, next == S15_SCR_STARTING &&
						     tok(&got, "continue") && !tok_has(&got, "usb"),
						     n, key, down, &got);
					if (down && d == 3u)
						rule(R_DEV_MODE, next == (st->devmode ?
						     S15_SCR_FACTORY : S15_SCR_MAIN),
						     n, key, down, &got);
				}

				if (down && key == 0x15u && !armed_st) {
					bool ok = true;

					switch (before) {
					case S15_SCR_PACKS:
					case S15_SCR_FORMAT:
					case S15_SCR_RESULT:
						ok = next == S15_SCR_SYSTEM;
						break;
					case S15_SCR_INFO:
					case S15_SCR_SYSTEM:
					case S15_SCR_SETTINGS:
						ok = next == S15_SCR_MAIN;
						break;
					case S15_SCR_INFO2:
					case S15_SCR_BATTERY:   /* S-15.208 */
						ok = next == S15_SCR_INFO;
						break;
					case S15_SCR_OS_FILES:	/* S-15.203 */
						ok = next == S15_SCR_MAIN && only(&got, "open");
						break;
					case S15_SCR_OS_FILE:	/* S-15.204, S-15.205 */
					case S15_SCR_OS_DONE:
						ok = next == S15_SCR_OS_FILES && only(&got, "open");
						break;
					case S15_SCR_DISPLAY:
					case S15_SCR_POWER:     /* S-15.209 */
						ok = next == S15_SCR_SETTINGS &&
						     only(&got, "open");
						break;
					case S15_SCR_KEY:       /* S-15.206: no offer in this walk */
						ok = next == S15_SCR_FACTORY;
						break;
					case S15_SCR_KEY_DONE:
						ok = next == S15_SCR_KEY;
						break;
					case S15_SCR_LOGO:      /* no logo item in this walk */
					case S15_SCR_LOGO_VIEW:
					case S15_SCR_LOGO_DONE:
						ok = next == S15_SCR_DISPLAY;
						break;
					case S15_SCR_OPTION:    /* nothing changed */
						ok = next == S15_SCR_SETTINGS &&
						     only(&got, "open") && F.option == -1 &&
						     on_screen("item:2 Protected writes\tOff");
						break;
					case S15_SCR_FACTORY:
						if (st->mtp != MTP_OFF)
							ok = next == S15_SCR_FACTORY &&
							     only(&got, "usb:serial");
						else if (st->osw_done || st->osw_written)
							ok = next == S15_SCR_FACTORY &&
							     only(&got, "redraw");
						else
							ok = next == S15_SCR_MAIN;
						break;
					case S15_SCR_MAIN:      /* R_MAIN_SYSTEM */
					case S15_SCR_UPGRADE:   /* R_UPGRADE_EXIT */
					case S15_SCR_STARTING:
					case S15_SCR_NONE:
					case S15_SCR_APPROVE:
					case S15_SCR_WARN:      /* a host's, not in this walk */
					case S15_SCR_BRIDGE:
					default:
						break;
					}
					rule(R_BACK, ok, n, key, down, &got);
				}

				if (before == S15_SCR_INFO && down)
					rule(R_INFO_ONLY_8, next == (key == 0x15u ?
					     S15_SCR_MAIN : d == 1u ? S15_SCR_INFO2 :
					     d == 2u ? S15_SCR_BATTERY :
					     S15_SCR_INFO) && (next == before ? got.n == 0u :
					     only(&got, "open")), n, key, down, &got);
				if (before == S15_SCR_BATTERY && down)
					rule(R_BATTERY_ONLY_8, next == (key == 0x15u ?
					     S15_SCR_INFO : S15_SCR_BATTERY) &&
					     (next == before ? got.n == 0u : only(&got, "open")),
					     n, key, down, &got);
				if (before == S15_SCR_INFO2 && down)
					rule(R_INFO2_ONLY_8, next == (key == 0x15u ?
					     S15_SCR_INFO : S15_SCR_INFO2) &&
					     (next == before ? got.n == 0u : only(&got, "open")),
					     n, key, down, &got);

				/* The kept settings: each only by its own digit on
				 * Settings, turned the other way */
				if (before == S15_SCR_SETTINGS && down && d == 1u && !armed_st)
					rule(R_DEV_MODE, tok(&got, st->devmode ?
					     "dev_mode_off" : "dev_mode_on"), n, key, down, &got);
				if (tok_has(&got, "dev_mode_"))
					rule(R_DEV_MODE, before == S15_SCR_SETTINGS && down &&
					     d == 1u, n, key, down, &got);
				if (before == S15_SCR_SETTINGS && down && d == 5u && !armed_st)
					rule(R_MTP_TARGET, tok(&got, st->macos ?
					     "mtp_windows" : "mtp_macos"), n, key, down, &got);
				if (tok_has(&got, "mtp_"))
					rule(R_MTP_TARGET, before == S15_SCR_SETTINGS && down &&
					     d == 5u, n, key, down, &got);
				/* S-15.061, S-15.094: the item's own key, no knob
				 * click, begins the hold; no key runs either */
				rule(R_HOLD, !tok(&got, "psoc:48 01") && !tok(&got, "os_write"),
				     n, key, down, &got);
				if (down && !armed_st &&
				    ((before == S15_SCR_SYSTEM && d == 2u) ||
				     (before == S15_SCR_FACTORY && d == 5u &&
				      st->mtp == MTP_OFF && !st->osw_done && !st->osw_written))) {
					const bool knob = key >= 0x0au && key <= 0x0du;

					rule(R_HOLD, next == before && (knob ? got.n == 0u :
					     only(&got, d == 2u ? "volcal_arm" : "osw_arm")),
					     n, key, down, &got);
				}
				if (before == S15_SCR_FACTORY && st->mtp == MTP_OFF && !armed_st &&
				    !st->osw_done && !st->osw_written && down) {
					if (d == 2u)
						rule(R_MTP_TARGET, only(&got, st->macos ?
						     "usb:MTP vendor" : "usb:MTP"), n, key, down, &got);
					if (d == 3u)
						rule(R_OS_ONCE, next == S15_SCR_FACTORY &&
						     only(&got, "once_check"), n, key, down, &got);
				}
				/* Settings' 3 opens Display, whose 3 alone sets the
				 * scheme */
				if (before == S15_SCR_SETTINGS && down && d == 3u && !armed_st)
					rule(R_COLOR, next == S15_SCR_DISPLAY && only(&got, "open"),
					     n, key, down, &got);
				if (before == S15_SCR_DISPLAY && down && d == 3u)
					rule(R_COLOR, next == S15_SCR_DISPLAY &&
					     only(&got, st->color ? "color_off" : "color_on"),
					     n, key, down, &got);
				if (before == S15_SCR_DISPLAY && down && d != 3u && d != 8u)
					rule(R_COLOR, next == S15_SCR_DISPLAY && got.n == 0u,
					     n, key, down, &got);
				if (tok_has(&got, "color_"))
					rule(R_COLOR, before == S15_SCR_DISPLAY && down &&
					     d == 3u, n, key, down, &got);
				/* S-15.209: Settings' 4, but not the white knob, opens
				 * Power; its 1 and 2 alone set the power settings, saved
				 * and given to the PSoC; nothing else sets them */
				if (before == S15_SCR_SETTINGS && down && d == 4u && !armed_st)
					rule(R_POWER, key == 0x0du ? next == S15_SCR_SETTINGS &&
					     got.n == 0u : next == S15_SCR_POWER &&
					     only(&got, "open") && on_screen("back:8 Back to Settings"),
					     n, key, down, &got);
				if (before == S15_SCR_POWER && down && d == 1u) {
					char want[24];

					snprintf(want, sizeof want, "psoc:a0 %02x %02x",
						 BOOT.settings.power_confirm ? 0u : 1u,
						 (unsigned)BOOT.settings.auto_off);
					rule(R_POWER, next == S15_SCR_POWER && got.n == 2u &&
					     tok(&got, BOOT.settings.power_confirm ? "confirm_off" :
						 "confirm_on") && tok(&got, want),
					     n, key, down, &got);
				}
				if (before == S15_SCR_POWER && down && d == 2u)
					rule(R_POWER, next == S15_SCR_POWER && got.n == 2u &&
					     tok(&got, BOOT.settings.auto_off == 60u ? "auto_off:0" :
						 "auto_off:15") &&
					     tok(&got, BOOT.settings.auto_off == 60u ?
						 "psoc:a0 01 00" : "psoc:a0 00 0f"),
					     n, key, down, &got);
				if (before == S15_SCR_POWER && down && d != 1u && d != 2u && d != 8u)
					rule(R_POWER, next == S15_SCR_POWER && got.n == 0u,
					     n, key, down, &got);
				if (tok_has(&got, "confirm_") || tok_has(&got, "auto_off:") ||
				    tok_has(&got, "psoc:a0"))
					rule(R_POWER, before == S15_SCR_POWER && down &&
					     (d == 1u || d == 2u), n, key, down, &got);
				if (before == S15_SCR_SETTINGS && down && d == 6u && !armed_st)
					rule(R_START_MENU, next == S15_SCR_SETTINGS &&
					     only(&got, "start_menu_on"), n, key, down, &got);
				if (tok_has(&got, "start_menu"))
					rule(R_START_MENU, before == S15_SCR_SETTINGS && down &&
					     d == 6u, n, key, down, &got);
				if (tok(&got, "once_check") || tok(&got, "once"))
					rule(R_OS_ONCE, down && ((d == 3u &&
					     before == S15_SCR_FACTORY && st->mtp == MTP_OFF &&
					     !armed_st && !st->osw_done && !st->osw_written) ||
					     (d == 1u && before == S15_SCR_OS_FILE && !armed_st)),
					     n, key, down, &got);

				/* S-15.203 - S-15.205: the list's digits open their
				 * files and 8 goes back; on a file, 1 starts it once,
				 * 2 and 3 alone begin their holds; only a hold's time
				 * installs or removes */
				if (before == S15_SCR_OS_FILES && down) {
					const unsigned files = strstr(n, "files=0") ? 0u : 2u;

					rule(R_OS_FILES, d == 8u ? next == S15_SCR_MAIN :
					     d >= 1u && d <= files ? next == S15_SCR_OS_FILE &&
					     only(&got, "open") : next == before && got.n == 0u,
					     n, key, down, &got);
				}
				if (before == S15_SCR_OS_FILE && down && !armed_st) {
					const bool arms = (d == 2u || d == 3u) &&
							  !(key >= 0x0au && key <= 0x0du);
					char want[16];

					snprintf(want, sizeof want, "os_arm:%u", d);
					rule(R_OS_FILES, d == 8u ? next == S15_SCR_OS_FILES :
					     d == 1u ? next == S15_SCR_OS_FILE &&
					     only(&got, "once_check") :
					     arms ? next == S15_SCR_OS_FILE && only(&got, want) :
					     next == before && got.n == 0u, n, key, down, &got);
				}
				if (before == S15_SCR_OS_DONE && down)
					rule(R_OS_FILES, d == 8u ? next == S15_SCR_OS_FILES :
					     next == before && got.n == 0u, n, key, down, &got);
				rule(R_OS_FILES, !tok(&got, "os_remove"),
				     n, key, down, &got);
				if (tok(&got, "continue"))
					rule(R_CONTINUE, down && ((d == 6u &&
					     before == S15_SCR_FACTORY && st->osw_written) ||
					     (d == 6u && before == S15_SCR_UPGRADE && !st->midi &&
					      strstr(st->name, "canceled=1") != NULL) ||
					     (d == 7u && before == S15_SCR_MAIN)),
					     n, key, down, &got);

				if (down && key == 0x0du) {
					rule(R_WHITE_KNOB, !tok(&got, "factory_reset") &&
					     !tok(&got, "option_on") && !tok_has(&got, "remove") &&
					     !tok(&got, "format"), n, key, down, &got);
					if (!armed_st && (before == S15_SCR_SYSTEM ||
							  before == S15_SCR_SETTINGS ||
							  before == S15_SCR_DISPLAY ||
							  before == S15_SCR_POWER ||
							  before == S15_SCR_OPTION ||
							  before == S15_SCR_PACKS ||
							  before == S15_SCR_FORMAT))
						rule(R_WHITE_KNOB, got.n == 0u,
						     n, key, down, &got);
				}

				/* only a hold's time runs the reset, never a key */
				rule(R_RESET_CONFIRMED, !tok(&got, "factory_reset"),
				     n, key, down, &got);
				if (tok(&got, "arm"))
					rule(R_RESET_CONFIRMED, before == S15_SCR_SYSTEM &&
					     key == 0x14u, n, key, down, &got);

				if ((next == S15_SCR_FORMAT || next == S15_SCR_PACKS) &&
				    tok(&got, "open"))
					rule(R_FROM_SYSTEM, before == S15_SCR_SYSTEM,
					     n, key, down, &got);

				if (before == S15_SCR_UPGRADE) {
					bool can = !st->midi && st->idle &&
						   down && key == 0x15u;
					/* S-15.190: 6 after a canceled selection */
					bool cont = !st->midi && down && key == 0x13u &&
						    strstr(st->name, "canceled=1") != NULL;

					rule(R_UPGRADE_EXIT, next == (can ? S15_SCR_MAIN :
					     cont ? S15_SCR_STARTING : S15_SCR_UPGRADE),
					     n, key, down, &got);
					/* digit 6 continues to the OS after a cancel */
					if (key == 0x18u || (key == 0x13u &&
					    (strstr(st->name, "canceled=1") == NULL || st->midi)))
						rule(R_UPGRADE_GATE, next == S15_SCR_UPGRADE &&
						     got.n == 0u, n, key, down, &got);
				}

				/* S-15.140: no key event turns the option on; Settings'
				 * digit 2 turns it off at once, or opens its screen
				 * with no hold; there a new down of digit 2, not a
				 * knob click, starts the hold, and 8 goes back */
				rule(R_OPTION_KEYS, !tok(&got, "option_on"),
				     n, key, down, &got);
				if (tok(&got, "option_prompt"))
					rule(R_OPTION_KEYS, st->opt == OPT_OFF && down &&
					     before == S15_SCR_SETTINGS && d == 2u,
					     n, key, down, &got);
				if (tok(&got, "option_arm"))
					rule(R_OPTION_KEYS, before == S15_SCR_OPTION && down &&
					     d == 2u && !(key >= 0x0au && key <= 0x0du),
					     n, key, down, &got);
				if (before == S15_SCR_SETTINGS && down && d == 2u)
					rule(R_OPTION_KEYS, st->opt == OPT_ON ?
					     only(&got, "option_off") && next == S15_SCR_SETTINGS &&
					     !M.option_on &&
					     on_screen("item:2 Protected writes\tOff") :
					     got.n == 2u && tok(&got, "open") &&
					     tok(&got, "option_prompt") && next == S15_SCR_OPTION &&
					     M.armed == S15_ARM_NONE && on_screen(OPTION_IDLE),
					     n, key, down, &got);
				if (before == S15_SCR_OPTION && down && !armed_st) {
					const bool opener = st->pending == 1u && key == 0x07u;
					const bool arms = d == 2u && !opener &&
							  !(key >= 0x0au && key <= 0x0du);

					rule(R_OPTION_KEYS, arms ? only(&got, "option_arm") &&
					     next == S15_SCR_OPTION && M.armed == S15_ARM_OPTION :
					     d == 8u ? next == S15_SCR_SETTINGS :
					     got.n == 0u && next == S15_SCR_OPTION &&
					     M.armed == S15_ARM_NONE, n, key, down, &got);
				}
				if (before == S15_SCR_OPTION && armed_st && down && d == 8u)
					rule(R_OPTION_KEYS, next == S15_SCR_OPTION &&
					     only(&got, "option_cancel"), n, key, down, &got);

				if (before == S15_SCR_FORMAT && down) {
					if (!st->fpend)
						rule(R_FORMAT_KEYS, !tok(&got, "format") &&
						     tok(&got, "format_confirm") ==
						     (key == 0x06u || key == 0x0eu),
						     n, key, down, &got);
					else
						rule(R_FORMAT_KEYS, !tok(&got, "format"),
						     n, key, down, &got);
					if (key == 0x0au)
						rule(R_FORMAT_KEYS, next != S15_SCR_UPGRADE,
						     n, key, down, &got);
				}

				if (before == S15_SCR_FACTORY && st->mtp != MTP_OFF && down)
					rule(R_MTP_BUSY, next == S15_SCR_FACTORY &&
					     (d == 8u ? only(&got, "usb:serial") : got.n == 0u),
					     n, key, down, &got);

				if ((st->osw_done || st->osw_written) && down) {
					const bool cont = d == 6u && st->osw_written;
					bool ok;

					if (d == 8u)
						ok = only(&got, "redraw");
					else if (cont)	/* S-15.190 */
						ok = tok(&got, "continue") && F.cont_view &&
						     !tok(&got, "shutdown");
					else
						ok = got.n == 0u;
					rule(R_OSW_RESULT, ok && next == (cont ? S15_SCR_STARTING :
									  S15_SCR_FACTORY),
					     n, key, down, &got);
					osw_rows++;
				}

				if (before == S15_SCR_PACKS && next == S15_SCR_SYSTEM)
					rule(R_PACKS_BACK, only(&got, "redraw") && d == 8u,
					     n, key, down, &got);
			}
		}
	}
	CHECK(osw_rows == 2u * 72u, "rule osw_result: %u key downs", osw_rows);
	for (unsigned r = 0; r < R_N; r++)
		CHECK(rule_seen[r] != 0u, "rule %s: checked at least once",
		      rule_names[r]);
	for (unsigned r = 0; r < R_N; r++)
		if (rule_bad[r] != 0u)
			printf("rule %s: %u failures\n", rule_names[r], rule_bad[r]);
}


/* ---- S-15.203 - S-15.205: the OS files of /yaffs2/os --------------------- */

static void os_files_two(void)
{
	F.osf_n = 2;
	F.osf_names[0] = "op-xy-1.2.0.ldr";
	F.osf_names[1] = "op-xy-1.1.4.ldr";
	F.osf_sizes[0] = 5452595u;
	F.osf_sizes[1] = 831488u;
}

/*
 * S-15.203: the list, in byte order, with sizes; empty, unreadable and too
 * long. S-15.204: a file's screen, its holds, Install as the OS write from
 * the file and back to the list, Boot once that starts and that can't.
 * S-15.205: the removal's result. S-04.072: each names its list place.
 */
static void test_os_save(void)
{
	static const struct s15_os_saved saved = { .ok = true, .name = "os-1.2.1.ldr" };

	reset_fake(); default_boot(); start();
	press(0x12);
	expect_screen("system");
	F.os_saved = saved;
	press(0x09);
	CHECK(F.os_saves == 1u && M.screen == S15_SCR_RESULT && !M.busy, "S-15.231 saved");
	expect_title("os_save");
	expect_screen("os_saved");
	CHECK(F.n_removed == 0u && F.os_write == 0u, "S-15.231 nothing else written");
	s15_os_save_progress(&M, 1, 2);
	expect_screen("os_saved");		/* no progress once it has ended */
	press(0x09);
	CHECK(F.os_saves == 1u && M.screen == S15_SCR_RESULT, "S-15.231 the result: 8 alone");
	press(0x15);
	expect_screen("system");
	F.os_saved.there = true;
	press(0x09);
	expect_screen("os_saved_there");
	press(0x15);
	F.os_saved = (struct s15_os_saved){ .why = S15_OSW_WHY_DRIVE_FULL,
					    .value = 0x4B5000u, .limit = 0x3FFFFFu };
	press(0x09);
	expect_screen("os_save_failed");
	press(0x15);
	/* no drive, no item and no key */
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x12);
	press(0x09);
	CHECK(F.os_saves == 0u && M.screen == S15_SCR_SYSTEM, "S-15.231 a refused drive");
	reset_fake(); default_boot(); F.lost = true; start();
	press(0x12);
	press(0x09);
	CHECK(F.os_saves == 0u && M.screen == S15_SCR_SYSTEM, "S-15.231 the slave lost");
}

static void test_os_files(void)
{
	static const char *const many[] = {
		"g.ldr", "b.LDR", "a.ldr", ".hidden.ldr", "notes.txt", "f.ldr",
		"e.ldr", "d.ldr", "c.ldr", "h.ldr", "an-os-file-with-a-name-that-is-far-too-long.ldr",
	};
	static char too_long[S15_OS_NAME_MAX + 1u];	/* one character past the most */

	memset(too_long, 'a', S15_OS_NAME_MAX);
	memcpy(too_long + S15_OS_NAME_MAX - 4u, ".ldr", 4);

	reset_fake(); default_boot(); os_files_two(); start();
	press(0x13);
	CHECK(F.osf_reads == 1u, "S-15.203 the list read on opening");
	expect_title("os_files");
	expect_screen("os_files");
	press(0x08);			/* digit 3: no file there */
	CHECK(M.screen == S15_SCR_OS_FILES, "S-15.203 a digit past the list");
	press(0x06);
	expect_title("os_file");
	expect_screen("os_file");
	ev(0x06, true);
	CHECK(M.armed == S15_ARM_NONE && M.screen == S15_SCR_OS_FILE && F.once_checks == 1u,
	      "S-15.204 1 is Boot once, no hold");
	ev(0x06, false);
	reset_fake(); default_boot(); os_files_two(); start();
	press(0x13);
	press(0x06);
	expect_screen("os_file");
	ev(0x07, true);
	CHECK(M.armed == S15_ARM_OS_INSTALL, "S-15.204 2 holds Install");
	expect_screen("os_file_armed_install");
	ev(0x07, false);
	CHECK(M.armed == S15_ARM_NONE && F.os_write == 0u, "S-15.204 released: nothing");
	expect_screen("os_file");
	/* Boot once of a file that can't start: the reason under its screen */
	F.once_file.why = S15_OSW_WHY_MISSING;
	press(0x06);
	CHECK(F.once_checks == 1u && F.once == 0u && M.screen == S15_SCR_OS_FILE &&
	      strcmp(F.osf_path, "") == 0, "S-15.204 Boot once refused, the file let go");
	expect_screen("os_file_once_failed");
	/* Install: the OS write from the file, then 8 back to the list */
	hold(0x07);
	CHECK(F.os_write == 1u && M.screen == S15_SCR_FACTORY &&
	      F.osf_named >= 2u && strcmp(F.osf_path, "") == 0,
	      "S-15.204 Install wrote, the file let go after");
	CHECK(appended("Looking for /os/op-xy-1.1.4.ldr..."), "S-15.204 the file named");
	expect_screen("os_install_done");
	press(0x15);
	CHECK(M.screen == S15_SCR_OS_FILES && F.osf_reads == 2u,
	      "S-15.204 8: the list read again");
	press(0x07);
	ev(0x08, true);			/* 3, Remove */
	expect_screen("os_file_armed_remove");
	tick(S15_HOLD_MS - 1u);
	CHECK(F.n_removed == 0u, "S-15.205 not before the hold's time");
	tick(1u);
	CHECK(F.n_removed == 1u && removed("/yaffs2/os/op-xy-1.2.0.ldr") &&
	      M.screen == S15_SCR_OS_DONE, "S-15.205 removed at the hold's time");
	ev(0x08, false);
	expect_screen("os_removed");
	press(0x13);
	CHECK(M.screen == S15_SCR_OS_DONE, "S-15.205 the result: 8 alone");
	press(0x15);
	CHECK(M.screen == S15_SCR_OS_FILES && F.osf_reads == 3u, "S-15.205 8: the list");

	reset_fake(); default_boot(); os_files_two(); start();
	F.fail_remove = "/yaffs2/os/op-xy-1.1.4.ldr";
	press(0x13); press(0x06); hold(0x08);
	expect_screen("os_remove_failed");

	/* Boot once that starts: the place it names, the restarting line */
	reset_fake(); default_boot(); os_files_two(); start();
	F.once_rc = S15_ONCE_STARTED;
	press(0x13); press(0x07); press(0x06);
	CHECK(F.once == 1u && F.once_checks == 1u && M.screen == S15_SCR_STARTING &&
	      strcmp(F.osf_path, "/yaffs2/os/op-xy-1.2.0.ldr") == 0 && F.osf_place == 1u,
	      "S-15.204 Boot once: place 2's file, then the restart");
	expect_screen("os_once_restarting");

	/* /os changed since the list: the place is another file's, or past the
	 * list, or /os can't be read; no start, and the reason under the file */
	for (int k = 0; k < 3; k++) {
		reset_fake(); default_boot(); os_files_two(); start();
		F.once_rc = S15_ONCE_STARTED;
		press(0x13); press(0x07);
		if (k == 0)
			F.osf_names[F.osf_n++] = "a.ldr";
		else if (k == 1)
			F.osf_n = 1;
		else
			F.osf_fails = true;
		press(0x06);
		CHECK(F.once == 0u && F.once_checks == 1u && M.screen == S15_SCR_OS_FILE &&
		      strcmp(F.osf_path, "") == 0, "S-15.204 a changed /os starts nothing (%d)", k);
		expect_screen("os_file_once_moved");
	}
	/* a file added after its place changes nothing */
	reset_fake(); default_boot(); os_files_two(); start();
	F.once_rc = S15_ONCE_STARTED;
	press(0x13); press(0x07);
	F.osf_names[F.osf_n++] = "z.ldr";
	press(0x06);
	CHECK(F.once == 1u, "S-15.204 its place kept: started");

	/* S-15.203: a name too long to be listed is counted, in no place */
	reset_fake(); default_boot(); start();
	F.osf_n = 1;
	F.osf_names[0] = too_long;
	press(0x13);
	expect_screen("os_files_long");
	press(0x15);
	F.osf_n = 2;
	F.osf_names[1] = "b.ldr";
	F.osf_sizes[1] = 1048576u;
	press(0x13);
	CHECK(M.osf.n == 1u && M.osf.more == 1u &&
	      on_screen("dim:/os: the first 1 of 2") && on_screen("item:1 b.ldr\t1.0 MiB"),
	      "S-15.203 one listed of two");

	reset_fake(); default_boot(); start();
	press(0x13);
	expect_screen("os_files_empty");
	press(0x06);
	CHECK(M.screen == S15_SCR_OS_FILES, "S-15.203 an empty list: no file");
	reset_fake(); default_boot(); F.osf_fails = true; start();
	press(0x13);
	expect_screen("os_files_unreadable");
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x13);
	CHECK(F.osf_reads == 0u, "S-15.203 a refused drive is not read");
	expect_screen("os_files_unreadable");
	reset_fake(); default_boot(); start();
	F.osf_n = 11;
	for (unsigned i = 0; i < 11; i++) {
		F.osf_names[i] = many[i];
		F.osf_sizes[i] = 1048576u * (i + 1u);
	}
	press(0x13);
	expect_screen("os_files_many");
	press(0x12);
	CHECK(M.screen == S15_SCR_OS_FILE && strcmp(M.osf_path, "/yaffs2/os/d.ldr") == 0,
	      "S-15.203 digit 5, the fifth in byte order");

	/* the view's hooks: the list read on the main screen, which stays as it
	 * is; a file's screen opened from there goes back there */
	reset_fake(); default_boot(); os_files_two(); start();
	{
		const uint32_t ch = s15_menu_changes(&M);

		CHECK(!s15_menu_os_file(&M, 0), "S-15.204 no file before a read");
		CHECK(s15_menu_os_files_scan(&M) && F.osf_reads == 1u && M.osf_read &&
		      M.osf.n == 2u && M.screen == S15_SCR_MAIN && s15_menu_changes(&M) == ch,
		      "S-15.203 read on the main screen, nothing drawn");
	}
	CHECK(!s15_menu_os_file(&M, 2), "S-15.204 a place past the list");
	CHECK(s15_menu_os_file(&M, 1) && M.screen == S15_SCR_OS_FILE &&
	      strcmp(M.osf_path, "/yaffs2/os/op-xy-1.2.0.ldr") == 0 && F.osf_reads == 1u &&
	      on_screen("back:8 Back to Main Menu"), "S-15.204 the file's screen from the main");
	CHECK(!s15_menu_os_files_scan(&M) && !s15_menu_os_file(&M, 0) && F.osf_reads == 1u,
	      "S-15.203 off the main screen: nothing");
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN && F.osf_reads == 1u, "S-15.204 8: the main screen");
	CHECK(s15_menu_os_file(&M, 0), "again");
	hold(0x07);
	CHECK(F.os_write == 1u && M.screen == S15_SCR_FACTORY &&
	      appended("8 Back to Main Menu"), "S-15.204 Install, back to the main screen");
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.204 8 after the write: the main screen");
	CHECK(s15_menu_os_files_scan(&M) && s15_menu_os_file(&M, 0), "and again");
	ev(0x08, true);
	tick(S15_HOLD_MS);
	ev(0x08, false);
	CHECK(F.n_removed == 1u && M.screen == S15_SCR_OS_DONE &&
	      on_screen("back:8 Back to Main Menu"), "S-15.205 removed, back to the main screen");
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.205 8: the main screen");
	press(0x13);
	press(0x06);
	CHECK(M.screen == S15_SCR_OS_FILE && on_screen("back:8 Back to OS Files"),
	      "S-15.204 from the list: back to the list");
	press(0x15);
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "the list, then the main screen");
	press(0x07);
	CHECK(M.screen == S15_SCR_SETTINGS && !s15_menu_os_files_scan(&M),
	      "S-15.203 Settings: no read");
}

/* S-15.203: the list's own parts. */
static void test_os_list(void)
{
	struct s15_os_files l;
	struct s15_buf b;
	char path[S15_OS_NAME_MAX + 16u];

	CHECK(s15_os_file_name("a.ldr") && s15_os_file_name("A.LdR") &&
	      !s15_os_file_name(".ldr") && !s15_os_file_name(".a.ldr") &&
	      !s15_os_file_name("a.ldr.txt") && !s15_os_file_name("ldr") &&
	      !s15_os_file_name(""), "S-15.203 OS file names");
	s15_os_files_init(&l);
	for (unsigned i = 0; i < 9; i++) {
		const char n[8] = { (char)('i' - i), '.', 'l', 'd', 'r', '\0' };

		s15_os_files_offer(&l, n);
	}
	CHECK(l.n == 7u && l.more == 2u && strcmp(l.name[0], "a.ldr") == 0 &&
	      strcmp(l.name[6], "g.ldr") == 0, "S-15.203 the first seven kept");
	s15_os_files_drop(&l, 0);
	CHECK(l.n == 6u && strcmp(l.name[0], "b.ldr") == 0, "S-15.203 a place dropped");
	CHECK(s15_os_file_path(&l, 5, path, sizeof path) &&
	      strcmp(path, "/yaffs2/os/g.ldr") == 0 && !s15_os_file_path(&l, 6, path, sizeof path) &&
	      !s15_os_file_path(&l, 0, path, 12), "S-15.203 paths");
	/* 127 characters fit, 128 are counted, in no place */
	memset(path, 'z', sizeof path);
	memcpy(path + S15_OS_NAME_MAX - 4u, ".ldr", 5);
	s15_os_files_init(&l);
	s15_os_files_offer(&l, path);
	CHECK(l.n == 0u && l.more == 1u && !s15_os_file_name(path), "S-15.203 128 characters");
	s15_os_files_offer(&l, path + 1);
	CHECK(l.n == 1u && l.more == 1u && strcmp(l.name[0], path + 1) == 0,
	      "S-15.203 127 characters");
	s15_size_text(&b, 0u);
	CHECK(strcmp(b.s, "0.0 KiB") == 0, "size 0");
	s15_size_text(&b, 8388608u);
	CHECK(strcmp(b.s, "8.0 MiB") == 0, "size 8 MiB");
	s15_name_text(&b, "abcdefgh", 6u);
	CHECK(strcmp(b.s, "abc...") == 0, "a name cut");
	s15_name_text(&b, "abcdef", 6u);
	CHECK(strcmp(b.s, "abcdef") == 0, "a name that fits");
}

/* ---- screens ------------------------------------------------------- */

/*
 * S-15.163: each failed start's notice on the main screen, its row on Device
 * Info, and the main screen again after it; the cases of screens.json's
 * `start`. Its lines take the reinstall line's place and fit the screen with
 * developer mode on.
 */
static void test_start_screens(void)
{
	const char *got[S15_ROWS];
	char buf[S15_ROWS][ROWLEN], want[ROWLEN];
	const size_t items = 6u;	/* six items, the blank row over them gone (S-15.203) */

	for (size_t i = 0; i < S15V_N(s15v_starts); i++) {
		const struct s15v_start *c = &s15v_starts[i];
		size_t n;

		reset_fake(); default_boot();
		BOOT.start = c->start;
		BOOT.slave = c->slave;
		F.lost = c->start.lost;
		start();
		n = rows(got, buf);
		/* the notice in place of the blank row above digit 7 */
		CHECK(n == items + 3u && strcmp(got[0], "item:1 Install firmware") == 0 &&
		      strcmp(got[items + 2u], "item:7 Continue to OS") == 0,
		      "S-15.163 %s: two lines under the items", c->name);
		if (n != items + 3u)
			continue;
		CHECK(strcmp(got[items], c->first) == 0,
		      "S-15.163 %s: %s", c->name, got[items]);
		CHECK(strcmp(got[items + 1u], c->main) == 0, "S-15.163 %s main: %s",
		      c->name, got[items + 1u]);
		press(0x09);
		n = rows(got, buf);
		CHECK(n == 9u, "S-15.163 %s: Device Info's nine rows", c->name);
		if (n != 9u)
			continue;
		snprintf(want, sizeof want, "kv:OS start\t%s", c->info);
		CHECK(strcmp(got[5], want) == 0, "S-15.163 %s info: %s", c->name, got[5]);
		CHECK(strlen(c->info) <= S15_START_INFO_MAX, "S-15.163 %s fits", c->name);
		snprintf(want, sizeof want, "kv:DSP2\t%s\tBackplane\t1.0.7", c->dsp2);
		CHECK(strcmp(got[4], want) == 0, "S-15.163 %s DSP2: %s", c->name, got[4]);
		CHECK(strcmp(got[8], "back:8 Back to Main Menu") == 0,
		      "S-15.163 %s: the back line last", c->name);
		press(0x15);
		n = rows(got, buf);
		CHECK(n == items + 3u && strcmp(got[items + 1u], c->main) == 0,
		      "S-15.163 %s: again on main", c->name);
	}
	/* The sample screens of screens.json, whole. */
	reset_fake(); default_boot();
	BOOT.start = s15v_starts[0].start;
	F.lost = true;
	start();
	expect_screen("main_start_lost");
	press(0x09);
	expect_screen("info_start_lost");
	/* A boot that attempted no start shows none; the reinstall line only
	 * with an encrypted image's start. */
	reset_fake(); default_boot(); start();
	CHECK(!appended("The OS could not be started."), "S-15.163 no notice");
	CHECK(!appended(s15_os_reinstall), "S-15.161 no line");
	/* A slave that stops answering after the start: DSP2 says so,
	 * System and the format menu warn, and a reset removes nothing. */
	reset_fake(); default_boot(); start();
	F.lost = true;
	press(0x09);
	expect_screen("info_lost");
	press(0x15);
	press(0x12);
	expect_screen("system_lost");
	CHECK(F.dir_checks == 0u, "no pack check without the slave");
	press(0x12);
	expect_screen("format_lost");
	press(0x15);
	hold(0x14);
	expect_screen("factory_reset_lost");
	CHECK(F.n_removed == 0u, "S-15.052 nothing removed");
}

static void test_screens(void)
{
	/* Variants */
	reset_fake(); default_boot(); start();
	expect_screen("main_plain");
	expect_title("main");
	CHECK(usb_called(S15_USB_MAIN), "S-15.032 the main screen's USB set");
	reset_fake(); default_boot(); F.dlc = true; start();
	expect_screen("main_plain");    /* packs change nothing */
	reset_fake(); default_boot(); BOOT.settings.dev_mode = false; start();
	expect_screen("main_devmode_off");
	reset_fake(); default_boot(); s15_settings_defaults(&BOOT.settings, &wb_device_opxy);
	start();
	expect_screen("main_devmode_off");	/* S-15.172: off by default */
	reset_fake(); default_boot(); BOOT.start.why = S15_START_ENCRYPTED;
	start();
	expect_screen("main_os_reinstall");
	CHECK(appended(s15v_os_reinstall_text), "S-15.161 the line is logged");
	reset_fake(); default_boot(); BOOT.start.why = S15_START_ENCRYPTED;
	BOOT.settings.dev_mode = false; start();
	expect_screen("main_os_reinstall_devmode_off");
	test_start_screens();
	/* S-11.080: an install a reset interrupted, on the main screen each
	 * time it opens and on the upgrade screen. */
	reset_fake(); default_boot(); BOOT.interrupted = true; start();
	expect_screen("main_interrupted");
	press(0x06);
	expect_screen("upgrade_disk_interrupted");
	press(0x15);
	expect_screen("main_interrupted");
	reset_fake(); default_boot(); BOOT.interrupted = true; BOOT.reason = 40;
	start();
	expect_screen("upgrade_midi_interrupted");
	/* Once a run has started the main screen is not opened again in
	 * that boot (S-15.103, S-15.115), so the notice cannot outlive an
	 * install that followed it. */
	reset_fake(); default_boot(); BOOT.interrupted = true; start();
	press(0x06);
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	s15_up_run_end(&M, S15_OUT_DONE, 0);
	press(0x15);
	CHECK(M.screen == S15_SCR_UPGRADE, "S-15.115 no key leaves the outcome");

	/* S-15.170, S-15.140 */
	reset_fake(); default_boot(); start();
	clear_records();
	press(0x07);
	expect_screen("settings");
	expect_title("settings");
	CHECK(F.n_usb == 0u, "S-15.170 no USB set");
	/* S-15.140: digit 2 by a knob click opens the option's screen, no
	 * hold; 8 goes back with nothing changed */
	press(0x0b);
	expect_screen("option_prompt");
	expect_title("option");
	CHECK(M.screen == S15_SCR_OPTION && M.armed == S15_ARM_NONE && F.n_usb == 0u,
	      "S-15.140 the option's screen, no hold, no USB set");
	press(0x0b);           /* a knob click starts no hold (S-15.015) */
	expect_screen("option_prompt");
	CHECK(M.armed == S15_ARM_NONE, "S-15.015 a knob click starts no hold");
	press(0x15);
	expect_screen("settings");
	CHECK(F.option == -1 && !M.option_on, "S-15.140 8: back, nothing changed");
	/* opened by a key held down: that key does nothing until released and
	 * pressed again */
	ev(0x0f, true);
	expect_screen("option_prompt");
	tick(S15_HOLD_MS * 2u);
	CHECK(F.option == -1 && M.armed == S15_ARM_NONE,
	      "S-15.140 the opening key, held on, starts no hold");
	ev(0x0f, true);        /* a repeated down is no new event */
	ev(0x0f, false);
	tick(S15_HOLD_MS);
	CHECK(F.option == -1 && M.armed == S15_ARM_NONE && M.screen == S15_SCR_OPTION,
	      "S-15.140 its release does nothing");
	expect_screen("option_prompt");
	ev(0x0f, true);        /* a new down: the hold */
	expect_screen("option_prompt_held");
	expect_title("option");
	tick(S15_HOLD_MS - 1u);
	CHECK(F.option == -1, "S-15.015 not before 5 s");
	tick(1u);
	CHECK(F.option == 1 && F.n_usb == 0u, "S-15.140 on at 5 s, no USB set");
	CHECK(M.screen == S15_SCR_SETTINGS, "S-15.140 Settings shown with it on");
	expect_screen("settings_option_on");
	expect_title("settings");
	ev(0x0f, false);
	CHECK(F.option == 1 && M.option_on, "S-15.015 the release after it does nothing");
	press(0x06);
	expect_screen("settings_devmode_off_option_on");
	CHECK(F.saves == 1u && !F.saved.dev_mode && F.saved.scheme == UI_SCHEME_MONO,
	      "S-15.172 off, saved with the color as it is");
	/* while on, digit 2 on Settings turns it off at once */
	clear_records();
	press(0x07);
	CHECK(F.option == 0 && !M.option_on && M.screen == S15_SCR_SETTINGS,
	      "S-15.140 off at once");
	expect_screen("settings_devmode_off");
	/* A key that cancels the hold only cancels, and draws the option's
	 * screen again: digit 1 does not also turn developer mode off, and a
	 * first 8 does not also go back. */
	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x07);
	ev(0x07, true);
	clear_records();
	press(0x06);
	CHECK(F.saves == 0u && M.dev_mode && F.option == -1 &&
	      M.armed == S15_ARM_NONE, "S-15.140 a cancelling key only cancels");
	expect_screen("option_prompt");
	tick(S15_HOLD_MS);
	ev(0x07, false);
	CHECK(F.option == -1 && M.screen == S15_SCR_OPTION,
	      "S-15.015 a canceled hold's key runs nothing");
	ev(0x07, true);
	press(0x15);
	CHECK(M.screen == S15_SCR_OPTION && M.armed == S15_ARM_NONE,
	      "S-15.140 8 during the hold only cancels");
	expect_screen("option_prompt");
	ev(0x07, false);
	press(0x15);
	CHECK(M.screen == S15_SCR_SETTINGS && F.option == -1, "S-15.140 a second 8 goes back");
	/* an early release turns nothing on, and so does a later time */
	press(0x07);
	ev(0x07, true);
	tick(S15_HOLD_MS - 1u);
	ev(0x07, false);
	tick(S15_HOLD_MS);
	CHECK(F.option == -1 && !M.option_on && M.armed == S15_ARM_NONE,
	      "S-15.015 released at 4999 ms: off");
	expect_screen("option_prompt");
	/* the white knob turns nothing on */
	ev(0x07, true);
	press(0x0d);
	tick(S15_HOLD_MS);
	CHECK(F.option == -1 && M.armed == S15_ARM_NONE, "S-15.015 the white knob only cancels");
	expect_screen("option_prompt");
	ev(0x07, false);
	reset_fake(); default_boot(); start();
	press(0x07);
	F.store_rc = S15_STORE_FAILED;
	press(0x06);
	expect_screen("settings_dev_not_saved");
	CHECK(!M.dev_mode, "S-15.172 changed for this start all the same");
	/* the settings are not on the drive: a refused volume saves them */
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x07);
	press(0x06);
	expect_screen("settings_devmode_off");
	CHECK(F.saves == 1u && !F.saved.dev_mode, "S-15.172 saved with the volume refused");
	/* S-15.193: a host's key changes it for this start, saves nothing */
	reset_fake(); default_boot(); start();
	press(0x07);
	s15_menu_host_event(&M, 0x06, true);
	s15_menu_host_event(&M, 0x06, false);
	expect_screen("settings_host");
	CHECK(F.saves == 0u && !M.dev_mode && !M.host_event, "S-15.193 host key: not saved");
	press(0x06);
	CHECK(F.saves == 1u && F.saved.dev_mode && M.dev_mode, "S-15.193 the unit's key saves");
	/* nor does the unit's next change of another setting save it */
	reset_fake(); default_boot(); start();
	press(0x07);
	s15_menu_host_event(&M, 0x06, true);
	s15_menu_host_event(&M, 0x06, false);
	M.host_link = false;		/* a host's HL_SET */
	press(0x12);
	CHECK(F.saves == 1u && !F.saved.mtp_macos && F.saved.dev_mode && F.saved.host_link &&
	      !M.dev_mode && !M.host_link, "S-15.193 only the unit's change is saved");
	press(0x06);
	press(0x06);
	CHECK(F.saves == 3u && !F.saved.dev_mode && !F.saved.mtp_macos && F.saved.host_link,
	      "S-15.193 the unit's own change of it is");

	/* S-15.173: Settings' 3 opens Display, whose digit 3 steps the scheme
	 * in enum ui_scheme's order, Amber, Mono, Paper, Night, the twelve
	 * after them and round, each change saved; its digit 4 does nothing */
	reset_fake(); default_boot(); start();
	press(0x07);
	CHECK(M.scheme == UI_SCHEME_MONO, "S-15.173 Mono by default");
	press(0x08);
	CHECK(M.screen == S15_SCR_DISPLAY && F.saves == 0u, "Settings' 3 opens Display");
	expect_screen("display");
	expect_title("display");
	press(0x08);
	expect_screen("display_paper");
	CHECK(M.scheme == UI_SCHEME_PAPER && F.saves == 1u &&
	      F.saved.scheme == UI_SCHEME_PAPER && F.saved.dev_mode, "S-15.173 Paper, saved");
	press(0x08);
	CHECK(M.scheme == UI_SCHEME_NIGHT && F.saves == 2u && F.saved.scheme == UI_SCHEME_NIGHT,
	      "S-15.173 Night");
	for (unsigned s = UI_SCHEME_EMBER; s < UI_SCHEME_COUNT; s++) {
		press(0x08);
		CHECK(M.scheme == s && F.saves == s - 1u && F.saved.scheme == s, "S-15.173 %s",
		      ui_scheme_name((enum ui_scheme)s));
	}
	press(0x08);
	expect_screen("display_amber");
	CHECK(M.scheme == UI_SCHEME_AMBER && F.saves == UI_SCHEME_COUNT - 1u &&
	      F.saved.scheme == UI_SCHEME_AMBER, "S-15.173 Amber after Mint");
	press(0x08);
	expect_screen("display");
	CHECK(M.scheme == UI_SCHEME_MONO && F.saves == UI_SCHEME_COUNT &&
	      F.saved.scheme == UI_SCHEME_MONO, "S-15.173 Mono again");
	press(0x09);
	expect_screen("display");
	CHECK(M.screen == S15_SCR_DISPLAY && F.saves == UI_SCHEME_COUNT, "Display's 4: nothing");
	n_app = 0;	/* the cycle above filled the line record */
	F.store_rc = S15_STORE_FAILED;
	press(0x08);
	CHECK(M.scheme == UI_SCHEME_PAPER && appended(s15_settings_failed),
	      "S-15.172 changed for this start, the line");
	F.store_rc = S15_STORE_UNUSABLE;
	press(0x08);
	CHECK(M.scheme == UI_SCHEME_NIGHT && F.saves == UI_SCHEME_COUNT + 2u &&
	      appended(s15_settings_unusable), "S-15.172 refused: this start only, the line");
	/* host keys for the scheme and the MTP target: this start only */
	F.store_rc = S15_STORE_SAVED;
	s15_menu_host_event(&M, 0x08, true);
	s15_menu_host_event(&M, 0x08, false);
	CHECK(M.scheme == UI_SCHEME_EMBER && F.saves == UI_SCHEME_COUNT + 2u &&
	      appended(s15_settings_host), "S-15.193 scheme");
	press(0x15);
	CHECK(M.screen == S15_SCR_SETTINGS, "Display: 8 back to Settings");
	s15_menu_host_event(&M, 0x12, true);
	s15_menu_host_event(&M, 0x12, false);
	CHECK(!M.mtp_macos && F.saves == UI_SCHEME_COUNT + 2u && appended(s15_settings_host),
	      "S-15.193 MTP");
	reset_fake(); default_boot(); BOOT.settings.scheme = UI_SCHEME_AMBER; start();
	press(0x07);
	press(0x08);
	expect_screen("display_amber");
	/* S-15.218: the view's picker (s15_menu_set_scheme()): on Display
	 * alone, saved as the key saves, the one in force nothing */
	CHECK(s15_menu_set_scheme(&M, UI_SCHEME_MINT) && M.scheme == UI_SCHEME_MINT &&
	      F.saves == 1u && F.saved.scheme == UI_SCHEME_MINT &&
	      on_screen("item:3 Color scheme\tMint"), "set: Mint");
	CHECK(s15_menu_set_scheme(&M, UI_SCHEME_MINT) && F.saves == 1u, "the same: no save");
	CHECK(!s15_menu_set_scheme(&M, UI_SCHEME_COUNT) && M.scheme == UI_SCHEME_MINT,
	      "out of range");
	/* the key cycles on from the last, back to the first */
	press(0x08);
	CHECK(M.scheme == UI_SCHEME_AMBER && F.saves == 2u, "3 after Mint: Amber");
	press(0x15);
	CHECK(!s15_menu_set_scheme(&M, UI_SCHEME_NIGHT) && M.scheme == UI_SCHEME_AMBER &&
	      F.saves == 2u, "Display alone");
	/* S-15.220: Display's 7 steps the text size in size order, Small,
	 * Normal, Large and round, saved as the others are; a host's key for
	 * this start only. No record: Large. */
	press(0x08);
	CHECK(M.text_size == UI_SIZE_LARGE && on_screen("item:7 Text size\tLarge"), "Large");
	press(0x14);
	CHECK(M.text_size == UI_SIZE_SMALL && F.saves == 3u && F.saved.text_size == UI_SIZE_SMALL &&
	      on_screen("item:7 Text size\tSmall"), "7: Small after Large, saved");
	press(0x14);
	CHECK(M.text_size == UI_SIZE_NORMAL && F.saves == 4u && F.saved.text_size == UI_SIZE_NORMAL &&
	      on_screen("item:7 Text size\tNormal"), "7: Normal, saved");
	press(0x14);
	CHECK(M.text_size == UI_SIZE_LARGE && F.saves == 5u && F.saved.text_size == UI_SIZE_LARGE &&
	      on_screen("item:7 Text size\tLarge"), "7: Large again, saved");
	CHECK(M.armed == S15_ARM_NONE, "no hold");
	s15_menu_host_event(&M, 0x14, true);
	s15_menu_host_event(&M, 0x14, false);
	CHECK(M.text_size == UI_SIZE_SMALL && F.saves == 5u && appended(s15_settings_host),
	      "S-15.193 text size");
	reset_fake(); default_boot(); BOOT.settings.text_size = UI_SIZE_NORMAL; start();
	CHECK(M.text_size == UI_SIZE_NORMAL, "the size this start read");
	reset_fake(); default_boot(); BOOT.settings.text_size = 3u; start();
	CHECK(M.text_size == UI_SIZE_NORMAL, "out of range: Normal");
	/* S-15.221: Display's 5 toggles the row spacing, Normal and Compact,
	 * saved as the others are; a host's key for this start only. No
	 * record: Compact. */
	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x08);
	CHECK(M.compact && on_screen("item:5 Row spacing\tCompact"), "row spacing Compact");
	press(0x12);
	CHECK(!M.compact && F.saves == 1u && !F.saved.compact &&
	      on_screen("item:5 Row spacing\tNormal"), "5: Normal, saved");
	press(0x12);
	CHECK(M.compact && F.saves == 2u && F.saved.compact &&
	      on_screen("item:5 Row spacing\tCompact"), "5: Compact again, saved");
	CHECK(M.armed == S15_ARM_NONE, "no hold");
	s15_menu_host_event(&M, 0x12, true);
	s15_menu_host_event(&M, 0x12, false);
	CHECK(!M.compact && F.saves == 2u && appended(s15_settings_host), "S-15.193 row spacing");
	reset_fake(); default_boot(); BOOT.settings.compact = false; start();
	CHECK(!M.compact, "the row spacing this start read");
	/* S-15.223: Display's 1 steps the navigation style, round after the
	 * last, saved as the others are; a host's key for this start only; the
	 * view's picker as the scheme's. */
	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x08);
	{
		static const char *const names[UI_NAV_COUNT] = {
			"item:1 Navigation\tTabs", "item:1 Navigation\tButtons",
			"item:1 Navigation\tPages", "item:1 Navigation\tOne knob",
			"item:1 Navigation\tUnfold"
		};

		CHECK(M.nav == UI_NAV_TABS && on_screen(names[0]), "Tabs");
		for (unsigned k = 1; k <= UI_NAV_COUNT; k++) {
			press(0x06);
			CHECK(M.nav == k % UI_NAV_COUNT && F.saves == k && F.saved.nav == M.nav &&
			      on_screen(names[k % UI_NAV_COUNT]) && M.screen == S15_SCR_DISPLAY,
			      "1: style %u, saved, still on Display", k % UI_NAV_COUNT);
		}
	}
	CHECK(M.armed == S15_ARM_NONE, "no hold");
	s15_menu_host_event(&M, 0x06, true);
	s15_menu_host_event(&M, 0x06, false);
	CHECK(M.nav == UI_NAV_BUTTONS && F.saves == UI_NAV_COUNT && appended(s15_settings_host),
	      "S-15.193 navigation");
	reset_fake(); default_boot(); BOOT.settings.nav = UI_NAV_UNFOLD; start();
	CHECK(M.nav == UI_NAV_UNFOLD, "the style this start read");
	CHECK(!s15_menu_opt_set(&M, S15_OPT_NAV, UI_NAV_TABS) && F.saves == 0u, "Display alone");
	press(0x07);
	press(0x08);
	CHECK(s15_menu_opt_set(&M, S15_OPT_NAV, UI_NAV_UNFOLD) && F.saves == 0u, "the same: no save");
	CHECK(s15_menu_opt_set(&M, S15_OPT_NAV, UI_NAV_PAGES) && M.nav == UI_NAV_PAGES &&
	      F.saves == 1u && F.saved.nav == UI_NAV_PAGES, "set: Pages");
	CHECK(!s15_menu_opt_set(&M, S15_OPT_NAV, UI_NAV_COUNT) && M.nav == UI_NAV_PAGES, "out of range");
	reset_fake(); default_boot(); BOOT.settings.nav = 9u; start();
	CHECK(M.nav == UI_NAV_TABS, "out of range: Tabs");
	/* the choices the view shows: each setting's in its key's order */
	CHECK(s15_menu_opt_count(S15_OPT_NAV) == UI_NAV_COUNT &&
	      s15_menu_opt_count(S15_OPT_SCHEME) == UI_SCHEME_COUNT &&
	      s15_menu_opt_count(S15_OPT_SPACING) == 2u && s15_menu_opt_count(S15_OPT_SIZE) == 3u &&
	      s15_menu_opt_count(S15_OPT_AUTO_OFF) == 4u && s15_menu_opt_count(S15_OPT_MTP) == 2u &&
	      s15_menu_opt_count(S15_OPT_COUNT) == 0u, "choices");
	CHECK(strcmp(s15_menu_opt_name(S15_OPT_AUTO_OFF, 1u), "15 min") == 0 &&
	      strcmp(s15_menu_opt_name(S15_OPT_NAV, UI_NAV_COUNT), "") == 0, "names");

	/* S-15.060, S-15.050 */
	reset_fake(); default_boot(); start();
	press(0x12);
	expect_screen("system");
	expect_title("system");
	ev(0x14, true);
	expect_screen("system_armed");
	tick(2000);            /* 2 of 5 s: the bar and the seconds left */
	expect_tail("hold_2s_tail");
	ev(0x14, false);
	expect_screen("system");
	reset_fake(); default_boot(); F.dlc = true; start();
	press(0x12);
	expect_screen("system_packs");
	ev(0x14, true);
	expect_screen("system_packs_armed");
	ev(0x14, false);

	/* S-15.042 */
	reset_fake(); default_boot(); F.dlc = true; F.npacks = 2;
	F.pack_names[0] = "bass_pack"; F.manifests[0] = "{\"name\": \"Bass\"}";
	F.pack_names[1] = "drums_v2";
	start();
	press(0x12);
	press(0x08);
	expect_screen("packs_two");
	expect_title("packs");
	press(0x0b);   /* a knob click starts no hold */
	expect_screen("packs_two");
	ev(0x0f, true);   /* digit 2 by a sound key */
	expect_screen("packs_two_pending_2");
	ev(0x0f, false);
	expect_screen("packs_two");
	reset_fake(); default_boot(); F.dlc = true; F.npacks = 7;
	for (unsigned i = 0; i < 7u; i++) {
		static const char *const names[] = { "P1", "P2", "P3", "P4",
						     "P5", "P6", "P7" };

		F.pack_names[i] = names[i];
	}
	start();
	press(0x12);
	press(0x10);   /* digit 3 by a sound key */
	expect_screen("packs_seven");
	ev(0x06, true);
	expect_screen("packs_seven_armed_1");
	ev(0x06, false);

	/* S-15.071 */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x12);
	expect_screen("format");
	expect_title("format");
	ev(0x0e, true);
	expect_screen("format_armed");
	ev(0x0e, false);
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x12);
	press(0x12);
	expect_screen("format_refused");
	ev(0x06, true);
	expect_screen("format_refused_pending");
	ev(0x06, false);
	reset_fake(); default_boot(); BOOT.version = "1.0.0"; start();
	press(0x00);
	expect_screen("info");
	expect_title("info");
	press(0x08);                /* S-15.081: 8 goes back, 1 and 2 open pages */
	press(0x0d);
	press(0x12);
	CHECK(M.screen == S15_SCR_INFO, "S-15.081 other keys stay");
	press(0x15);
	expect_screen("main_plain");
	press(0x15);                /* S-15.031: no item, nothing to go back to */
	CHECK(M.screen == S15_SCR_MAIN, "S-15.031 8 does nothing on main");
	reset_fake(); default_boot(); BOOT.version = "1.0.0"; start();
	press(0x09);   /* S-15.031: digit 4 as the help key */
	expect_screen("info");
	reset_fake(); default_boot(); BOOT.version = "1.0.0"; start();
	press(0x0d);   /* the white knob is digit 4 too */
	expect_screen("info");
	reset_fake(); default_boot(); BOOT.provisioned = false;
	BOOT.version = "1.0.0"; BOOT.sw_version = "0.0.0"; start();
	press(0x00);
	expect_screen("info_unprovisioned");
	reset_fake(); default_boot(); BOOT.version = "1.0.0";
	BOOT.slave = S15_SLAVE_ABSENT; start();
	press(0x00);
	expect_screen("info_slave_absent");
	test_info2();
	test_battery();
	test_files_scan();
	reset_fake(); default_boot(); start();     /* No dev mode */
	press(0x08);
	expect_screen("factory");
	expect_title("factory");
	press(0x07);
	expect_screen("factory_mtp");
	expect_title("factory_mtp");

	/* S-15.100 - S-15.102 */
	reset_fake(); default_boot(); start();
	press(0x06);
	expect_screen("upgrade_disk");
	expect_title("upgrade");
	CHECK(F.disk_shows_screen && !F.disk_shows_usb,
	      "S-15.100 the screen before the set, USB only once it is up");
	{
		struct s15_frame fr;

		s15_menu_frame(&M, &fr);
		CHECK((fr.status & S15_STATUS_USB) != 0u,
		      "S-15.100 USB once the set is up");
	}
	s15_up_acquired(&M);
	expect_screen("upgrade_disk");
	reset_fake(); default_boot(); BOOT.reason = 40; start();
	expect_screen("upgrade_midi");
	CHECK(usb_called(S15_USB_MAIN) && !usb_called(S15_USB_DISK),
	      "S-15.102 the main screen's set, no disk");

	/* S-15.052 */
	reset_fake(); default_boot(); start();
	press(0x12);
	hold(0x14);
	expect_screen("factory_reset_run");
	expect_title("freset");
	CHECK(removed("/yaffs2/user") && removed("/yaffs2/logs") &&
	      removed("/yaffs2/content/dlc") && F.erase_fat == 1u &&
	      M.screen == S15_SCR_RESULT, "S-15.052 removed and erased");
}

/* The status bar's words and their colors, as screens.json lists them. */
static void test_status(void)
{
	for (size_t i = 0; i < S15V_N(s15v_status); i++) {
		const struct s15v_status *v = &s15v_status[i];
		struct s15_frame f;
		char lit[40] = "";

		reset_fake(); default_boot();
		BOOT.running_known = v->running >= 0;
		BOOT.running_slot = v->running >= 0 ? (unsigned)v->running : 0u;
		if (v->usb)
			BOOT.reason = 30;     /* the RAM disk is offered */
		start();
		s15_menu_frame(&M, &f);
		strcat(lit, f.slot != S15_SLOT_UNKNOWN ? "dim:" : "unlit:");
		strcat(lit, f.slot == S15_SLOT_UNKNOWN ? "SLOT" :
			    f.slot ? "SLOT2" : "SLOT1");
		strcat(lit, (f.status & S15_STATUS_USB) ? " amber:USB" :
							    " unlit:USB");
		CHECK(strcmp(lit, v->words) == 0, "status %zu: '%s', want '%s'",
		      i, lit, v->words);
		CHECK(f.version != NULL && strcmp(f.version, BOOT.version) == 0,
		      "the version");
	}
}

/* S-15.180: the prompt's lines under the title Boot, logged (S-15.004);
 * what its keys choose, against boot_prompt_keys.json; and the control,
 * which ignores what was down when the screen opened, fails some case. */
static void test_boot_prompt(void)
{
	static const char *const names[] = { NULL, "start", "held" };
	struct s15_prompt_values v;
	unsigned control_wrong = 0;

	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env, &LOG);
	v.running = 0;
	v.selector = 0;
	v.verified = 0x01;
	v.sp_kept = true;
	v.entry_sp = 0x080000E8u;
	v.debug = false;
	s15_prompt_show(&M, &v);
	expect_screen("boot_prompt");
	expect_title("boot_prompt");
	CHECK(M.screen == S15_SCR_NONE, "S-15.013 no menu screen before held mode");
	CHECK(appended("Running  Slot 1  Selector  Slot 1") &&
	      appended("1 Start the OS") && appended("Debug key  Not held"),
	      "S-15.004 the prompt's lines are logged, tabs as two spaces");
	CHECK(F.n_usb == 0u, "S-15.180 no USB set");
	press(0x06);
	CHECK(M.screen == S15_SCR_NONE && F.n_usb == 0u,
	      "S-15.013 the menus act on no key before the first screen");
	v.running = -1;
	v.selector = 1;
	v.verified = 0xFF;
	v.sp_kept = false;
	v.debug = true;
	s15_prompt_show(&M, &v);
	expect_screen("boot_prompt_unknown");
	expect_title("boot_prompt");

	for (size_t i = 0; i < S15V_N(s15v_prompt_keys); i++) {
		const struct s15v_prompt_keys *c = &s15v_prompt_keys[i];
		struct s15_prompt p, control;
		uint8_t known[9] = { 0 };
		const char *got, *ctl;

		for (size_t k = 0; k < c->n_down; k++)
			known[c->down_at_open[k] >> 3] |= (uint8_t)(1u << (c->down_at_open[k] & 7u));
		s15_prompt_open(&p, &wb_device_opxy, known);
		s15_prompt_open(&control, &wb_device_opxy, NULL);
		for (size_t k = 0; k < c->n; k++) {
			s15_prompt_key(&p, c->events[k][0], c->events[k][1] != 0u);
			s15_prompt_key(&control, c->events[k][0],
				       c->events[k][1] != 0u);
		}
		got = names[s15_prompt_choice(&p)];
		ctl = names[s15_prompt_choice(&control)];
		CHECK((got == NULL && c->expect == NULL) ||
		      (got != NULL && c->expect != NULL && strcmp(got, c->expect) == 0),
		      "S-15.180 keys %s: chose %s, want %s", c->name,
		      got ? got : "nothing", c->expect ? c->expect : "nothing");
		if (c->n_down != 0u && (ctl == NULL) != (c->expect == NULL))
			control_wrong++;
		else if (c->n_down != 0u && ctl != NULL && strcmp(ctl, c->expect) != 0)
			control_wrong++;
	}
	CHECK(control_wrong != 0u, "S-15.180 the control fails a case");

	/* The known state's bits, every one of them, are down when shown. */
	{
		struct s15_prompt p;
		static const uint8_t known[9] = { 0xC0, 0, 0, 0, 0, 0, 0, 0, 0 };

		s15_prompt_open(&p, &wb_device_opxy, known);		/* 0x06 and 0x07 down */
		s15_prompt_key(&p, 0x06, true);
		s15_prompt_key(&p, 0x07, true);
		CHECK(s15_prompt_choice(&p) == S15_PROMPT_WAIT, "S-15.180 both stale");
		s15_prompt_key(&p, 0x07, false);
		s15_prompt_key(&p, 0x07, true);
		CHECK(s15_prompt_choice(&p) == S15_PROMPT_HELD, "S-15.180 up and down");
		s15_prompt_key(&p, 0x06, false);
		s15_prompt_key(&p, 0x06, true);
		CHECK(s15_prompt_choice(&p) == S15_PROMPT_HELD, "S-15.180 the first digit wins");
		s15_prompt_open(&p, &wb_device_opxy, NULL);
		s15_prompt_key(&p, 72, true);		/* S-15.014: no such key */
		CHECK(s15_prompt_choice(&p) == S15_PROMPT_WAIT, "S-15.014 no fault");
	}
}

/* ---- behavior ------------------------------------------------------- */

static void test_keys(void)
{
	/* S-15.013: keys down across the start act only after up and down. */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env, &LOG);
	ev(0x12, true);
	ev(0x0d, true);
	ev(0x06, true);
	s15_menu_start(&M);
	ev(0x0d, true);     /* a repeated down: nothing */
	CHECK(M.screen == S15_SCR_MAIN && F.n_removed == 0u,
	      "S-15.013 no system menu, no upgrade screen");
	ev(0x06, false);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.013 the up does nothing");
	ev(0x06, true);
	CHECK(M.screen == S15_SCR_UPGRADE, "S-15.013 up then down acts");

	/* S-15.013: a key the events never told of, down as S-07 knows it
	 * (held from power-on): a down of it is no press; once seen released,
	 * its press acts. */
	reset_fake(); default_boot();
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env, &LOG);
	{
		uint8_t known[(S15_NKEYS + 7u) / 8u] = { 0 };

		known[0x0d >> 3] = (uint8_t)(1u << (0x0d & 7u));
		s15_menu_keys_down(&M, known);
	}
	s15_menu_start(&M);
	ev(0x0d, true);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.013 a known held key is no press");
	ev(0x0d, false);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.013 its release does nothing");
	ev(0x0d, true);
	CHECK(M.screen == S15_SCR_INFO, "S-15.013 released, then pressed: it acts");

	/* S-15.012, S-15.031: shift held changes nothing on the main
	 * screen: 8 does nothing, 7 continues to the OS as without it. */
	reset_fake(); default_boot(); start();
	ev(0x37, true);
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.031 shift + 8: nothing");
	press(0x14);
	CHECK(M.screen == S15_SCR_STARTING && F.cont == 1u && F.n_removed == 0u,
	      "S-15.031 shift + 7: continues, nothing removed");
	ev(0x37, false);
	reset_fake(); default_boot(); start();

	/* S-15.014, S-16.012: keys out of range do nothing. */
	press(200);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.014 unknown key");

	/* Digit 3 needs the setting. */
	reset_fake(); default_boot();
	BOOT.settings.dev_mode = false; start();
	press(0x08);
	CHECK(M.screen == S15_SCR_MAIN, "off: 3 does nothing");
	press(0x07);
	press(0x06);
	CHECK(F.saves == 1u && F.saved.dev_mode && M.dev_mode,
	      "S-15.172 on, saved");
	press(0x15);
	expect_screen("main_plain");
	press(0x08);
	CHECK(M.screen == S15_SCR_FACTORY, "on: 3 opens it");

	/* S-15.015, S-15.050: 7 held; another key's up keeps the hold, its
	 * own early release cancels it, any other key down only cancels. */
	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);
	ev(0x06, false);
	CHECK(M.armed == S15_ARM_RESET, "S-15.015 another key's up keeps the hold");
	expect_screen("system_armed");
	tick(S15_HOLD_MS - 1u);
	ev(0x14, false);
	CHECK(M.armed == S15_ARM_NONE && F.n_removed == 0u,
	      "S-15.015 released at 4999 ms: canceled");
	expect_screen("system");
	tick(S15_HOLD_MS);
	CHECK(F.n_removed == 0u, "S-15.015 nothing runs later");
	ev(0x14, true);
	press(0x0b);   /* digit 2: the calibration reset, were it not held */
	CHECK(M.armed == S15_ARM_NONE && F.volcal == 0u && F.n_removed == 0u &&
	      M.screen == S15_SCR_SYSTEM, "S-15.015 a cancelling key only cancels");
	expect_screen("system");
	tick(S15_HOLD_MS);
	ev(0x14, false);
	CHECK(F.n_removed == 0u, "S-15.015 a canceled hold's key runs nothing");
	ev(0x14, true);
	ev(0x37, true);   /* shift is another key too */
	CHECK(M.armed == S15_ARM_NONE, "S-15.015 shift cancels");
	ev(0x37, false);
	ev(0x14, false);
	/* the white knob confirms nothing: unheld it does nothing, held it
	 * only cancels */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x0d);
	CHECK(M.screen == S15_SCR_SYSTEM && F.n_removed == 0u,
	      "S-15.051 the white knob does nothing");
	ev(0x14, true);
	press(0x0d);
	tick(S15_HOLD_MS);
	CHECK(M.armed == S15_ARM_NONE && F.n_removed == 0u,
	      "S-15.015 the white knob only cancels");
	ev(0x14, false);
	/* precomp (S-07.032) is not acted on: the hold goes on, and at 5 s
	 * the reset runs once; the time and the release do nothing more */
	ev(0x14, true);
	ev(0x17, true);
	ev(0x17, false);
	tick(S15_HOLD_MS - 1u);
	CHECK(F.n_removed == 0u && M.armed == S15_ARM_RESET, "S-15.015 precomp: held on");
	tick(1u);
	CHECK(F.n_removed == 3u && M.screen == S15_SCR_RESULT, "S-15.015 at 5 s the reset");
	tick(S15_HOLD_MS);
	ev(0x14, false);
	ev(0x14, true);
	tick(S15_HOLD_MS);
	CHECK(F.n_removed == 3u && F.erase_fat == 1u && M.screen == S15_SCR_RESULT,
	      "S-15.015 once: no repeat, the release and the next down do nothing");
}

static void test_packs(void)
{
	char last[ROWLEN];
	size_t n;
	const char *s;

	/* S-15.043: removal, the last pack, then the system menu's keys. */
	reset_fake(); default_boot(); F.dlc = true; F.npacks = 1;
	F.pack_names[0] = "bass_pack"; F.manifests[0] = "{\"name\": \"Bass\"}";
	start();
	press(0x12);
	press(0x08);
	hold(0x06);
	expect_tail("pack_removed_last");
	CHECK(removed("/yaffs2/content/dlc/bass_pack") &&
	      removed("/yaffs2/content/dlc") && M.screen == S15_SCR_RESULT,
	      "S-15.043 the pack and content/dlc removed");
	clear_records();
	press(0x07);   /* digit 2: no calibration reset here */
	press(0x14);
	CHECK(M.screen == S15_SCR_RESULT && F.volcal == 0u,
	      "S-15.043 the result's keys: only 8");
	press(0x15);
	CHECK(M.screen == S15_SCR_SYSTEM && !M.packs_item,
	      "S-15.043 then 8 opens the system menu");

	/* A failure is one line naming the pack, the list again, no fault. */
	reset_fake(); default_boot(); F.dlc = true; F.npacks = 2;
	F.pack_names[0] = "a"; F.pack_names[1] = "b";
	F.fail_remove = "/yaffs2/content/dlc/a";
	start();
	press(0x12);
	press(0x08);
	hold(0x06);
	s = s15_console_row(&M.con, M.con.count - 1u, &n);
	snprintf(last, sizeof last, "%.*s", (int)n, s);
	CHECK(M.screen == S15_SCR_PACKS && strstr(last, "a") != NULL &&
	      strstr(last, "remove") != NULL && strncmp(s, "Could not", 9) == 0 &&
	      s15_console_row_style(&M.con, M.con.count - 1u) == S15_ST_ERROR,
	      "S-15.043 failure line: '%s'", last);

	/* A pack directory whose name is the longest allowed is removed. */
	{
		static char longname[S15_NAME_MAX + 1u];
		char want[300];

		memset(longname, 'p', S15_NAME_MAX);
		reset_fake(); default_boot(); F.dlc = true; F.npacks = 2;
		F.pack_names[0] = longname; F.pack_names[1] = "b";
		start();
		press(0x12);
		press(0x08);
		hold(0x06);
		snprintf(want, sizeof want, "/yaffs2/content/dlc/%s", longname);
		CHECK(removed(want) && F.npacks == 1u,
		      "S-15.043 a %u-character name is removed", S15_NAME_MAX);
	}

	/* No packs: the system menu again without item 3. */
	reset_fake(); default_boot(); F.dlc = true; start();
	press(0x12);
	clear_records();
	press(0x08);
	CHECK(M.screen == S15_SCR_SYSTEM && F.n_usb == 0u && !M.packs_item,
	      "no packs: drawn again without item 3");
	expect_screen("system");

	/* S-15.042: 8 back draws the system menu; nothing pending after. */
	reset_fake(); default_boot(); F.dlc = true; F.npacks = 2;
	F.pack_names[0] = "a"; F.pack_names[1] = "b"; start();
	press(0x12);
	press(0x08);
	ev(0x06, true);
	clear_records();
	press(0x15);   /* cancels */
	ev(0x06, false);
	press(0x15);
	CHECK(M.screen == S15_SCR_SYSTEM && F.dir_checks == 0u,
	      "S-15.042 redraw");
	expect_screen("system_packs");
	press(0x08);
	press(0x0a);
	CHECK(M.armed == S15_ARM_NONE, "S-15.015 a knob click starts no hold");
	ev(0x06, true);
	CHECK(F.n_removed == 0u && M.armed == S15_ARM_PACK && M.pending == 1u,
	      "S-15.042 its digit starts the hold");
	ev(0x06, false);
	CHECK(F.n_removed == 0u && M.armed == S15_ARM_NONE,
	      "S-15.015 its early release only cancels");
	ev(0x07, true);
	press(0x06);
	CHECK(F.n_removed == 0u && M.armed == S15_ARM_NONE &&
	      M.screen == S15_SCR_PACKS, "S-15.042 another pack's digit only cancels");
	tick(S15_HOLD_MS);
	ev(0x07, false);
	CHECK(F.n_removed == 0u, "S-15.015 nothing after the cancel");
	ev(0x07, true);
	press(0x0d);
	tick(S15_HOLD_MS);
	ev(0x07, false);
	CHECK(F.n_removed == 0u, "S-15.015 the white knob only cancels");
	ev(0x07, true);
	tick(S15_HOLD_MS);
	CHECK(F.n_removed == 1u && removed("/yaffs2/content/dlc/b"),
	      "S-15.043 held 5 s: removed");
	tick(S15_HOLD_MS);
	ev(0x07, false);
	CHECK(F.n_removed == 1u, "S-15.015 once");
}

static void test_reset_and_system(void)
{
	/* S-15.052 on a refused volume. */
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x12);
	hold(0x14);
	CHECK(F.n_removed == 0u && appended(s15_reset_unreadable) &&
	      !appended("User data removed. Restart the OP-XY."),
	      "S-15.052 refused volume");
	CHECK(F.erase_fat == 1u, "S-15.052 the OS FAT erase made all the same");

	/* S-15.052: a failed removal goes on, one line instead of the OK. */
	reset_fake(); default_boot(); F.fail_remove = "/yaffs2/logs"; start();
	press(0x12);
	hold(0x14);
	CHECK(F.n_removed == 3u && F.erase_fat == 1u &&
	      appended(s15_reset_incomplete) &&
	      !appended("User data removed. Restart the OP-XY.") &&
	      M.screen == S15_SCR_RESULT, "S-15.052 a removal fails");
	clear_records();
	press(0x07);
	CHECK(M.screen == S15_SCR_RESULT && F.volcal == 0u,
	      "S-15.052 the result: no system menu key acts");

	/* S-15.061 */
	reset_fake(); default_boot(); start();
	press(0x12);
	clear_records();
	press(0x07);
	CHECK(F.volcal == 0u && M.screen == S15_SCR_SYSTEM, "S-15.061 no press resets it");
	s15_menu_host_event(&M, 0x07, true);
	CHECK(M.armed == S15_ARM_NONE, "S-15.061 no host's key either");
	s15_menu_host_event(&M, 0x07, false);
	ev(0x07, true);
	expect_screen("system_volcal_armed");
	tick(S15_HOLD_MS);
	CHECK(F.volcal == 1u && F.n_usb == 0u && M.screen == S15_SCR_RESULT,
	      "S-15.061 0x48 {01} at the hold's time");
	expect_screen("volcal_done");
	expect_title("volcal");
	ev(0x07, false);
	press(0x15);
	CHECK(F.volcal == 1u && M.screen == S15_SCR_SYSTEM, "S-15.061 then 8 goes back");

	/* S-15.062 - S-15.065 */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x06);
	CHECK(M.keytest && F.leds_start == 1u, "S-15.062 key test started");
	press(0x15);
	CHECK(M.keytest && M.screen == S15_SCR_SYSTEM, "S-15.060 no key acts");
	ev(0x37, true);
	CHECK(!M.shift, "S-15.064 shift state not updated in the test");
	ev(0x09, true);
	CHECK(M.keytest, "S-15.065 0x09 does not end it");
	ev(0x09, false);
	ev(0x15, true);
	CHECK(!M.keytest && F.leds_end == 1u && M.screen == S15_SCR_SYSTEM,
	      "S-15.065 shift + 0x15 ends it");
	expect_screen("system");

	/* S-15.012: shift held to end the test reads as it
	 * was when the test began, until its next up and down. */
	ev(0x15, false);
	press(0x15);
	press(0x06);
	CHECK(M.screen == S15_SCR_UPGRADE && F.sysinfo == 0u,
	      "S-15.012 shift as before the test: no system information");
	ev(0x37, false);
	ev(0x37, true);
	CHECK(M.shift, "S-15.012 shift again after it");
}

static void test_format(void)
{
	/* S-15.071 - S-15.073: reached from the system menu, dev mode or
	 * not. */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x12);
	ev(0x0a, true);
	tick(S15_HOLD_MS);
	ev(0x0a, false);
	CHECK(F.format == 0u && M.armed == S15_ARM_NONE,
	      "S-15.071 0x0A held starts no hold");
	ev(0x06, true);
	CHECK(F.format == 0u && M.armed == S15_ARM_FORMAT,
	      "S-15.071 the key starts the hold");
	tick(S15_HOLD_MS - 1u);
	CHECK(F.format == 0u, "S-15.015 not before 5 s");
	tick(1u);
	ev(0x06, false);
	CHECK(F.format == 1u && M.screen == S15_SCR_UPGRADE &&
	      appended("Formatting...") && appended("Done."),
	      "S-15.072 format then the upgrade screen");

	reset_fake(); default_boot(); F.refused = true; start();
	press(0x12);
	press(0x12);
	ev(0x06, true);
	CHECK(F.format == 0u && M.armed == S15_ARM_FORMAT,
	      "S-15.073 its key down erases nothing");
	press(0x15);
	CHECK(M.armed == S15_ARM_NONE && F.format == 0u &&
	      M.screen == S15_SCR_FORMAT, "S-15.073 8 only cancels");
	ev(0x06, false);
	ev(0x06, true);
	press(0x0e);
	CHECK(M.armed == S15_ARM_NONE && F.format == 0u,
	      "S-15.073 the other format key only cancels");
	ev(0x06, false);
	ev(0x06, true);
	press(0x0d);
	tick(S15_HOLD_MS);
	ev(0x06, false);
	CHECK(F.format == 0u && M.armed == S15_ARM_NONE,
	      "S-15.015 the white knob only cancels");
	hold(0x0e);
	CHECK(F.format == 1u, "S-15.073 held 5 s: erased");

	/* S-15.072: a failed format shows its error line, the format menu
	 * stays current, and the remount alone sets the refused state */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x12);
	F.format_fails = true;
	F.refused_after = true;
	hold(0x06);
	CHECK(F.format == 1u && M.screen == S15_SCR_FORMAT &&
	      appended("Format failed") && !appended("Done."),
	      "S-15.072 a failed format stays in the format menu");
	ev(0x06, true);
	CHECK(F.format == 1u && M.armed == S15_ARM_FORMAT,
	      "S-15.072 the next format asks first");
	expect_screen("format_refused_pending");
	tick(S15_HOLD_MS);
	ev(0x06, false);
	CHECK(F.format == 2u, "S-15.073 then held 5 s: erased");

	/* a confirmed format of a refused volume the remount reads: no
	 * longer refused */
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x12);
	press(0x12);
	F.format_fails = true;
	hold(0x06);
	CHECK(F.format == 1u && M.screen == S15_SCR_FORMAT && !M.refused,
	      "S-15.072 the remount reads it: not refused");
	hold(0x06);
	CHECK(F.format == 2u, "S-15.073 held and confirmed as before");

	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x12);
	clear_records();
	press(0x15);
	CHECK(M.screen == S15_SCR_SYSTEM && F.dir_checks == 1u,
	      "S-15.071 8 opens the system menu");
}

/* S-15.202: Developer's 4, the host link's approval with no hold, for this
 * start alone: the unit's key turns it, a host's never; red where it shows;
 * off with Developer mode. Nothing is saved. */
static void test_no_hold(void)
{
	reset_fake(); default_boot(); start();
	CHECK(!M.host_no_hold, "S-15.202 off at a start");
	press(0x08);
	expect_screen("factory");
	press(0x09);
	CHECK(M.host_no_hold && M.screen == S15_SCR_FACTORY, "S-15.202 4 turns it on");
	expect_screen("factory_no_hold");
	/* a host's key does not turn it */
	s15_menu_host_event(&M, 0x09, true);
	s15_menu_host_event(&M, 0x09, false);
	CHECK(M.host_no_hold, "S-15.202 never a host's key");
	/* Settings says so on Host link's row */
	press(0x15);
	press(0x07);
	expect_screen("settings_no_hold");
	CHECK(F.saves == 0u, "S-15.202 nothing saved");
	/* Developer mode off takes it off */
	press(0x06);
	CHECK(!M.dev_mode && !M.host_no_hold, "S-15.202 off with Developer mode");
	press(0x06);
	CHECK(M.dev_mode && !M.host_no_hold, "S-15.202 stays off when it comes back");
	/* 4 again turns it off */
	press(0x15);
	press(0x08);
	press(0x09);
	press(0x09);
	CHECK(!M.host_no_hold, "S-15.202 4 again turns it off");
	expect_screen("factory");
	/* the white knob is digit 4 too, and never confirms or turns this */
	press(0x0d);
	CHECK(!M.host_no_hold && M.screen == S15_SCR_FACTORY, "S-15.202 never the white knob");
}

/* No log line ever holds the key's text. */
static bool logged_key(const char *key)
{
	for (unsigned i = 0; i < n_app; i++)
		if (strstr(app[i], key) != NULL)
			return true;
	return false;
}

/* S-15.206: Developer's 7, the Trusted Key screen: a computer's offer shown
 * only there, with Developer mode on; key 1 held saves it, 8 cancels it,
 * leaving the screen drops it; key 5 held forgets a stored key, its result
 * a view of its own; the unit's own keys alone; the key never logged.
 * S-15.207: Settings' Host link row while a trusted session is live. */
static void test_trusted_key(void)
{
	static const uint8_t k1[] = "bench key one", k2[] = "bench key two";

	reset_fake(); default_boot(); start();
	CHECK(!s15_menu_key_offer(&M, k1, sizeof k1 - 1u), "S-15.206 no offer off the screen");
	press(0x08);
	expect_screen("factory");
	press(0x14);
	CHECK(M.screen == S15_SCR_KEY, "S-15.206 7 opens it");
	expect_title("key");
	expect_screen("key_none");
	/* malformed offers are not shown */
	CHECK(!s15_menu_key_offer(&M, k1, 7u), "S-15.206 too short");
	CHECK(!s15_menu_key_offer(&M, (const uint8_t *)"bench\tkey", 9u), "S-15.206 a byte under 0x20");
	CHECK(!s15_menu_key_offered(&M), "S-15.206 nothing kept");
	/* an offer, canceled with 8 */
	CHECK(s15_menu_key_offer(&M, k1, sizeof k1 - 1u), "S-15.206 offered on its screen");
	CHECK(s15_menu_key_offered(&M), "S-15.206 shown");
	expect_screen("key_offer");
	CHECK(!logged_key("bench key one"), "S-15.206 the key is not logged");
	CHECK(!s15_menu_key_offer(&M, k2, sizeof k2 - 1u), "S-15.206 one offer at a time");
	press(0x15);
	CHECK(!s15_menu_key_offered(&M) && M.offer_len == 0u && M.offer[0] == 0u,
	      "S-15.206 8 cancels and wipes it");
	expect_screen("key_none");
	CHECK(F.key_saves == 0u, "S-15.206 nothing saved");
	/* a host's keys do nothing here */
	CHECK(s15_menu_key_offer(&M, k1, sizeof k1 - 1u), "S-15.206 offered again");
	s15_menu_host_event(&M, 0x06, true);
	tick(S15_HOLD_MS);
	s15_menu_host_event(&M, 0x06, false);
	s15_menu_host_event(&M, 0x15, true);
	s15_menu_host_event(&M, 0x15, false);
	CHECK(s15_menu_key_offered(&M) && F.key_saves == 0u, "S-15.206 never a host's key");
	/* 1 held, released early, cancels */
	ev(0x06, true);
	expect_screen("key_offer_held");
	tick(S15_HOLD_MS / 2u);
	ev(0x06, false);
	CHECK(F.key_saves == 0u && s15_menu_key_offered(&M), "S-15.015 released early");
	expect_screen("key_offer");
	/* 1 held saves it */
	hold(0x06);
	CHECK(F.key_saves == 1u && F.key_n == sizeof k1 - 1u &&
	      memcmp(F.key, k1, sizeof k1 - 1u) == 0, "S-15.206 1 held saves the key");
	CHECK(M.key_set && !s15_menu_key_offered(&M) && M.offer[0] == 0u,
	      "S-15.206 set, the offer wiped");
	expect_screen("key_saved");
	CHECK(appended("Key saved: this computer is trusted.") && !logged_key("bench key one"),
	      "S-15.206 the result logged, the key not");
	/* a second offer says it replaces the key */
	CHECK(s15_menu_key_offer(&M, k2, sizeof k2 - 1u), "S-15.206 offered over a key");
	expect_screen("key_offer_replace");
	/* leaving the screen drops the offer */
	press(0x15);
	press(0x15);
	CHECK(M.screen == S15_SCR_FACTORY, "S-15.206 8 back to Developer");
	expect_screen("factory_key_set");
	press(0x14);
	CHECK(s15_menu_key_offer(&M, k2, sizeof k2 - 1u), "S-15.206 offered");
	s15_menu_os_once(&M);		/* a host's start, another screen drawn */
	CHECK(!s15_menu_key_offered(&M) && M.offer[0] == 0u, "S-15.206 gone with its screen");
	/* locked, then forgotten */
	reset_fake(); default_boot();
	BOOT.settings.key_set = true;
	start();
	F.key_stored = true;
	press(0x08);
	press(0x14);
	expect_screen("key_set");
	s15_menu_host_trust(&M, false, true);
	expect_screen("key_set_locked");
	s15_menu_host_trust(&M, false, false);
	ev(0x12, true);
	expect_screen("key_forget_held");
	tick(S15_HOLD_MS);
	ev(0x12, false);
	CHECK(F.key_saves == 1u && F.key_n == 0u && !M.key_set, "S-15.206 5 held forgets it");
	CHECK(M.screen == S15_SCR_KEY_DONE, "S-15.206 its own view");
	expect_screen("key_forgotten");
	press(0x06);
	CHECK(M.screen == S15_SCR_KEY_DONE, "S-15.206 8 alone acts there");
	press(0x15);
	expect_screen("key_none");
	/* a save that fails */
	F.key_rc = S15_STORE_FAILED;
	F.key_stored = false;
	CHECK(s15_menu_key_offer(&M, k1, sizeof k1 - 1u), "S-15.206 offered");
	hold(0x06);
	CHECK(!M.key_set, "S-15.206 not set when not saved");
	expect_screen("key_save_failed");
	/* Developer mode off: no offer is taken */
	M.dev_mode = false;
	CHECK(!s15_menu_key_offer(&M, k1, sizeof k1 - 1u), "S-15.206 Developer mode off");
	M.dev_mode = true;
	/* S-15.207: Settings while a trusted session is live */
	press(0x15);
	press(0x15);
	press(0x07);
	s15_menu_host_trust(&M, true, false);
	expect_screen("settings_trusted");
	s15_menu_host_trust(&M, false, false);
	CHECK(on_screen("item:7 Host link\tOn"), "S-15.207 gone when the session ends");
}

static void test_factory(void)
{
	/* S-15.093: 8 turns MTP off; 2 does nothing while it is on. */
	reset_fake(); default_boot(); start();
	press(0x08);
	clear_records();
	press(0x07);
	press(0x07);
	CHECK(F.n_usb == 1u && M.mtp == S15_MTP_VENDOR,
	      "S-15.093 2 does nothing while MTP is on");
	press(0x15);
	CHECK(M.screen == S15_SCR_FACTORY && M.mtp == S15_MTP_OFF,
	      "S-15.093 8 back to the developer menu");
	expect_screen("factory");
	CHECK(F.n_usb == 2u && F.usb[0] == S15_USB_MTP_VENDOR &&
	      F.usb[1] == S15_USB_SERIAL, "S-15.174 macOS, the vendor interface");
	press(0x08);
	CHECK(F.n_usb == 2u && M.mtp == S15_MTP_OFF && F.once_checks == 1u,
	      "S-15.194 3 is the file start, no MTP");
	/* S-15.174: Windows, the standard interface, and the item says so */
	reset_fake(); default_boot(); BOOT.settings.mtp_macos = false; start();
	press(0x08);
	expect_screen("factory_windows");
	clear_records();
	press(0x07);
	press(0x15);
	CHECK(F.n_usb == 2u && F.usb[0] == S15_USB_MTP &&
	      F.usb[1] == S15_USB_SERIAL, "S-15.174 Windows, the standard one");
	/* S-15.174: Settings' 5 turns it, and saves */
	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x12);
	expect_screen("settings_mtp_windows");
	CHECK(!M.mtp_macos && F.saves == 1u && !F.saved.mtp_macos,
	      "S-15.174 Windows, saved");
	press(0x12);
	CHECK(M.mtp_macos && F.saves == 2u && F.saved.mtp_macos,
	      "S-15.174 macOS again");
	reset_fake(); default_boot(); start();
	press(0x08);
	/* S-15.092: no factory or calibration reset here; digits 1 and 4
	 * are no items. */
	press(0x06);
	press(0x0d);
	press(0x09);
	CHECK(F.n_removed == 0u && F.volcal == 0u &&
	      M.screen == S15_SCR_FACTORY,
	      "S-15.092 1, 0x0D and 0x09 do nothing");

	/* S-15.094, S-16.123: every result leaves the menu usable; 8 goes
	 * back to the developer menu, whose 6 restarts. */
	for (int r = 0; r < 3; r++) {
		reset_fake(); default_boot();
		BOOT.start.why = S15_START_ENCRYPTED; start();
		F.osw = (enum s15_os_write)r;
		press(0x08);
		press(0x12);
		s15_menu_host_event(&M, 0x12, true);
		CHECK(F.os_write == 0u && M.armed == S15_ARM_NONE,
		      "S-15.094 no press writes, nor a host's key");
		s15_menu_host_event(&M, 0x12, false);
		ev(0x12, true);
		expect_screen("factory_os_write_armed");
		tick(S15_HOLD_MS);
		ev(0x12, false);
		CHECK(appended("Looking for /os.ldr...") && F.os_write == 1u,
		      "S-15.094 reads /os.ldr");
		CHECK(F.osw_in.result == S15_OSW_FAILED && F.osw_in.why == S15_OSW_WHY_NONE &&
		      F.osw_in.emmc == S15_OSW_EMMC_UNTOUCHED && !F.osw_in.select0_failed,
		      "S-15.094 the end comes in as a failure naming nothing");
		CHECK(appended(s15_osw_written) == (r == S15_OSW_OK),
		      "S-15.094 ok line only on success (%d)", r);
		CHECK(appended(s15_os_ldr_unreadable) == (r == S15_OSW_UNREADABLE) &&
		      appended(s15_os_write_failed) == (r == S15_OSW_FAILED),
		      "S-15.094 the error line of the result (%d)", r);
		CHECK(!M.busy && M.screen == S15_SCR_FACTORY && M.osw == S15_OSW_VIEW_DONE,
		      "S-16.123 not busy after the write");
		n_app = 0;
		press(0x15);
		CHECK(M.screen == S15_SCR_FACTORY && M.osw == S15_OSW_VIEW_NONE,
		      "S-15.094 8 goes back to the developer menu");
		expect_screen("factory");
		expect_title("factory");
		press(0x15);
		CHECK(M.screen == S15_SCR_MAIN, "S-15.092 8 opens main");
		/* S-15.161: the line stays until the next reset. */
		CHECK(appended(s15_os_reinstall), "S-15.161 still shown");
		press(0x08);
		press(0x13);
		CHECK(F.reset_w7 == 1u, "S-15.095 digit 6 resets");
		CHECK(F.restart_line, "the restart is on the screen first");
	}
	/* The restart's line under the developer menu. */
	reset_fake(); default_boot(); start();
	press(0x08);
	press(0x13);
	expect_screen("factory_restarting");
	CHECK(F.reset_w7 == 1u && F.restart_line, "S-15.095 Restarting, then the reset");
}

/* S-15.105: the host releases the disk and the delay passes. */
static void scan_by_release(void)
{
	s15_up_released(&M, 100000);
	s15_up_tick(&M, 102000);
}

/* The newest rows of the console are the last of these lines (at most
 * S15_ROWS of them). */
static void expect_last_lines(const char *name, const char *const *lines)
{
	const char *got[S15_ROWS];
	char buf[S15_ROWS][ROWLEN];
	size_t n = rows(got, buf), k = 0, from;

	while (lines[k] != NULL)
		k++;
	from = k > S15_ROWS ? k - S15_ROWS : 0u;
	CHECK(n == k - from, "%s: %zu rows, want %zu", name, n, k - from);
	for (size_t i = 0; i < n && from + i < k; i++)
		CHECK(strcmp(got[i], lines[from + i]) == 0, "%s row %zu: '%s', want '%s'",
		      name, i, got[i], lines[from + i]);
}

/* A vectors line as the log has it (S-15.004): the text after its style,
 * a tab as two spaces. */
static const char *logged(const char *line, char *out)
{
	const char *t = strchr(line, ':');
	size_t n = 0;

	if (t == NULL || strncmp(line, "   ", 3) == 0)
		t = line;
	else
		t++;
	for (; *t != '\0' && n + 2u < ROWLEN; t++) {
		if (*t == '\t') {
			out[n++] = ' ';
			out[n++] = ' ';
		} else {
			out[n++] = *t;
		}
	}
	out[n] = '\0';
	return out;
}

/* S-15.094: the OS write's screen for every case of os_write.json. */
static void test_os_write(void)
{
	char row[ROWLEN], want[ROWLEN];

	for (size_t i = 0; i < S15V_N(s15v_osws); i++) {
		const struct s15v_osw *c = &s15v_osws[i];
		uint32_t before;

		reset_fake(); default_boot(); start();
		F.osw_case = c;
		press(0x08);
		clear_records();
		n_app = 0;
		hold(0x12);
		CHECK(F.os_write == 1u, "%s: one write", c->name);
		expect_last_lines(c->name, c->lines);
		expect_title("factory_oswrite");
		CHECK(!M.busy && M.osw == S15_OSW_VIEW_DONE && M.screen == S15_SCR_FACTORY,
		      "%s: done, not busy", c->name);
		/* S-15.004: the lines appended are logged, the rows by their
		 * labels; what replaces a row is not. */
		for (size_t k = 0; c->lines[k] != NULL; k++) {
			const char *l = c->lines[k];

			if (strncmp(l, "step-", 5) == 0) {
				snprintf(want, sizeof want, "%s", strchr(l, ':') + 1);
				*strchr(want, '\t') = '\0';
				CHECK(appended(want) && !appended(logged(l, row)),
				      "%s: row '%s' logged by its label", c->name, want);
			} else {
				CHECK(appended(logged(l, want)), "%s: '%s' logged", c->name, want);
			}
		}
		/* A progress row, replaced only when p changes. */
		if (F.osw_progress[0] != '\0') {
			CHECK(strcmp(F.osw_progress, "step-run:Write\t50%") == 0 && F.osw_same,
			      "%s: progress row '%s'", c->name, F.osw_progress);
			CHECK(!appended("Write  50%"), "%s: progress not logged", c->name);
		}
		/* S-15.092: digit 8 acts once the back line is shown, and
		 * digit 6 after a success. */
		before = s15_menu_changes(&M);
		for (unsigned key = 0; key < S15_NKEYS; key++)
			if (s15_digit(&wb_device_opxy, key) != 8u && s15_digit(&wb_device_opxy, key) != 6u)
				press(key);
		if (strcmp(c->result, "ok") != 0)
			press(0x13);
		CHECK(F.os_write == 1u && F.reset_w7 == 0u && F.n_usb == 0u && F.volcal == 0u &&
		      M.osw == S15_OSW_VIEW_DONE && s15_menu_changes(&M) == before,
		      "%s: other keys do nothing", c->name);
		press(0x15);
		CHECK(M.screen == S15_SCR_FACTORY && M.osw == S15_OSW_VIEW_NONE,
		      "%s: 8 back to the developer menu", c->name);
		expect_screen("factory");
		expect_title("factory");
		/* S-15.190: digit 6 on the screen of a success continues to
		 * the OS, also when select 0 failed (the restart resets the
		 * slave, S-05.033). */
		if (strcmp(c->result, "ok") == 0) {
			hold(0x12);
			press(0x13);
			CHECK(F.cont == 1u && F.cont_view && F.reset_w7 == 0u &&
			      M.screen == S15_SCR_STARTING, "%s: 6 continues", c->name);
			expect_tail("continue_restarting");
		}
	}
	/* A board with no continue_os: digit 6 there is the restart W7. */
	reset_fake(); default_boot(); F.osw = S15_OSW_OK;
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	press(0x08);
	hold(0x12);
	CHECK(M.osw_written && M.osw == S15_OSW_VIEW_DONE, "bare: the write succeeds");
	press(0x13);
	CHECK(F.reset_w7 == 1u && F.restart_line && F.cont == 0u &&
	      M.screen == S15_SCR_FACTORY, "bare: 6 restarts (S-15.095)");

	/* Reports outside the OS write change nothing. */
	reset_fake(); default_boot(); start();
	{
		uint32_t before = s15_menu_changes(&M);

		s15_osw_step(&M, S15_OSW_STEP_READ);
		s15_osw_progress(&M, 1, 2);
		s15_osw_done(&M, 1, 2);
		CHECK(s15_menu_changes(&M) == before && M.screen == S15_SCR_MAIN,
		      "S-15.094 no report outside the write");
		expect_screen("main_plain");
	}
}

static void test_upgrade(void)
{
	char row[ROWLEN];
	size_t n;
	const char *s;

	/* S-15.100, S-16.161: shift writes the system information before
	 * the disk is offered. */
	reset_fake(); default_boot(); start();
	ev(0x37, true);
	press(0x06);
	CHECK(F.sysinfo == 1u && F.sysinfo_at < F.disk_at,
	      "S-15.100 system information first");

	/* S-15.105: 2 s after the release, not before 5 s. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_released(&M, 1000);
	s15_up_tick(&M, 3500);
	CHECK(F.scan == 0u, "S-15.105 not before 5 s");
	s15_up_tick(&M, 5000);
	CHECK(F.scan == 1u && M.activity == S15_ACT_SCAN,
	      "S-15.105 at 5 s");
	s = s15_console_row(&M.con, 0, &n);
	snprintf(row, sizeof row, "%.*s", (int)n, s);
	CHECK(strcmp(row, s15v_prepare_header + 5) == 0 &&
	      M.con.count == 1u, "preparation lines");
	s15_up_not_found(&M);
	CHECK(strcmp(row_back(row, 2), s15v_not_found) == 0 && back_last(),
	      "not found, then the back line");
	expect_screen("upgrade_not_found");

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_released(&M, 10000);
	s15_up_acquired(&M);
	s15_up_tick(&M, 20000);
	CHECK(F.scan == 0u, "S-15.105 acquired again: no scan");
	s15_up_released(&M, 20000);
	s15_up_tick(&M, 21999);
	CHECK(F.scan == 0u, "S-15.105 not before 2 s");
	s15_up_tick(&M, 22000);
	CHECK(F.scan == 1u, "S-15.105 2 s after the release");

	/* S-15.103: digit 8 goes back from the idle disk form, withdrawing
	 * the disk and dropping a scan due after a release. */
	reset_fake(); default_boot(); start();
	press(0x06);
	s15_up_released(&M, 20000);
	clear_records();
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN && F.n_usb == 1u &&
	      F.usb[0] == S15_USB_MAIN, "S-15.103 8 back, the disk withdrawn");
	expect_screen("main_plain");
	s15_up_tick(&M, 30000);
	CHECK(F.scan == 0u && M.screen == S15_SCR_MAIN,
	      "S-15.103 no scan after going back");
	reset_fake(); default_boot(); BOOT.reason = 40; start();
	press(0x15);
	CHECK(M.screen == S15_SCR_UPGRADE, "S-15.103 the MIDI form stays");

	/* S-15.103: neither the com key nor digit 6 does anything here; only
	 * a release starts a scan. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	press(0x18);
	press(0x13);
	CHECK(F.scan == 0u && M.armed != S15_ARM_OPTION && !M.option_on &&
	      M.screen == S15_SCR_UPGRADE, "S-15.103 com and 6: no effect");
	scan_by_release();
	CHECK(F.scan == 1u, "S-15.105 a release scans");
	press(0x15);
	CHECK(M.screen == S15_SCR_UPGRADE, "S-15.103 no way back during a scan");
	s15_up_refused(&M, "signature");
	CHECK(appended("   Reason: signature") &&
	      strcmp(row_back(row, 2), "dim:   Reason: signature") == 0 &&
	      back_last(), "refusal reason");

	/* S-15.103: idle again after a refusal, and after no package. */
	scan_by_release();
	CHECK(F.scan == 2u, "S-15.103 a release scans again");
	s15_up_not_found(&M);
	scan_by_release();
	CHECK(F.scan == 3u, "S-15.103 idle after no package");

	/* S-15.103: a refusal at checks 16 - 17 ends idleness. */
	s15_up_extract_refused(&M, "content", false);
	press(0x18);
	press(0x13);
	press(0x15);
	CHECK(F.scan == 3u && M.armed != S15_ARM_OPTION && M.screen == S15_SCR_UPGRADE,
	      "S-15.103 not idle after 16 - 17");
	s15_up_released(&M, 30000);
	s15_up_tick(&M, 40000);
	CHECK(F.scan == 3u, "S-15.103 no scan after the zip was read");
	CHECK(!s15_up_disk_offerable(&M), "S-15.115 read from the disk");

	/* S-15.103: back again once a scan has found nothing. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_not_found(&M);
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "S-15.103 8 back after no package");

	/* S-15.104: a host begin from the main screen. */
	reset_fake(); default_boot(); start();
	clear_records();
	s15_up_transfer_begin(&M, 2000);
	CHECK(M.screen == S15_SCR_UPGRADE && F.n_usb == 0u,
	      "S-15.104 no USB set");
	CHECK(strcmp(last_row(row), s15v_prepare_header) == 0,
	      "no Transfer row before the transfer starts: '%s'", row);
	s15_up_transfer_started(&M);
	n_app = 0;
	for (uint32_t c = 1; c <= 45; c++)
		s15_up_transfer_chunk(&M, c, c * 40u, c == 45u);
	CHECK(strcmp(last_row(row), "step-run:Transfer\t90%") == 0,
	      "transfer: '%s'", row);
	CHECK(n_app == 0u, "S-15.004 progress lines not logged");

	/* A run: header, steps, results, outcome. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_phase(&M, S15_PH_DECRYPT);
	n_log_frames = 0;
	s15_up_progress(&M, 0, 3);
	s15_up_progress(&M, 0, 3);
	s15_up_progress(&M, 1, 3);
	CHECK(n_log_frames == 0u, "progress not logged");
	CHECK(strcmp(last_row(row), "step-run:Decrypting\t33%") == 0,
	      "decrypting: '%s'", row);
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, true, false);
	CHECK(appended("Upgrading to 1.3.0") &&
	      appended(s15_stock_line) && M.con.count == 4u,
	      "header");
	s15_up_step_start(&M, S15_STEP_OS);
	s15_up_step_progress(&M, S15_STEP_OS, 5, 10);
	CHECK(strcmp(last_row(row), "step-run:Main DSP\t50%") == 0,
	      "the step's row: '%s'", row);
	s15_up_step_result(&M, S15_STEP_OS, S15_RES_OK, "1.3.0", false, NULL);
	CHECK(strcmp(last_row(row), "step-ok:Main DSP\tInstalled 1.3.0") == 0,
	      "the row replaced: '%s'", row);
	s15_up_step_start(&M, S15_STEP_BOOTLOADER);
	s15_up_step_result(&M, S15_STEP_BOOTLOADER, S15_RES_FAILURE, NULL, true, NULL);
	CHECK(appended("Operation 10 failed") && appended(s15_reset_needed),
	      "refused start");
	s = s15_console_row(&M.con, M.con.count - 3u, &n);
	CHECK(strncmp(s, "Bootloader\tFailed", n) == 0 &&
	      s15_console_row_style(&M.con, M.con.count - 3u) == S15_ST_STEP_FAIL,
	      "the failed step's row");
	/* S-11.069: the note's lines under a Nordic step's failure; none
	 * without one */
	{
		const char *note[S15_NOTE_LINES];
		enum s15_style nst[S15_NOTE_LINES];
		unsigned before;

		CHECK(s15_note_lines(note, nst, S15_NOTE_NO_APP) == 2u, "two lines");
		s15_up_step_start(&M, S15_STEP_BLE);
		s15_up_step_result(&M, S15_STEP_BLE, S15_RES_FAILURE, NULL, false,
				   "chunk 2/3 refused");
		s15_up_step_note(&M, S15_NOTE_NO_APP);
		CHECK(appended("Operation 7 failed") && appended(note[0]) &&
		      appended(note[1]), "no application");
		s = s15_console_row(&M.con, M.con.count - 1u, &n);
		CHECK(strncmp(s, note[1], n) == 0 && n == strlen(note[1]) &&
		      s15_console_row_style(&M.con, M.con.count - 2u) == S15_ST_ERROR,
		      "the note last");
		before = M.con.count;
		s15_up_step_note(&M, S15_NOTE_NONE);
		CHECK(M.con.count == before, "no note");
	}
	s15_up_run_end(&M, S15_OUT_FAILED, 0);
	CHECK(appended("Upgrade failed."), "failed");
	press(0x18);
	press(0x13);
	s15_up_released(&M, 100000);
	s15_up_tick(&M, 200000);
	CHECK(F.scan == 1u && M.screen == S15_SCR_UPGRADE && M.armed != S15_ARM_OPTION,
	      "S-15.115 no further scan, no option, no exit");
	CHECK(!s15_up_disk_offerable(&M), "S-15.115 no disk after a disk run");
	s15_up_transfer_begin(&M, 2000);
	s15_up_transfer_started(&M);
	s15_up_run_end(&M, S15_OUT_FAILED, 0);
	CHECK(!s15_up_disk_offerable(&M), "S-15.115 nor after a later host run");

	/* S-15.103: a begin while the host holds
	 * the disk ends the scans, its package refused at checks 1 - 15. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_acquired(&M);
	s15_up_transfer_begin(&M, 2000);
	s15_up_transfer_started(&M);
	s15_up_released(&M, 6000);              /* the transfer's withdrawal */
	s15_up_refused(&M, "header");
	s15_up_tick(&M, 9000);
	s15_up_released(&M, 12000);             /* the host's next eject */
	s15_up_tick(&M, 20000);
	press(0x18);
	CHECK(F.scan == 0u, "S-15.103 no scan after a begin");
	CHECK(s15_up_disk_offerable(&M), "S-15.115 offered after a refusal");
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN,
	      "S-15.103 back once a refused begin left it idle");

	/* S-15.103: a begin refused for its product word, too; a MIDI begin's
	 * length gets no Transfer row when no transfer starts. */
	reset_fake(); default_boot(); start();
	s15_up_transfer_begin(&M, 2000);
	s15_up_refused(&M, "PRODUCT");
	CHECK(M.con.count == 5u &&
	      strcmp(row_back(row, 2), "dim:   Reason: PRODUCT") == 0 &&
	      back_last(), "refused begin: no Transfer row: '%s'", row);
	press(0x18);
	s15_up_released(&M, 10000);
	s15_up_tick(&M, 20000);
	CHECK(M.screen == S15_SCR_UPGRADE && F.scan == 0u,
	      "S-15.103 no scan after a refused begin");

	/* (S-10c.071, S-10c.088): a begin whose transfer cannot
	 * start: the error line once, no not-found or reason line, no
	 * Transfer row; the screen idle again (S-15.103). */
	reset_fake(); default_boot(); start();
	s15_up_transfer_begin(&M, 2000);
	s15_up_no_transfer(&M);
	CHECK(M.con.count == 4u &&
	      strcmp(row_back(row, 2), s15v_no_transfer) == 0 && back_last(),
	      "no transfer: '%s'", row);
	press(0x18);
	s15_up_released(&M, 10000);
	s15_up_tick(&M, 20000);
	CHECK(M.screen == S15_SCR_UPGRADE && F.scan == 0u,
	      "S-15.103 no scan after a begin that could not start");

	/* After a host-link run the disk is
	 * offered again (S-15.115), but no scan runs (S-15.103). */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_transfer_begin(&M, 2000);
	s15_up_phase(&M, S15_PH_DECRYPT);
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	s15_up_run_end(&M, S15_OUT_FAILED, 0);
	CHECK(s15_up_disk_offerable(&M), "S-15.115 offered after a host run");
	s15_up_released(&M, 30000);
	s15_up_tick(&M, 40000);
	press(0x18);
	CHECK(F.scan == 0u, "S-15.103 no scan after a host run");

	/* A content-only install's other steps show nothing. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_run_start(&M, S15_RUN_CONTENT, NULL, "Bass", false, false);
	n = M.con.count;
	s15_up_step_start(&M, S15_STEP_OS);
	s15_up_step_progress(&M, S15_STEP_OS, 1, 2);
	s15_up_step_result(&M, S15_STEP_OS, S15_RES_NOT_FOUND, NULL, false, NULL);
	CHECK(M.con.count == n, "content-only: no line for os");
	s15_up_run_end(&M, S15_OUT_DONE, 0);
	CHECK(appended("Done!"), "done");
	expect_tail("upgrade_done_tail");

	/* A step that stops the run says why on its row. */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	s15_up_step_start(&M, S15_STEP_BLE_BOOTLOADER);
	s15_up_step_result(&M, S15_STEP_BLE_BOOTLOADER, S15_RES_FAILURE, NULL,
			   false, "no slot answer");
	s = s15_console_row(&M.con, M.con.count - 2u, &n);
	snprintf(row, sizeof row, "%.*s", (int)n, s);
	CHECK(strcmp(row, "BLE bootloader\tFailed: no slot answer") == 0,
	      "the cause on the failed row: '%s'", row);
	CHECK(appended("Operation 8 failed"), "and the operation's line");
}

/*
 * S-15.116: the selection on the upgrade screen, under its title: a row for
 * each step carried, every row at No as it opens; Yes, the rows that cannot
 * be picked, the warning for the bootloader and the hold as they change.
 * Every line is logged when it is drawn; the rows the time changes are
 * replaced and not logged. The menus' keys do nothing while it is shown
 * (its keys are s15_select's).
 */
static struct s15_select_info sel_info;

static void sel_full(void)
{
	static const char *const have[S15_STEP_COUNT] = {
		[S15_STEP_OS] = "1.1.4", [S15_STEP_BOOTLOADER] = "0.9.40",
		[S15_STEP_BLE] = "0.9.2", [S15_STEP_KEYBOARD] = "0.4.1",
	};
	static const char *const pkg[S15_STEP_COUNT] = {
		[S15_STEP_CONTENT] = "Bass Essentials", [S15_STEP_OS] = "1.1.5",
		[S15_STEP_BOOTLOADER] = "0.9.41", [S15_STEP_BLE] = "0.9.3",
		[S15_STEP_BLE_BOOTLOADER] = "2.0.1", [S15_STEP_KEYBOARD] = "0.4.2",
	};

	for (unsigned i = 0; i < S15_STEP_COUNT; i++) {
		sel_info.row[i].kind = S15_ROW_PICK;
		sel_info.row[i].installed = have[i];
		sel_info.row[i].package = pkg[i];
	}
	sel_info.slot = 1;
	sel_info.stock = false;
}

static void sel_press(struct s15_select *sl, unsigned key, uint32_t at)
{
	s15_select_key(sl, key, true, at);
	s15_select_key(sl, key, false, at);
}

static void test_select_screen(void)
{
	static const unsigned keys[] = { 0x15, 0x06, 0x0d, 0x18, 0x13, 0x0a };
	char before[S15_ROWS][ROWLEN], after[S15_ROWS][ROWLEN];
	const char *got[S15_ROWS];
	struct s15_select sl;
	unsigned nlogged, scans;
	size_t n;

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_phase(&M, S15_PH_EXTRACT_FIRMWARE);
	s15_up_progress(&M, 1, 1);
	sel_full();
	s15_select_open(&sl, &wb_device_opxy, 0x3Fu, NULL, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	expect_screen("upgrade_select_open");
	expect_title("upgrade");
	CHECK(appended("1 Install selected  Nothing selected") &&
	      appended("8 Cancel (60 s)"), "S-15.004 its lines logged");
	nlogged = n_app;
	/* the time: the 8 row replaced, not logged */
	s15_up_select_time(&M, &sel_info, &sl, 9000u);
	CHECK(n_app == nlogged, "S-15.004 the time's rows not logged");
	n = rows(got, before);
	CHECK(n == 8u && strcmp(got[7], "back:8 Cancel (52 s)") == 0,
	      "the seconds left: '%s'", got[7]);
	/* the menus' keys add or change nothing, leave nothing */
	clear_records();
	scans = F.scan;
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		press(keys[i]);
	CHECK(rows(got, after) == n, "S-15.116 the menus' keys add no row");
	for (size_t i = 0; i < n; i++)
		CHECK(strcmp(before[i], after[i]) == 0,
		      "S-15.116 the menus' keys change no row: '%s'", after[i]);
	CHECK(M.screen == S15_SCR_UPGRADE && F.scan == scans && F.n_usb == 0u &&
	      M.armed != S15_ARM_OPTION && !M.option_on && !M.restart_ok,
	      "S-15.116 no way back, no scan, no option, no restart");

	/* rows picked, the bootloader among them; rows that cannot be */
	sel_info.row[S15_STEP_BLE].kind = S15_ROW_OFF;
	sel_info.row[S15_STEP_BLE_BOOTLOADER].kind = S15_ROW_OFF;
	sel_info.row[S15_STEP_KEYBOARD].kind = S15_ROW_UP_TO_DATE;
	s15_select_open(&sl, &wb_device_opxy, 0x07u, NULL, 1000u);
	sel_press(&sl, 0x07u, 1000u);
	sel_press(&sl, 0x14u, 1000u);
	s15_up_select(&M, &sel_info, &sl, 9000u);
	expect_screen("upgrade_select_picked");
	CHECK(appended("Replaces Slot 2; recovery stays."), "the warning logged");
	/* the hold: the bar in the warning's row, its fill not logged */
	s15_select_key(&sl, 0x06u, true, 10000u);
	s15_up_select(&M, &sel_info, &sl, 10000u);
	nlogged = n_app;
	s15_up_select_time(&M, &sel_info, &sl, 12000u);
	expect_screen("upgrade_select_held");
	CHECK(n_app == nlogged, "S-15.004 the bar's fill not logged");

	/* the option off; a return to stock; a content pack alone */
	sel_full();
	for (unsigned i = 0; i < S15_STEP_COUNT; i++)
		if (i != S15_STEP_OS && i != S15_STEP_BOOTLOADER)
			sel_info.row[i].kind = S15_ROW_NONE;
	sel_info.row[S15_STEP_OS].installed = NULL;
	sel_info.row[S15_STEP_BOOTLOADER].kind = S15_ROW_OPTION_OFF;
	s15_select_open(&sl, &wb_device_opxy, 0x02u, NULL, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	expect_screen("upgrade_select_option_off");
	sel_info.row[S15_STEP_BOOTLOADER].kind = S15_ROW_PICK;
	sel_info.stock = true;
	s15_select_open(&sl, &wb_device_opxy, 0x06u, NULL, 1000u);
	sel_press(&sl, 0x14u, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	expect_screen("upgrade_select_stock");
	/* S-15.197: a valid package's line; the prompt */
	sel_info.stock = false;
	sel_info.valid = true;
	s15_select_open(&sl, &wb_device_opxy, 0x06u, NULL, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	expect_screen("upgrade_select_signed");
	sel_info.valid = false;
	s15_select_prompt_open(&sl, &wb_device_opxy, NULL, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	expect_screen("upgrade_sig_prompt");
	expect_title("upgrade");
	CHECK(appended("Signature does not match."),
	      "S-15.004 the prompt logged");
	s15_select_key(&sl, 0x06u, true, 10000u);
	s15_up_select(&M, &sel_info, &sl, 10000u);
	nlogged = n_app;
	s15_up_select_time(&M, &sel_info, &sl, 12000u);
	expect_screen("upgrade_sig_prompt_held");
	CHECK(n_app == nlogged, "S-15.004 the prompt's bar not logged");
	sel_full();
	for (unsigned i = 0; i < S15_STEP_COUNT; i++)
		if (i != S15_STEP_CONTENT)
			sel_info.row[i].kind = S15_ROW_NONE;
	s15_select_open(&sl, &wb_device_opxy, 0x01u, NULL, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	expect_screen("upgrade_select_content");

	/* the run's own header follows on the upgrade screen's title; a
	 * valid package is shown as TE's (S-15.197) */
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, true);
	expect_title("upgrade");
	CHECK(appended("Upgrading to 1.3.0") && appended("Signed by TE"),
	      "the run's header after it");
}

/* S-11.096: a canceled selection: nothing installed, and how to leave as
 * after a run that did nothing (S-15.115). */
static void test_select_canceled(void)
{
	struct s15_select sl;
	unsigned scans;

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	sel_full();
	s15_select_open(&sl, &wb_device_opxy, 0x3Fu, NULL, 1000u);
	s15_up_select(&M, &sel_info, &sl, 1000u);
	s15_up_canceled(&M);
	expect_title("upgrade");
	expect_tail("upgrade_canceled_tail");
	CHECK(M.restart_ok && M.activity == S15_ACT_IDLE && s15_up_disk_offerable(&M),
	      "the restart offered; the zip not counted as read: the disk offerable");
	/* idle again: a release scans again, its package asked for again */
	scans = F.scan;
	scan_by_release();
	CHECK(F.scan == scans + 1u, "S-15.103 a new scan after a cancel");
	s15_select_open(&sl, &wb_device_opxy, 0x3Fu, NULL, 2000u);
	s15_up_select(&M, &sel_info, &sl, 2000u);
	expect_screen("upgrade_select_open");
	s15_up_canceled(&M);
	/* 8 goes back, withdrawing the disk with the main screen's set */
	clear_records();
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN && F.n_usb == 1u && F.usb[0] == S15_USB_MAIN,
	      "S-15.103 8 goes back after a cancel");
	/* Install firmware again: the disk form, offered again, and a scan */
	press(0x06);
	CHECK(M.screen == S15_SCR_UPGRADE && F.usb[F.n_usb - 1u] == S15_USB_DISK &&
	      s15_up_disk_offerable(&M), "the disk form again");
	scans = F.scan;
	scan_by_release();
	CHECK(F.scan == scans + 1u, "and a scan of a new copy");

	/* 6 still continues to the OS from the canceled ending */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_canceled(&M);
	press(0x13);
	CHECK(F.cont == 1u && M.screen == S15_SCR_STARTING, "6 after a cancel");

	/* a host transfer canceled: back too; no scan follows (S-15.103) */
	reset_fake(); default_boot(); BOOT.reason = 30; start();
	s15_up_transfer_begin(&M, 1000u);
	s15_up_canceled(&M);
	expect_tail("upgrade_canceled_tail");
	scans = F.scan;
	scan_by_release();
	CHECK(F.scan == scans, "S-15.103 no scan after a host transfer's begin");
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "8 goes back after a host's package");

	/* reason 40: no way back, the restart line */
	reset_fake(); default_boot(); BOOT.reason = 40; start();
	s15_up_canceled(&M);
	expect_tail("upgrade_canceled_midi_tail");
	CHECK(!M.restart_ok, "reason 40: no restart item");
	press(0x15);
	CHECK(M.screen == S15_SCR_UPGRADE, "reason 40: 8 does not leave");
}

/*
 * The end of a run: a completed one names the steps it skipped before its
 * outcome line; a failed one does not. Skipped rows give their reason.
 */
static void test_run_end_skipped(void)
{
	char row[ROWLEN];

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	s15_up_step_start(&M, S15_STEP_OS);
	s15_up_step_result(&M, S15_STEP_OS, S15_RES_OK, "1.3.0", false, NULL);
	s15_up_step_start(&M, S15_STEP_BLE);
	s15_up_step_result(&M, S15_STEP_BLE, S15_RES_SKIPPED_OFF, NULL, false, NULL);
	s15_up_step_start(&M, S15_STEP_KEYBOARD);
	s15_up_step_result(&M, S15_STEP_KEYBOARD, S15_RES_SKIPPED_OFF, NULL,
			   false, NULL);
	s15_up_run_end(&M, S15_OUT_DONE,
		       (1u << S15_STEP_BLE) | (1u << S15_STEP_KEYBOARD));
	expect_tail("upgrade_done_not_updated");

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	s15_up_step_start(&M, S15_STEP_OS);
	s15_up_step_result(&M, S15_STEP_OS, S15_RES_SKIPPED_UNSELECTED,
			   NULL, false, NULL);
	CHECK(strcmp(last_row(row), "step-skip:Main DSP\tSkipped: not selected") == 0,
	      "the reason on the row: '%s'", row);
	s15_up_step_start(&M, S15_STEP_BOOTLOADER);
	s15_up_step_result(&M, S15_STEP_BOOTLOADER, S15_RES_SKIPPED,
			   NULL, false, NULL);
	CHECK(strcmp(last_row(row), "step-skip:Bootloader\tSkipped: protected writes off") == 0,
	      "the reason on the row: '%s'", row);
	s15_up_run_end(&M, S15_OUT_NOTHING,
		       1u << S15_STEP_BOOTLOADER);
	expect_tail("upgrade_nothing_not_updated");

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	s15_up_step_start(&M, S15_STEP_BLE);
	s15_up_step_result(&M, S15_STEP_BLE, S15_RES_SKIPPED_OFF, NULL, false, NULL);
	s15_up_step_start(&M, S15_STEP_OS);
	s15_up_step_result(&M, S15_STEP_OS, S15_RES_FAILURE, NULL, false, NULL);
	s15_up_run_end(&M, S15_OUT_FAILED, 1u << S15_STEP_BLE);
	CHECK(appended("Upgrade failed.") && !appended("Not updated: BLE"),
	      "a failed run names no part not updated");
	for (unsigned i = 0; i < n_app; i++)
		CHECK(strncmp(app[i], "Not updated", 11) != 0,
		      "failed run: '%s'", app[i]);
}

static bool shows(const char *line)
{
	for (unsigned i = 0; i < M.con.count; i++) {
		size_t n;
		const char *s = s15_console_row(&M.con, i, &n);

		if (n == strlen(line) && memcmp(s, line, n) == 0)
			return true;
	}
	return false;
}

/* What a run says for as long as it lasts goes at its end, except where the
 * unit still has a restart of its own to make (reason 40, done). */
static void test_run_end_lines(void)
{
	static const struct {
		unsigned reason;
		enum s15_outcome o;
		bool kept;
	} v[] = {
		{ 30, S15_OUT_DONE, false }, { 30, S15_OUT_NOTHING, false },
		{ 30, S15_OUT_FAILED, false }, { 40, S15_OUT_FAILED, false },
		{ 40, S15_OUT_DONE, true },
	};

	for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
		reset_fake(); default_boot(); BOOT.reason = (uint8_t)v[i].reason; start();
		s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
		s15_up_step_start(&M, S15_STEP_OS);
		CHECK(shows("Keep the power on") && shows("The screen may go dark briefly"),
		      "case %zu: said while it runs", i);
		s15_up_step_result(&M, S15_STEP_OS, S15_RES_OK, "1.3.0", false, NULL);
		s15_up_run_end(&M, v[i].o, 0);
		CHECK(shows("Keep the power on") == v[i].kept &&
		      shows("The screen may go dark briefly") == v[i].kept,
		      "case %zu: after it", i);
		CHECK(shows("Upgrading to 1.3.0") && shows("Main DSP\tInstalled 1.3.0"),
		      "case %zu: the rest stays", i);
	}
}

/* ---- S-15.190, S-05.033: continue to the OS ------------------------ */

/* S-15.194: Start /os.ldr once, digit 3 on the developer menu. */
static void test_os_once(void)
{
	static const struct {
		enum s15_once rc;
		enum s15_osw_why why;
		uint32_t value, limit;
		const char *screen;
	} refused[] = {
		{ S15_ONCE_FILE, S15_OSW_WHY_MISSING, 2u, 0u, "factory_once_missing" },
		{ S15_ONCE_FILE, S15_OSW_WHY_TOO_LARGE, 8388609u, 8388608u,
		  "factory_once_too_large" },
		{ S15_ONCE_SLAVE, S15_OSW_WHY_NONE, 0u, 0u, "factory_once_slave" },
	};
	uint32_t before;

	/* The file there: the restarting line under the developer menu, then
	 * the board's W12. */
	reset_fake(); default_boot(); start();
	press(0x08);
	expect_screen("factory");
	F.once_rc = S15_ONCE_STARTED;
	clear_records();
	press(0x08);
	CHECK(F.once_checks == 1u && F.once == 1u && F.once_view &&
	      M.screen == S15_SCR_STARTING && F.reset_w7 == 0u && F.cont == 0u,
	      "S-15.194 the check, the view, then the restart");
	expect_screen("factory_once_restarting");
	expect_title("factory");
	CHECK(appended(s15_once_restarting), "S-15.004 the line is logged");
	/* No key acts on the restarting view. */
	before = s15_menu_changes(&M);
	clear_records();
	for (unsigned key = 0; key < S15_NKEYS; key++)
		press(key);
	CHECK(F.once == 0u && F.once_checks == 0u && F.reset_w7 == 0u &&
	      M.screen == S15_SCR_STARTING && s15_menu_changes(&M) == before,
	      "S-15.194 no key on the restarting view");

	/* Each refusal: no restart, the developer menu with the reason, which
	 * stays usable. */
	for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
		reset_fake(); default_boot(); start();
		press(0x08);
		F.once_rc = refused[i].rc;
		F.once_file.why = refused[i].why;
		F.once_file.value = refused[i].value;
		F.once_file.limit = refused[i].limit;
		clear_records();
		press(0x08);
		CHECK(F.once_checks == 1u && F.once == 0u && M.screen == S15_SCR_FACTORY,
		      "S-15.194 %s: no restart", refused[i].screen);
		expect_screen(refused[i].screen);
		press(0x08);			/* again: drawn again, not stacked */
		expect_screen(refused[i].screen);
		press(0x13);
		CHECK(F.reset_w7 == 1u, "S-15.095 %s: 6 still restarts", refused[i].screen);
	}

	/* Start in boot menu on: the restart all the same, its start boots
	 * the file whatever the setting says (S-04.014). */
	reset_fake(); default_boot(); BOOT.settings.start_menu = true; start();
	press(0x08);
	F.once_rc = S15_ONCE_STARTED;
	clear_records();
	press(0x08);
	CHECK(F.once_checks == 1u && F.once == 1u && F.once_view && M.start_menu,
	      "S-15.194 restarts with start in boot menu on, the setting unchanged");
	CHECK(F.saves == 0u, "S-15.194 no setting saved");

	/* MTP on, or an OS write's result shown: digit 3 does nothing. */
	reset_fake(); default_boot(); start();
	press(0x08);
	F.once_rc = S15_ONCE_STARTED;
	press(0x07);
	clear_records();
	press(0x08);
	CHECK(F.once_checks == 0u && F.once == 0u && M.mtp != S15_MTP_OFF,
	      "S-15.092 busy with MTP: digit 3 does nothing");
	reset_fake(); default_boot(); start();
	press(0x08);
	F.once_rc = S15_ONCE_STARTED;
	hold(0x12);
	clear_records();
	press(0x08);
	CHECK(F.once_checks == 0u && F.once == 0u && M.osw == S15_OSW_VIEW_DONE,
	      "S-15.092 the OS write's result: digit 3 does nothing");

	/* A build that starts no OS (the test OS): refused, with why. */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	press(0x08);
	clear_records();
	press(0x08);
	CHECK(F.once_checks == 0u && F.once == 0u && M.screen == S15_SCR_FACTORY,
	      "S-15.194 no file start in this build");
	expect_screen("factory_once_disabled");
}

static void test_continue(void)
{
	uint32_t before;

	/* The main screen's digit 6 is OS files (S-15.203), no Continue;
	 * on a board without them it does nothing. */
	reset_fake(); default_boot(); start();
	expect_screen("main_plain");
	press(0x13);
	CHECK(F.cont == 0u && F.reset_w7 == 0u && M.screen == S15_SCR_OS_FILES,
	      "main: digit 6 opens OS files");
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	before = s15_menu_changes(&M);
	press(0x13);
	CHECK(F.cont == 0u && F.reset_w7 == 0u && M.screen == S15_SCR_MAIN &&
	      s15_menu_changes(&M) == before, "main: no OS files, digit 6 does nothing");
	/* S-15.031: the main screen's digit 7 continues to the OS */
	reset_fake(); default_boot(); start();
	clear_records();
	press(0x14);
	CHECK(F.cont == 1u && F.cont_view && F.reset_w7 == 0u && M.screen == S15_SCR_STARTING,
	      "S-15.190 main: digit 7 continues to the OS");
	expect_screen("main_continuing");
	expect_title("main");
	/* also with the developer menu hidden, and with a failed start shown */
	reset_fake(); default_boot(); BOOT.settings.dev_mode = false;
	BOOT.start.why = S15_START_NO_ACTIVE; start();
	clear_records();
	press(0x14);
	CHECK(F.cont == 1u && M.screen == S15_SCR_STARTING, "main: digit 7, notice shown");
	/* back on main after another screen, the item again */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x15);
	expect_screen("main_plain");
	clear_records();
	press(0x14);
	CHECK(F.cont == 1u, "main again: digit 7 continues");
	reset_fake(); default_boot(); start();
	/* The host's request: the restarting view, then the board. */
	CHECK(s15_menu_continue(&M) == S15_CONT_STARTED && F.cont == 1u &&
	      F.cont_view && M.screen == S15_SCR_STARTING, "S-15.190 the host continues");
	expect_screen("main_continuing");
	expect_title("main");
	CHECK(appended(s15_cont_restarting), "S-15.004 the line is logged");
	/* No key acts on the restarting view. */
	before = s15_menu_changes(&M);
	clear_records();
	for (unsigned key = 0; key < S15_NKEYS; key++)
		press(key);
	CHECK(F.cont == 0u && F.n_usb == 0u && F.reset_w7 == 0u && F.leds_start == 0u &&
	      M.screen == S15_SCR_STARTING && s15_menu_changes(&M) == before,
	      "S-15.190 no key on the restarting view");
	CHECK(s15_menu_continue_check(&M) == S15_CONT_BUSY &&
	      s15_menu_continue(&M) == S15_CONT_BUSY && F.cont == 0u,
	      "S-05.033 not started twice");

	/* S-02.095, S-15.175: a trial start's boot menu going on to the OS:
	 * the view with its line, no key acting, and the restart left to the
	 * board */
	reset_fake(); default_boot(); start();
	clear_records();
	CHECK(s15_menu_trial_ok(&M) == S15_CONT_STARTED && F.cont == 0u &&
	      M.screen == S15_SCR_STARTING, "the trial's view, the restart the board's");
	expect_screen("main_trial_ok");
	expect_title("main");
	before = s15_menu_changes(&M);
	for (unsigned key = 0; key < S15_NKEYS; key++)
		press(key);
	CHECK(F.cont == 0u && F.n_usb == 0u && F.reset_w7 == 0u && M.screen == S15_SCR_STARTING &&
	      s15_menu_changes(&M) == before, "no key on the trial's view");
	CHECK(s15_menu_trial_ok(&M) == S15_CONT_BUSY && s15_menu_continue(&M) == S15_CONT_BUSY &&
	      F.cont == 0u, "the trial's view once");
	reset_fake(); default_boot(); start();
	M.activity = S15_ACT_SCAN;
	CHECK(s15_menu_trial_ok(&M) == S15_CONT_BUSY && M.screen == S15_SCR_MAIN,
	      "busy: the boot menu stays");

	/* The slave absent, lost at the start or stopped since: it restarts
	 * all the same (the board picks the restart). */
	for (int k = 0; k < 4; k++) {
		reset_fake(); default_boot();
		BOOT.slave = k == 0 ? S15_SLAVE_ABSENT : k == 1 ? S15_SLAVE_LOST :
			     k == 2 ? S15_SLAVE_NO_START : S15_SLAVE_OK;
		F.lost = k == 3;
		start();
		clear_records();
		CHECK(s15_menu_continue(&M) == S15_CONT_STARTED, "no slave (%d)", k);
		CHECK(F.cont == 1u && F.cont_view && M.screen == S15_SCR_STARTING,
		      "S-05.033 restarts without the slave (%d)", k);
	}
	/* No such action on the board: the request is refused, digit 6 does
	 * nothing. */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	clear_records();
	n_app = 0;
	press(0x13);
	CHECK(M.screen == S15_SCR_MAIN && s15_menu_continue(&M) == S15_CONT_BUSY &&
	      F.cont == 0u && F.n_usb == 0u, "no continue_os: refused, digit 6 does nothing");
	expect_screen("main_bare");
	/* ... and digit 7 restarts with W7, as a build without Continue's
	 * other keys do (S-15.190) */
	press(0x14);
	CHECK(F.reset_w7 == 1u && F.restart_line && F.cont == 0u,
	      "no continue_os: digit 7 restarts with W7");

	/* Busy: a scan, host transfer, run or OS write under way. */
	reset_fake(); default_boot(); start();
	M.activity = S15_ACT_SCAN;
	CHECK(s15_menu_continue(&M) == S15_CONT_BUSY && F.cont == 0u &&
	      M.screen == S15_SCR_MAIN, "busy: scan");
	M.activity = S15_ACT_TRANSFER;
	CHECK(s15_menu_continue_check(&M) == S15_CONT_BUSY, "busy: transfer");
	M.activity = S15_ACT_RUN;
	CHECK(s15_menu_continue_check(&M) == S15_CONT_BUSY, "busy: run");
	M.activity = S15_ACT_IDLE;
	M.busy = true;
	CHECK(s15_menu_continue_check(&M) == S15_CONT_BUSY, "busy: OS write");
	M.busy = false;
	CHECK(s15_menu_continue_check(&M) == S15_CONT_STARTED, "idle");
	expect_screen("main_plain");

	/* A key test under way ends with its LED messages before the
	 * board's restart; anything armed is canceled. */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x06);			/* the key test */
	CHECK(M.keytest && F.leds_start == 1u, "key test on");
	CHECK(s15_menu_continue(&M) == S15_CONT_STARTED && F.cont_view &&
	      F.leds_end_at_cont == 1u && F.leds_end == 1u && !M.keytest,
	      "S-07.045 the key test's end, once, before the restart");
	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);			/* the factory reset held */
	CHECK(M.armed == S15_ARM_RESET, "held");
	CHECK(s15_menu_continue(&M) == S15_CONT_STARTED && M.armed == S15_ARM_NONE,
	      "the hold canceled");
	CHECK(F.leds_end == 0u, "no key test: no LED message");
	tick(S15_HOLD_MS);
	ev(0x14, false);
	CHECK(F.n_removed == 0u, "the hold's time runs nothing after");

}

/* The upgrade screen: after a completed run, not reason 40, digit 6
 * continues to the OS (S-15.190); on a board with no continue_os it is the
 * restart W7 (S-15.095). */
static void test_done_restart(void)
{
	for (int o = 0; o < 3; o++) {
		for (int r = 0; r < 2; r++) {
			for (int bare = 0; bare < 2; bare++) {
				const bool item = o != S15_OUT_FAILED && !r;

				reset_fake(); default_boot(); BOOT.reason = r ? 40 : 30;
				if (bare) {
					s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
					s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
					s15_menu_start(&M);
				} else {
					start();
				}
				press(0x13);
				CHECK(F.reset_w7 == 0u && F.cont == 0u, "upgrade: no 6 before a run");
				s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
				press(0x13);
				CHECK(F.reset_w7 == 0u && F.cont == 0u, "upgrade: no 6 while it runs");
				s15_up_run_end(&M, (enum s15_outcome)o, 0);
				if (o == S15_OUT_DONE && !r)
					expect_tail("upgrade_done_tail");
				if (o == S15_OUT_NOTHING && !r)
					expect_tail("upgrade_nothing_tail");
				CHECK(appended(s15_restart_item) == item,
				      "upgrade: the item (%d, %d, %d)", o, r, bare);
				press(0x13);
				CHECK(F.reset_w7 == (item && bare ? 1u : 0u) &&
				      F.restart_line == (item && bare) &&
				      F.cont == (item && !bare ? 1u : 0u) &&
				      F.cont_view == (item && !bare) &&
				      (M.screen == S15_SCR_STARTING) == (item && !bare),
				      "upgrade: digit 6 after the run (%d, %d, %d)", o, r, bare);
			}
		}
	}
}

/* S-15.175: Settings' digit 6, saved with the others in the running
 * slot's settings sector; the item shows what a start reads after it. */
static void test_start_menu(void)
{
	reset_fake(); default_boot(); start();
	press(0x07);
	expect_screen("settings");
	press(0x13);
	CHECK(F.saves == 1u && F.saved.start_menu && M.start_menu && F.saved.dev_mode &&
	      F.saved.scheme == UI_SCHEME_MONO && F.saved.mtp_macos,
	      "S-15.175 on, saved with the others");
	expect_screen("settings_start_menu_on");
	press(0x13);
	CHECK(F.saves == 2u && !F.saved.start_menu && !M.start_menu, "S-15.175 off");
	expect_screen("settings");
	/* A failed save: the line, and what a start reads after it. */
	F.store_rc = S15_STORE_FAILED;
	F.store_after = false;
	press(0x13);
	CHECK(F.saves == 3u && F.saved.start_menu && !M.start_menu, "failed: off");
	expect_screen("settings_store_not_saved");
	/* A slot that keeps no settings: refused, the item as a start reads */
	F.store_rc = S15_STORE_UNUSABLE;
	press(0x13);
	CHECK(F.saves == 4u && F.saved.start_menu && !M.start_menu, "unusable: off");
	expect_screen("settings_store_unusable");
	/* S-15.193: a key a host sent leaves it alone; the unit's saves it. */
	reset_fake(); default_boot(); start();
	press(0x07);
	s15_menu_host_event(&M, 0x13, true);
	s15_menu_host_event(&M, 0x13, false);
	CHECK(F.saves == 0u && !M.start_menu && M.screen == S15_SCR_SETTINGS &&
	      !M.host_event, "host key: nothing");
	s15_menu_host_event(&M, 0x15, true);	/* other host keys act as before */
	s15_menu_host_event(&M, 0x15, false);
	CHECK(M.screen == S15_SCR_MAIN, "host key: 8 goes back");
	press(0x07);
	press(0x13);
	CHECK(F.saves == 1u && M.start_menu, "unit key: saved");
	/* As read at the start. */
	reset_fake(); default_boot(); BOOT.settings.start_menu = true; start();
	press(0x07);
	expect_screen("settings_start_menu_on");
	/* Without a settings sector (the test OS): no item, digit 6 does
	 * nothing, and a change lasts for this start. */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	press(0x07);
	CHECK(!appended("6 Start in boot menu  Off"), "no sector: no item");
	press(0x13);
	CHECK(F.saves == 0u && M.screen == S15_SCR_SETTINGS, "no sector: nothing");
	press(0x08);
	press(0x08);
	CHECK(M.scheme == UI_SCHEME_PAPER && F.saves == 0u && appended(s15_settings_this_start),
	      "no sector: this start only");
}

/* S-15.209 - S-15.211: Settings' 4 opens Power, but not from the white
 * knob; its 1 turns Confirm power-on over, its 2 steps Auto-off through
 * off, 5, 10, 15, 30 and 60 minutes and back to off; each change is saved
 * with the others and given to the PSoC (S-07.089), also when it is not
 * saved; 8 goes back to Settings. No item without power-settings or a
 * PSoC to tell; a factory reset turns both off. */
static void test_power(void)
{
	static const char *const steps[] = { "15", "30", "60" };
	static const uint8_t mins[] = { 15u, 30u, 60u };

	reset_fake(); default_boot(); start();
	press(0x07);
	expect_screen("settings");
	press(0x0D);				/* the white knob: nothing */
	CHECK(M.screen == S15_SCR_SETTINGS && F.saves == 0u && F.powers == 0u,
	      "S-15.209 the white knob opens nothing");
	press(0x09);
	CHECK(M.screen == S15_SCR_POWER, "S-15.209 Settings' 4 opens Power");
	expect_screen("power");
	expect_title("power");
	press(0x06);
	CHECK(F.saves == 1u && F.saved.power_confirm && F.saved.auto_off == 0u &&
	      F.saved.dev_mode && M.power_confirm, "S-15.210 on, saved with the others");
	CHECK(F.powers == 1u && F.power_c && F.power_m == 0u, "S-07.089 given to the PSoC");
	expect_screen("power_confirm_on");
	press(0x06);
	CHECK(F.saves == 2u && !F.saved.power_confirm && F.powers == 2u && !F.power_c,
	      "S-15.210 off");
	expect_screen("power");
	for (size_t i = 0; i < sizeof mins; i++) {
		press(0x07);
		CHECK(M.auto_off == mins[i] && F.saved.auto_off == mins[i] && F.power_m == mins[i] &&
		      !F.power_c, "S-15.211 %s min", steps[i]);
	}
	CHECK(F.saves == 5u && F.powers == 5u, "S-15.211 each step saved and given");
	expect_screen("power_auto_off_60");
	press(0x07);
	CHECK(M.auto_off == 0u && F.saved.auto_off == 0u && F.power_m == 0u, "S-15.211 back to off");
	press(0x07);
	expect_screen("power_auto_off_15");
	press(0x07);
	press(0x07);
	press(0x07);
	/* a value no choice holds (from no record) steps to off */
	M.auto_off = 10u;
	press(0x07);
	CHECK(M.auto_off == 0u, "S-15.211 10 steps to off");
	/* a failed save: the line; the PSoC has the value all the same */
	F.store_rc = S15_STORE_FAILED;
	F.store_after = false;
	press(0x06);
	CHECK(F.power_c && M.power_confirm, "failed: in force");
	expect_screen("power_not_saved");
	F.store_rc = S15_STORE_SAVED;
	press(0x15);
	CHECK(M.screen == S15_SCR_SETTINGS, "S-15.209 8 back to Settings");
	/* as read at the start */
	reset_fake(); default_boot();
	BOOT.settings.auto_off = 60u;
	start();
	press(0x07);
	press(0x11);				/* digit 4's other key */
	expect_screen("power_auto_off_60");
	CHECK(F.powers == 0u, "S-07.089 the board gives the start's values");
	/* S-15.193: a host's key sets it for this start */
	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x09);
	s15_menu_host_event(&M, 0x06, true);
	s15_menu_host_event(&M, 0x06, false);
	CHECK(F.saves == 0u && F.powers == 1u && F.power_c && M.power_confirm &&
	      appended(s15_settings_host), "host key: given, not saved");
	/* a factory reset: both off, and the PSoC told */
	reset_fake(); default_boot();
	BOOT.settings.power_confirm = true;
	BOOT.settings.auto_off = 15u;
	start();
	press(0x12);
	hold(0x14);
	CHECK(F.clears == 1u && !M.power_confirm && M.auto_off == 0u && F.powers == 1u &&
	      !F.power_c && F.power_m == 0u, "S-02.105 the power settings off");
	/* a PSoC that never answered a read: no item, digit 4 nothing */
	reset_fake(); default_boot(); start();
	F.power_no = true;
	press(0x07);
	CHECK(M.screen == S15_SCR_SETTINGS && !on_screen("item:4 Power") &&
	      on_screen("item:3 Display"), "unsupported: no item");
	press(0x09);
	CHECK(M.screen == S15_SCR_SETTINGS && F.powers == 0u, "unsupported: nothing");
	/* without a PSoC to tell (the test OS): no item, digit 4 nothing */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	press(0x07);
	CHECK(!on_screen("item:4 Power"), "no power_set: no item");
	press(0x09);
	CHECK(M.screen == S15_SCR_SETTINGS && F.powers == 0u, "no power_set: nothing");
	/* without power-settings (the OP-1F): no item */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_op1f, &BOOT, &env, &LOG);
	s15_menu_start(&M);
	press(0x07);
	CHECK(M.screen == S15_SCR_SETTINGS && !on_screen("item:4 Power"), "OP-1F: no item");
}

/* S-02.105, S-15.052: a factory reset clears the running slot's settings
 * sector, also when the drive is refused, and the settings take their
 * defaults; a failed clear says so; a slot with no settings, nothing. */
static void test_reset_settings(void)
{
	for (int way = 0; way < 4; way++) {
		reset_fake(); default_boot();
		BOOT.settings.scheme = UI_SCHEME_NIGHT;
		BOOT.settings.start_menu = true;
		F.refused = way == 3;
		F.clear_rc = way == 1 ? S15_STORE_FAILED :
			     way == 2 ? S15_STORE_UNUSABLE : S15_STORE_SAVED;
		start();
		press(0x12);
		hold(0x14);
		CHECK(F.clears == 1u && F.erase_fat == 1u, "S-02.105 cleared (%d)", way);
		CHECK(F.saves == 0u, "S-02.105 a clear, not a save (%d)", way);
		CHECK(appended(s15_reset_settings_failed) == (way == 1),
		      "S-02.105 the line (%d)", way);
		CHECK((M.scheme == UI_SCHEME_MONO && !M.dev_mode &&
		       M.mtp_macos && !M.start_menu) ==
		      (way == 0 || way == 3), "S-02.105 defaults after a clear (%d)", way);
	}
	/* without a settings sector: nothing to clear */
	reset_fake(); default_boot();
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_bare, &LOG);
	s15_menu_start(&M);
	press(0x12);
	hold(0x14);
	CHECK(F.clears == 0u && F.erase_fat == 1u, "no sector: no clear");
}

/* The indicator on every frame once on, the key test included. */
static unsigned ind_seen;

static void d_fill(void *c, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		   uint16_t v)
{
	(void)c; (void)x; (void)y; (void)w; (void)h; (void)v;
}

static void d_text(void *c, uint16_t x, uint16_t y, const char *s, size_t n,
		   uint16_t fg, uint16_t bg)
{
	(void)c; (void)x; (void)y; (void)fg; (void)bg;
	if (n == strlen(s15_indicator_text) && memcmp(s, s15_indicator_text, n) == 0)
		ind_seen++;
}

static void test_indicator(void)
{
	static const struct s15_geometry g = {
		.width = 480, .height = 222, .edge = 8, .margin = 16, .top = 27,
		.pitch = 19, .glyph_w = 8, .glyph_h = 16, .bar_h = 24,
		.title_w = 10, .title_h = 17, .title_y = 4,
		.status_y = 202,
	};
	static const struct s15_draw_ops d = { d_fill, d_text, NULL, NULL, NULL };

	reset_fake(); default_boot(); start();
	ind_seen = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(ind_seen == 0u, "off at the start");
	press(0x07);
	press(0x07);           /* the option's screen */
	ev(0x07, true);
	press(0x15);           /* only cancels */
	ev(0x07, false);
	CHECK(!M.option_on && M.screen == S15_SCR_OPTION,
	      "S-15.140 another key only cancels");
	press(0x15);
	press(0x15);
	press(0x07);
	press(0x07);
	hold(0x07);
	press(0x15);
	press(0x06);
	CHECK(M.option_on && M.screen == S15_SCR_UPGRADE,
	      "S-15.140 on from Settings, kept on the upgrade screen");
	s15_menu_render(&M, &g, &d);
	CHECK(ind_seen == 1u, "indicator");

	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x07);
	hold(0x07);
	CHECK(M.option_on && M.screen == S15_SCR_SETTINGS,
	      "S-15.140 on from Settings");
	press(0x15);
	press(0x13);
	CHECK(M.option_on, "S-15.140 kept on the OS files");
	press(0x15);
	press(0x12);
	press(0x06);
	ind_seen = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(M.keytest && ind_seen == 1u, "in the key test");
}

/* S-15.065: the black frame, then the system menu drawn without another
 * key: what the board's loop does, a render whenever the changes differ. */
static bool kt_item_seen;

static void kt_fill(void *c, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		    uint16_t rgb)
{
	(void)c; (void)x; (void)y; (void)w; (void)h; (void)rgb;
}

static void kt_text(void *c, uint16_t x, uint16_t y, const char *s, size_t n,
		    uint16_t fg, uint16_t bg)
{
	(void)c; (void)x; (void)y; (void)fg; (void)bg;
	if (n == 8u && memcmp(s, "Key test", 8) == 0)
		kt_item_seen = true;
}

static void test_keytest_end_draws(void)
{
	static const struct s15_geometry g = {
		.width = 480, .height = 222, .edge = 8, .margin = 16, .top = 27,
		.pitch = 19, .glyph_w = 8, .glyph_h = 16, .bar_h = 24,
		.title_w = 10, .title_h = 17, .title_y = 4, .status_y = 202,
	};
	static const struct s15_draw_ops d = { kt_fill, kt_text, NULL, NULL, NULL };
	uint32_t shown;

	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x06);
	ev(0x37, true);
	ev(0x15, true);
	CHECK(!M.keytest && M.screen == S15_SCR_SYSTEM, "S-15.065 the test ended");
	kt_item_seen = false;
	shown = s15_menu_changes(&M);
	s15_menu_render(&M, &g, &d);
	CHECK(!kt_item_seen, "S-15.065 first the black frame");
	CHECK(s15_menu_changes(&M) != shown, "S-15.065 another render is due");
	shown = s15_menu_changes(&M);
	s15_menu_render(&M, &g, &d);
	CHECK(kt_item_seen, "S-15.065 then the system menu");
	CHECK(s15_menu_changes(&M) == shown, "S-15.065 and nothing more is due");

	/* S-15.104: a host transfer's begin leaves the key test, which ends
	 * with its LEDs (S-07.045) as at any other screen change. */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x06);
	CHECK(M.keytest && F.leds_start == 1u, "the key test runs");
	s15_up_transfer_begin(&M, 2000);
	CHECK(!M.keytest && F.leds_end == 1u && M.screen == S15_SCR_UPGRADE,
	      "S-15.104 the key test ended, its LEDs too");
	s15_up_run_start(&M, S15_RUN_FIRMWARE, "1.3.0", NULL, false, false);
	CHECK(F.leds_end == 1u, "ended once");
}

/* S-15.173: while the color is off every pixel drawn is gray. */
static unsigned color_px, gray_px;

static void count(uint16_t v)
{
	if (v >> 11 == (v & 0x1fu) && v >> 11 == ((v >> 5) & 0x3fu) >> 1)
		gray_px++;
	else
		color_px++;
}

static void g_fill(void *c, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		   uint16_t v)
{
	(void)c; (void)x; (void)y; (void)w; (void)h;
	count(v);
}

static void g_text(void *c, uint16_t x, uint16_t y, const char *s, size_t n,
		   uint16_t fg, uint16_t bg)
{
	(void)c; (void)x; (void)y; (void)s; (void)n;
	count(fg);
	count(bg);
}

static void g_ink(void *c, uint16_t x, uint16_t y, const char *s, size_t n,
		  uint16_t fg)
{
	(void)c; (void)x; (void)y; (void)s; (void)n;
	count(fg);
}

static void test_gray(void)
{
	static const struct s15_geometry g = {
		.width = 480, .height = 222, .edge = 8, .margin = 16, .top = 27,
		.pitch = 19, .glyph_w = 8, .glyph_h = 16, .bar_h = 24,
		.title_w = 10, .title_h = 17, .title_y = 4,
		.status_y = 202,
	};
	static const struct s15_draw_ops d = { g_fill, g_text, NULL, g_ink, g_ink };
	struct s15_frame f;

	/* gray by default; in color: the amber bar and digits are not gray */
	reset_fake(); default_boot(); start();
	color_px = gray_px = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(color_px == 0u && gray_px != 0u, "S-15.173 gray by default");
	reset_fake(); default_boot(); BOOT.settings.scheme = UI_SCHEME_AMBER; start();
	color_px = gray_px = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(color_px != 0u, "S-15.173 in color when on");

	/* off: Display, the main screen, the option's red bar, the key test */
	press(0x07);
	press(0x08);
	press(0x08);
	s15_menu_frame(&M, &f);
	CHECK(f.gray, "S-15.173 the frame says gray");
	color_px = gray_px = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(color_px == 0u && gray_px != 0u, "S-15.173 Display all gray");
	press(0x15);
	press(0x07);           /* protected writes on: the red bar */
	hold(0x07);
	press(0x15);
	color_px = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(M.option_on && color_px == 0u, "S-15.173 the main screen, red bar, gray");
	press(0x12);           /* System */
	press(0x06);
	ev(0x10, true);
	color_px = 0;
	s15_menu_render(&M, &g, &d);
	CHECK(M.keytest && color_px == 0u, "S-15.173 the key test gray");
}

/* A long operation holds the keys until the board has read what arrived
 * during it: their downs have no effect, then the next press acts once. */
static void raw_press(unsigned key)
{
	s15_menu_event(&M, key, true);
	s15_menu_event(&M, key, false);
}

static void raw_hold(unsigned key)
{
	s15_menu_event(&M, key, true);
	tick(S15_HOLD_MS);
	s15_menu_event(&M, key, false);
}

static void test_hold(void)
{
	/* S-15.092: the OS write; digits 6 and 8 read after it, before the
	 * board's release, have no effect. */
	reset_fake(); default_boot(); F.osw = S15_OSW_OK; start();
	press(0x08);
	raw_hold(0x12);
	CHECK(s15_menu_held(&M) && M.osw_written, "the OS write holds the keys");
	raw_press(0x13);
	raw_press(0x15);
	CHECK(F.reset_w7 == 0u && F.cont == 0u && M.osw == S15_OSW_VIEW_DONE,
	      "S-15.092 no effect while held");
	ev(0x37, true);
	CHECK(M.shift, "S-15.012 shift is tracked while held");
	ev(0x37, false);
	CHECK(!s15_menu_held(&M), "released");
	press(0x13);
	CHECK(F.cont == 1u && F.reset_w7 == 0u, "S-15.190 the next 6 continues");

	/* A key held across the release acts only after an up and a down. */
	reset_fake(); default_boot(); F.osw = S15_OSW_OK; start();
	press(0x08);
	raw_hold(0x12);
	s15_menu_event(&M, 0x13, true);
	s15_menu_release(&M);
	s15_menu_event(&M, 0x13, true);   /* a repeated down */
	CHECK(F.cont == 0u, "a down from the hold does not act at release");
	ev(0x13, false);
	press(0x13);
	CHECK(F.cont == 1u, "the next press does");

	/* The format, the factory reset and a pack's removal hold them too. */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x12);
	s15_menu_event(&M, 0x06, true);
	tick(S15_HOLD_MS);
	s15_menu_event(&M, 0x06, false);
	CHECK(F.format == 1u && s15_menu_held(&M), "the format holds the keys");
	raw_press(0x15);
	CHECK(M.screen == S15_SCR_UPGRADE, "8 read before the release");
	s15_menu_release(&M);
	press(0x15);
	CHECK(M.screen == S15_SCR_MAIN, "8 after it");

	reset_fake(); default_boot(); start();
	press(0x12);
	s15_menu_event(&M, 0x14, true);
	tick(S15_HOLD_MS);
	s15_menu_event(&M, 0x14, false);
	CHECK(F.n_removed == 3u && s15_menu_held(&M), "the reset holds them");
	raw_press(0x15);
	CHECK(M.screen == S15_SCR_RESULT, "8 read before the release");
	s15_menu_release(&M);
	press(0x15);
	CHECK(M.screen == S15_SCR_SYSTEM, "8 after it");

	reset_fake(); default_boot(); F.dlc = true; F.npacks = 1;
	F.pack_names[0] = "p"; start();
	press(0x12);
	press(0x08);
	s15_menu_event(&M, 0x06, true);
	tick(S15_HOLD_MS);
	s15_menu_event(&M, 0x06, false);
	CHECK(F.n_removed == 2u && s15_menu_held(&M), "a removal holds them");
	s15_menu_release(&M);

	/* Short calls hold nothing: a setting saved, the key test, Info. */
	reset_fake(); default_boot(); start();
	raw_press(0x07);
	raw_press(0x06);
	CHECK(F.saves == 1u && !s15_menu_held(&M), "a saved setting");
	raw_press(0x15);
	raw_press(0x12);
	raw_press(0x06);
	CHECK(M.keytest && !s15_menu_held(&M), "the key test");
}

/* S-15.015: at the end of a hold's time the keys are read before its action
 * runs: a release that waited cancels it, and so does no answer. */
static void test_hold_end(void)
{
	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);
	tick(S15_HOLD_MS - 1u);
	CHECK(F.keys_reads == 0u && M.armed == S15_ARM_RESET, "S-15.015 not read before");
	tick(1);
	CHECK(F.keys_reads == 1u && F.n_removed == 3u, "S-15.015 still down: it runs");
	tick(S15_HOLD_MS);
	CHECK(F.keys_reads == 1u && F.n_removed == 3u, "S-15.015 once");

	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);
	F.keys_late = 0x14u + 1u;
	tick(S15_HOLD_MS + 3000u);
	CHECK(F.keys_reads == 1u && F.n_removed == 0u && F.erase_fat == 0u &&
	      M.armed == S15_ARM_NONE && M.screen == S15_SCR_SYSTEM,
	      "S-15.015 a late release cancels");
	hold(0x14);
	CHECK(F.n_removed == 3u, "S-15.015 the next hold runs");

	/* another key's late release changes nothing */
	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);
	F.keys_late = 0x01u + 1u;
	tick(S15_HOLD_MS);
	CHECK(F.n_removed == 3u, "S-15.015 another key's release");

	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);
	F.keys_dead = true;
	tick(S15_HOLD_MS);
	CHECK(F.keys_reads == 1u && F.n_removed == 0u && M.armed == S15_ARM_NONE,
	      "S-15.015 no answer cancels");
	F.keys_dead = false;
	tick(S15_HOLD_MS);
	CHECK(F.n_removed == 0u, "S-15.015 not without a new press");
	ev(0x14, false);
	hold(0x14);
	CHECK(F.n_removed == 3u, "S-15.015 a new press");

	/* the time alone, told before a key event, runs nothing: that event is
	 * the release */
	reset_fake(); default_boot(); start();
	press(0x12);
	ev(0x14, true);
	T += S15_HOLD_MS + 1u;
	s15_menu_time(&M, T);
	CHECK(F.n_removed == 0u && F.keys_reads == 0u, "S-15.015 the time alone");
	ev(0x14, false);
	tick(0);
	CHECK(F.n_removed == 0u && M.armed == S15_ARM_NONE, "S-15.015 the release first");

	/* a host's hold: its queue has every event, the PSoC is not asked */
	reset_fake(); default_boot(); start();
	press(0x12);
	press(0x12);
	s15_menu_host_event(&M, 0x06, true);
	F.keys_dead = true;
	tick(S15_HOLD_MS);
	CHECK(F.format == 1u && F.keys_reads == 0u, "S-15.015 a host's hold");
}

/* A step row's label ends before its bar or result: the phases' and the steps'. */
static void test_step_labels_fit(void)
{
	static const enum s15_phase ph[] = {
		S15_PH_DECRYPT, S15_PH_EXTRACT_FIRMWARE, S15_PH_EXTRACT_CONTENT,
		S15_PH_TRANSFER,
	};
	char row[ROWLEN];

	reset_fake(); default_boot(); BOOT.reason = 30; start();
	scan_by_release();
	for (size_t i = 0; i < sizeof(ph) / sizeof(ph[0]); i++) {
		const char *label;

		s15_up_phase(&M, ph[i]);
		s15_up_progress(&M, 1, 2);
		label = strchr(last_row(row), ':');
		CHECK(label != NULL && strcspn(label + 1, "\t") <= S15_STEP_LABEL_MAX,
		      "phase %zu's label fits: '%s'", i, row);
	}
	for (unsigned k = 0; k < S15_STEP_COUNT; k++)
		CHECK(strlen(s15_step_label((enum s15_step)k)) <= S15_STEP_LABEL_MAX,
		      "step %u's label fits: '%s'", k,
		      s15_step_label((enum s15_step)k));
}

/* The OP-1F's keys (S-15.016) and features (S-18.020): Settings without an
 * MTP target and the one MTP item chosen by shift (S-15.196), the factory
 * reset of device.reset_removes with no FAT erase (S-15.052), no pack check
 * (S-15.060), the format's hold of 0x06 or 0x2D and never 0x36 (S-15.071),
 * Device Info with one CPU, and the product's name (S-15 question 3). */
static void test_op1f(void)
{
	unsigned saves;

	menu_dev = &wb_device_op1f;

	/* S-15.173: the factory reset's clear gives the OP-1F's default, color on */
	reset_fake(); default_boot();
	F.clear_rc = S15_STORE_SAVED;
	start();
	CHECK(M.scheme == UI_SCHEME_MONO, "1F: the setting as the start read it");
	press(0x11);
	hold(0x13);
	CHECK(F.clears == 1u && M.scheme == UI_SCHEME_AMBER && !M.start_menu,
	      "1F: Amber after a clear");

	/* S-15.196: Settings has no MTP target; its digit 5 (0x11) does nothing */
	reset_fake(); default_boot(); start();
	press(0x07);
	expect_screen("settings_1f");
	saves = F.saves;
	press(0x11);
	CHECK(F.saves == saves && M.mtp_macos, "1F: Settings' digit 5 has no effect");
	expect_screen("settings_1f");

	/* the developer menu's one item: shift (0x26) held at digit 2's key down */
	reset_fake(); default_boot(); start();
	press(0x08);
	expect_screen("factory_1f");
	for (size_t i = 0; i < S15V_N(s15v_mtp_items_1f); i++) {
		const struct s15v_mtp_item *v = &s15v_mtp_items_1f[i];

		reset_fake(); default_boot(); start();
		press(0x08);
		clear_records();
		for (size_t e = 0; e < v->n; e++)
			ev(v->events[e][0], v->events[e][1] != 0);
		CHECK(F.n_usb == 1u && F.usb[0] == (v->vendor ? S15_USB_MTP_VENDOR : S15_USB_MTP),
		      "S-15.196 %s", v->name);
		ev(0x26, false);
		press(0x14);			/* digit 8 turns it off */
		CHECK(F.n_usb == 2u && F.usb[1] == S15_USB_SERIAL, "S-15.196 %s: off", v->name);
	}

	/* S-15.052: user/ and logs/ alone, no FAT erase */
	reset_fake(); default_boot(); start();
	press(0x11);
	CHECK(M.screen == S15_SCR_SYSTEM && F.dir_checks == 0u, "1F: no pack check");
	hold(0x13);
	CHECK(F.n_removed == S15V_N(s15v_reset_removes_1f), "1F reset: %u removed", F.n_removed);
	for (size_t i = 0; i < S15V_N(s15v_reset_removes_1f); i++)
		CHECK(removed(s15v_reset_removes_1f[i]), "1F reset removes %s",
		      s15v_reset_removes_1f[i]);
	CHECK(F.erase_fat == 0u && !removed("/yaffs2/content/dlc"), "1F reset: no FAT erase, DLC kept");
	expect_screen("factory_reset_run_1f");
	/* on a refused volume: the settings cleared, nothing removed or erased */
	reset_fake(); default_boot(); F.refused = true; start();
	press(0x11);
	hold(0x13);
	CHECK(F.n_removed == 0u && F.erase_fat == 0u && F.clears == 1u &&
	      appended(s15_reset_unreadable), "1F reset on a refused volume");

	/* S-15.071 with S-15.016: the format's hold of 0x2D, none of 0x36 */
	reset_fake(); default_boot(); start();
	press(0x11);
	press(0x11);
	CHECK(M.screen == S15_SCR_FORMAT, "1F: digit 5 opens the format menu");
	hold(0x36);
	CHECK(F.format == 0u && M.screen == S15_SCR_FORMAT, "1F: 0x36 starts no hold");
	hold(0x2D);
	CHECK(F.format == 1u, "1F: a hold of 0x2D formats");

	/* Device Info with one CPU; the upgrade screen names the OP-1 */
	reset_fake(); default_boot(); start();
	press(0x09);
	expect_screen("info_1f");
	{
		/* S-15.208, S-07.088: no gauge rows without pmic-pass-through */
		struct s15_battery b = batt_values(-150, 64u, 3850u, 25);
		unsigned two = 0, eight = 0;

		while (two < 0x48u && s15_digit(&wb_device_op1f, two) != 2u)
			two++;
		while (eight < 0x48u && s15_digit(&wb_device_op1f, eight) != 8u)
			eight++;
		press(two);
		CHECK(M.screen == S15_SCR_BATTERY, "1F: digit 2 opens the Battery page");
		b.gauge = S15_GOT_NONE;
		s15_menu_battery(&M, &b);
		expect_screen("battery_1f");
		press(eight);
		CHECK(M.screen == S15_SCR_INFO, "1F: 8 back to Device Info");
	}
	press(0x14);
	press(0x06);
	expect_screen("upgrade_disk_1f");

	/* keys past the 58th, and the OP-XY's shift key, change nothing */
	reset_fake(); default_boot(); start();
	press(0x3A);
	press(0x47);
	ev(0x37, true);
	CHECK(!M.shift && M.screen == S15_SCR_SETTINGS,
	      "1F: 0x37 is digit 2's knob click, not shift; no key above 0x39");
	ev(0x37, false);

	menu_dev = &wb_device_opxy;

	/* S-18.004: an unidentified device, on the default's values */
	reset_fake(); default_boot();
	BOOT.dev_how = WB_DEV_UNKNOWN;
	BOOT.first_stage_n = 0x1234u;
	BOOT.first_stage_c = 0xDEADBEEFu;
	start();
	press(0x09);
	expect_screen("info_unknown");
	press(0x06);
	expect_screen("info2_unknown");
}

/*
 * S-15.200: a host's PSoC request's warning: over the menus the approval
 * opens over, the seconds as given, the unit's own 8 cancels (read once),
 * no other key and no host's key acts; the bridge's screen takes no key;
 * either goes back to the screen it covered.
 */
static void test_psoc_warn(void)
{
	reset_fake(); default_boot(); start();
	press(0x07);
	CHECK(s15_menu_warn_open(&M, S15_WARN_BRIDGE, 15u) && M.screen == S15_SCR_WARN,
	      "warning open");
	expect_screen("psoc_warn_bridge");
	expect_title("psoc_warn_bridge");
	{
		const uint32_t c = s15_menu_changes(&M);

		CHECK(s15_menu_warn_open(&M, S15_WARN_BRIDGE, 9u) && s15_menu_changes(&M) != c,
		      "the seconds shown");
		expect_screen("psoc_warn_bridge_9");
		CHECK(s15_menu_warn_open(&M, S15_WARN_BRIDGE, 9u) && s15_menu_changes(&M) == c + 1u,
		      "the same seconds: nothing redrawn");
	}
	CHECK(!s15_menu_warn_open(&M, S15_WARN_RESET, 15u), "not over another warning");
	CHECK(!s15_menu_approve_open(&M), "no approval over it");
	press(0x06);
	press(0x07);
	press(0x12);
	CHECK(M.screen == S15_SCR_WARN && !s15_menu_warn_canceled(&M), "other keys do nothing");
	s15_menu_host_event(&M, 0x15, true);
	s15_menu_host_event(&M, 0x15, false);
	CHECK(M.screen == S15_SCR_WARN && !s15_menu_warn_canceled(&M), "a host's 8 does nothing");
	CHECK(s15_menu_continue_check(&M) == S15_CONT_BUSY, "no continue to the OS meanwhile");
	press(0x15);
	CHECK(M.screen == S15_SCR_SETTINGS && s15_menu_warn_canceled(&M), "8 cancels");
	CHECK(!s15_menu_warn_canceled(&M), "a cancel is read once");
	expect_screen("settings");
	/* the countdown over: the bridge's screen, where no key acts */
	CHECK(s15_menu_warn_open(&M, S15_WARN_BRIDGE, 1u), "asked again");
	s15_menu_warn_bridge(&M);
	CHECK(M.screen == S15_SCR_BRIDGE, "the bridge's screen");
	expect_screen("psoc_bridge");
	expect_title("psoc_bridge");
	press(0x15);
	press(0x07);
	CHECK(M.screen == S15_SCR_BRIDGE && !s15_menu_warn_canceled(&M), "no key acts");
	CHECK(!s15_menu_warn_open(&M, S15_WARN_RESET, 15u), "nothing over it");
	CHECK(s15_menu_continue_check(&M) == S15_CONT_BUSY, "no continue to the OS on it");
	s15_menu_warn_close(&M);
	CHECK(M.screen == S15_SCR_SETTINGS, "closed: back to Settings");
	expect_screen("settings");
	/* the reset's, over the main screen */
	press(0x15);
	CHECK(s15_menu_warn_open(&M, S15_WARN_RESET, 15u), "the reset's warning");
	expect_screen("psoc_warn_reset");
	expect_title("psoc_warn_reset");
	s15_menu_warn_close(&M);
	CHECK(M.screen == S15_SCR_MAIN, "closed: the main screen");
	/* the reset's request sent alone: its wait's screen, no key, then back */
	s15_menu_warn_resetting(&M, 10u);
	CHECK(M.screen == S15_SCR_MAIN, "no wait's screen but over the warning");
	CHECK(s15_menu_warn_open(&M, S15_WARN_RESET, 1u), "the reset's warning again");
	s15_menu_warn_resetting(&M, 10u);
	CHECK(M.screen == S15_SCR_BRIDGE, "the reset's wait");
	expect_screen("psoc_resetting");
	expect_title("psoc_resetting");
	press(0x15);
	press(0x06);
	CHECK(M.screen == S15_SCR_BRIDGE && !s15_menu_warn_canceled(&M), "no key acts on it");
	s15_menu_warn_close(&M);
	CHECK(M.screen == S15_SCR_MAIN, "the wait over: the main screen");
	/* not over a hold, the upgrade screen or the approval */
	press(0x12);
	ev(0x14, true);
	CHECK(!s15_menu_warn_open(&M, S15_WARN_BRIDGE, 15u) && M.armed == S15_ARM_RESET,
	      "not during a hold");
	ev(0x14, false);
	press(0x15);
	press(0x06);
	CHECK(M.screen == S15_SCR_UPGRADE && !s15_menu_warn_open(&M, S15_WARN_BRIDGE, 15u),
	      "not over Install");
	reset_fake(); default_boot(); start();
	CHECK(s15_menu_approve_open(&M) && !s15_menu_warn_open(&M, S15_WARN_BRIDGE, 15u),
	      "not over the approval");
}

/*
 * The Host link setting (digit 7 on Settings, saved as the others), the
 * host link's approval screen (the unit's keys alone: 1 held for 5 s
 * allows, 8 refuses, 60 s with no key times out), and what a host's keys
 * can never do: start the factory reset, or change Protected writes.
 */
static void test_host_link(void)
{
	reset_fake(); default_boot(); BOOT.settings.host_link = true; start();
	press(0x07);
	expect_screen("settings");
	CHECK(M.host_link, "host link on");
	press(0x14);
	expect_screen("settings_host_link_off");
	CHECK(!M.host_link && F.saves == 1u && !F.saved.host_link, "7: off, saved");
	press(0x14);
	CHECK(M.host_link && F.saves == 2u && F.saved.host_link, "7: on again, saved");
	s15_menu_host_event(&M, 0x14, true);
	s15_menu_host_event(&M, 0x14, false);
	CHECK(!M.host_link && F.saves == 2u && appended(s15_settings_host),
	      "a host's 7: this start only");
	reset_fake(); default_boot(); BOOT.settings.host_link = false; start();
	CHECK(!M.host_link, "the setting as the start read it");

	/* the approval, over Settings and back to it */
	reset_fake(); default_boot(); BOOT.settings.host_link = true; start();
	press(0x07);
	CHECK(s15_menu_approve_open(&M) && M.screen == S15_SCR_APPROVE, "approval open");
	expect_screen("approve");
	expect_title("approve");
	CHECK(s15_menu_approve_result(&M) == S15_APPROVE_PENDING, "pending");
	CHECK(s15_menu_approve_open(&M), "open again: the same screen");
	s15_menu_host_event(&M, 0x06, true);
	tick(S15_HOLD_MS * 2u);
	s15_menu_host_event(&M, 0x06, false);
	s15_menu_host_event(&M, 0x15, true);
	s15_menu_host_event(&M, 0x15, false);
	CHECK(M.screen == S15_SCR_APPROVE && M.armed == S15_ARM_NONE &&
	      s15_menu_approve_result(&M) == S15_APPROVE_PENDING, "a host's keys do nothing");
	press(0x15);
	CHECK(M.screen == S15_SCR_SETTINGS && s15_menu_approve_result(&M) == S15_APPROVE_REFUSED,
	      "8 refuses");
	expect_screen("settings");
	CHECK(s15_menu_approve_result(&M) == S15_APPROVE_NONE, "an answer is read once");
	CHECK(s15_menu_approve_open(&M), "asked again");
	ev(0x06, true);
	expect_screen("approve_held");
	tick(S15_HOLD_MS - 1u);
	ev(0x06, false);
	CHECK(M.armed == S15_ARM_NONE && s15_menu_approve_result(&M) == S15_APPROVE_PENDING,
	      "released early: still asked");
	expect_screen("approve");
	ev(0x0A, true);		/* a knob click starts no hold */
	tick(S15_HOLD_MS);
	CHECK(M.armed == S15_ARM_NONE && s15_menu_approve_result(&M) == S15_APPROVE_PENDING,
	      "a knob click allows nothing");
	ev(0x0A, false);
	ev(0x06, true);
	tick(S15_HOLD_MS);
	CHECK(M.screen == S15_SCR_SETTINGS && s15_menu_approve_result(&M) == S15_APPROVE_ALLOWED,
	      "1 held for 5 s allows");
	ev(0x06, false);
	CHECK(M.screen == S15_SCR_SETTINGS && M.dev_mode && F.saves == 0u,
	      "the release after it does nothing");
	/* no key: timed out, back to the main screen it came from */
	press(0x15);
	CHECK(s15_menu_approve_open(&M), "from the main screen");
	tick(S15_APPROVE_MS - 1u);
	CHECK(s15_menu_approve_result(&M) == S15_APPROVE_PENDING, "not before 60 s");
	tick(1u);
	CHECK(M.screen == S15_SCR_MAIN && s15_menu_approve_result(&M) == S15_APPROVE_TIMEOUT,
	      "60 s: timed out");
	expect_screen("main_plain");
	/* a key starts the time again: a hold let go near its end leaves 60 s */
	CHECK(s15_menu_approve_open(&M), "S-15.198 asked again");
	tick(S15_APPROVE_MS - 1000u);
	ev(0x06, true);
	tick(3000u);
	ev(0x06, false);
	tick(S15_APPROVE_MS - 1u);
	CHECK(M.screen == S15_SCR_APPROVE, "S-15.198 60 s from the last key");
	s15_menu_host_event(&M, 0x06, true);	/* a host's key is none */
	tick(1u);
	CHECK(s15_menu_approve_result(&M) == S15_APPROVE_TIMEOUT, "S-15.198 then timed out");
	s15_menu_host_event(&M, 0x06, false);
	/* not over a hold or the upgrade screen */
	press(0x12);
	ev(0x14, true);
	CHECK(!s15_menu_approve_open(&M) && M.armed == S15_ARM_RESET, "not during a hold");
	ev(0x14, false);
	press(0x15);
	press(0x06);
	CHECK(M.screen == S15_SCR_UPGRADE && !s15_menu_approve_open(&M), "not over Install");

	/* never from a host: the factory reset */
	reset_fake(); default_boot(); start();
	press(0x12);
	clear_records();
	s15_menu_host_event(&M, 0x14, true);
	tick(S15_HOLD_MS * 2u);
	s15_menu_host_event(&M, 0x14, false);
	CHECK(M.armed == S15_ARM_NONE && F.n_removed == 0u && F.clears == 0u &&
	      M.screen == S15_SCR_SYSTEM, "a host's 7 starts no factory reset");
	/* nor Protected writes, on or off */
	press(0x15);
	press(0x07);
	s15_menu_host_event(&M, 0x07, true);
	s15_menu_host_event(&M, 0x07, false);
	CHECK(M.screen == S15_SCR_SETTINGS && F.option == -1, "a host's 2 opens nothing");
	press(0x07);
	s15_menu_host_event(&M, 0x07, true);
	tick(S15_HOLD_MS * 2u);
	s15_menu_host_event(&M, 0x07, false);
	CHECK(M.screen == S15_SCR_OPTION && !M.option_on && F.option == -1,
	      "a host's 2 held turns nothing on");
	ev(0x07, true);
	tick(S15_HOLD_MS);
	ev(0x07, false);
	CHECK(M.option_on && M.screen == S15_SCR_SETTINGS, "the unit's 2 held: on");
	s15_menu_host_event(&M, 0x07, true);
	s15_menu_host_event(&M, 0x07, false);
	CHECK(M.option_on, "a host's 2 leaves it on");

	/* a host's OS write with developer mode off: its file named, and 8
	 * back to the screen it began on, never the developer menu */
	{
		struct s15_osw_end e;

		reset_fake(); default_boot(); BOOT.settings.dev_mode = false; start();
		for (size_t i = 0; i < S15V_N(s15v_osws); i++)
			if (strcmp(s15v_osws[i].name, "ok") == 0)
				F.osw_case = &s15v_osws[i];
		press(0x07);
		n_app = 0;
		CHECK(s15_menu_os_write(&M, "/yaffs2/firmware/os-2.ldr", &e) &&
		      e.result == S15_OSW_OK && F.os_write == 1u, "host OS write: done");
		s15_menu_release(&M);	/* the board's pass after the long call */
		CHECK(appended("Looking for /firmware/os-2.ldr...") &&
		      !appended("Looking for /os.ldr..."), "host OS write: its file named");
		expect_last_lines("oswrite_host_ok", screen_vec("oswrite_host_ok")->lines);
		press(0x15);
		CHECK(M.screen == S15_SCR_SETTINGS && M.osw == S15_OSW_VIEW_NONE && !M.dev_mode,
		      "host OS write: 8 back to Settings");
		expect_screen("settings_devmode_off");
		/* unreadable: the error names the file; from the main screen,
		 * back to it */
		reset_fake(); default_boot(); BOOT.settings.dev_mode = false; start();
		F.osw = S15_OSW_UNREADABLE;
		n_app = 0;
		CHECK(s15_menu_os_write(&M, "/yaffs2/x.ldr", &e), "host OS write: run");
		s15_menu_release(&M);
		CHECK(appended("Can't read /x.ldr") && !appended(s15_os_ldr_unreadable),
		      "host OS write: the file it could not read");
		press(0x15);
		CHECK(M.screen == S15_SCR_MAIN, "host OS write: 8 back to the main screen");
		expect_screen("main_devmode_off");
		/* the developer menu's own write is as it was */
		reset_fake(); default_boot(); start();
		press(0x08);
		hold(0x12);
		press(0x15);
		CHECK(M.screen == S15_SCR_FACTORY, "the unit's write: back to Developer");
	}
	/* a host's start once that is not taken: the screen it began on drawn
	 * again under the reason, never the developer menu */
	reset_fake(); default_boot(); BOOT.settings.dev_mode = false; start();
	press(0x07);
	n_app = 0;
	s15_menu_os_once(&M);
	CHECK(M.screen == S15_SCR_SETTINGS && appended(s15_once_not_started) &&
	      F.once == 0u, "host start once refused: on Settings");
	reset_fake(); default_boot(); BOOT.settings.dev_mode = false; start();
	s15_menu_os_once(&M);
	CHECK(M.screen == S15_SCR_MAIN && appended(s15_once_not_started),
	      "host start once refused: on the main screen");
	/* a host's start once that is taken: the restarting line under the
	 * screen that was showing, no screen of its own */
	reset_fake(); default_boot(); BOOT.settings.dev_mode = false; start();
	F.once_rc = S15_ONCE_STARTED;
	n_app = 0;
	s15_menu_os_once(&M);
	CHECK(F.once_checks == 1u && F.once == 1u && F.once_view &&
	      M.screen == S15_SCR_STARTING && appended(s15_once_restarting),
	      "host start once: the line, then the restart");
	expect_title("main");
	expect_screen("main_once_restarting");
}


/* ---- the boot logo (waffle/flash/logo.h) ------------------------------------- */

static struct {
	struct s15_logo state;
	struct s15_logo_pic pic;
	enum s15_store_save save_rc, remove_rc;
	unsigned states, disks, loads, saves, removes;
	unsigned usb_at_disk;
} L;
static uint16_t l_px[480u * 222u];

static void l_state(void *c, struct s15_logo *out) { (void)c; L.states++; *out = L.state; }
static void l_disk(void *c) { (void)c; L.disks++; L.usb_at_disk = F.n_usb; }
static void l_load(void *c, struct s15_logo_pic *out)
{
	(void)c;
	L.loads++;
	*out = L.pic;
}
static enum s15_store_save l_save(void *c) { (void)c; L.saves++; return L.save_rc; }
static enum s15_store_save l_remove(void *c) { (void)c; L.removes++; return L.remove_rc; }

static struct s15_env_ops env_logo;

static void logo_start(uint8_t state)
{
	reset_fake(); default_boot();
	memset(&L, 0, sizeof L);
	L.state.state = state;
	L.state.room = 36864u;
	L.state.stored = state == S15_LOGO_CUSTOM ? 12391u : 0u;
	L.pic.result = S15_LOGO_READY;
	L.pic.size = 12391u;
	L.pic.room = 36864u;
	L.pic.px = l_px;
	env_logo = env;
	env_logo.logo_state = l_state;
	env_logo.logo_disk = l_disk;
	env_logo.logo_load = l_load;
	env_logo.logo_save = l_save;
	env_logo.logo_remove = l_remove;
	s14_log_init(&LOG, S14_MASTER, NULL, &rec_link, NULL, NULL);
	s15_menu_init(&M, &wb_device_opxy, &BOOT, &env_logo, &LOG);
	T = 0;
	s15_menu_tick(&M, T);
	s15_menu_start(&M);
	press(0x07);			/* Settings */
	press(0x08);			/* Display */
}

/* The disk released, and read 2 s later. */
static void logo_drop(void)
{
	s15_up_released(&M, T);
	tick(1999u);
	s15_up_tick(&M, T);
	CHECK(L.loads == 0u, "logo: not read before 2 s");
	tick(1u);
	s15_up_tick(&M, T);
}

static unsigned l_fills;
static uint16_t l_text_y;
static char l_text[64];

static void l_fill(void *c, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t v)
{
	(void)c; (void)x; (void)y; (void)w; (void)h; (void)v;
	l_fills++;
}

static void l_draw_text(void *c, uint16_t x, uint16_t y, const char *s, size_t n, uint16_t fg,
			uint16_t bg)
{
	(void)c; (void)x; (void)fg; (void)bg;
	l_text_y = y;
	snprintf(l_text, sizeof l_text, "%.*s", (int)n, s);
}

static void test_logo(void)
{
	static const struct s15_geometry g = {
		.width = 480, .height = 222, .edge = 8, .margin = 16, .top = 27,
		.pitch = 19, .glyph_w = 8, .glyph_h = 16, .bar_h = 24,
		.title_w = 10, .title_h = 17, .title_y = 4,
		.status_y = 202,
	};
	static const struct s15_draw_ops d = { l_fill, l_draw_text, NULL, NULL, NULL };
	const struct s15v_screen *v;

	/* no logo ops: no item (the test OS) */
	reset_fake(); default_boot(); start();
	press(0x07);
	press(0x08);
	expect_screen("display");
	press(0x13);
	CHECK(M.screen == S15_SCR_DISPLAY, "logo: no item, 6 does nothing");

	/* Display's item, and its states; none on System */
	logo_start(S15_LOGO_BUILTIN);
	expect_screen("display_logo");
	press(0x15);
	press(0x15);
	press(0x12);
	expect_screen("system");
	press(0x13);
	CHECK(M.screen == S15_SCR_SYSTEM && L.disks == 0u, "logo: System's 6 is no item");
	logo_start(S15_LOGO_CUSTOM);
	expect_screen("display_logo_custom");
	logo_start(S15_LOGO_NO_ROOM);
	expect_screen("display_logo_no_room");
	press(0x13);
	CHECK(M.screen == S15_SCR_DISPLAY && L.disks == 0u, "logo: no room offers nothing");
	logo_start(S15_LOGO_UNAVAILABLE);
	expect_screen("display_logo_unavailable");
	press(0x13);
	CHECK(M.screen == S15_SCR_DISPLAY && L.disks == 0u, "logo: unavailable offers nothing");

	/* the disk's screen, and back */
	logo_start(S15_LOGO_BUILTIN);
	press(0x13);
	CHECK(M.screen == S15_SCR_LOGO && L.disks == 1u, "logo: 6 opens the disk");
	expect_screen("logo");
	expect_title("logo");
	{
		struct s15_frame f;

		s15_menu_frame(&M, &f);
		CHECK((f.status & S15_STATUS_USB) != 0u, "logo: the status bar's USB");
	}
	press(0x12);
	CHECK(M.armed == S15_ARM_NONE && L.removes == 0u, "logo: no removal with none stored");
	press(0x15);
	CHECK(M.screen == S15_SCR_DISPLAY && usb_called(S15_USB_MAIN), "logo: 8 back, the disk withdrawn");
	expect_screen("display_logo");
	/* the disk released elsewhere reads nothing */
	logo_drop();
	CHECK(L.loads == 0u, "logo: a release on Display reads nothing");

	/* a picture: its view, a hold of 1 saves it */
	press(0x13);
	logo_drop();
	CHECK(L.loads == 1u && M.screen == S15_SCR_LOGO_VIEW, "logo: the view");
	expect_tail("logo_view");
	l_fills = 0;
	s15_menu_render(&M, &g, &d);
	v = screen_vec("logo_view_line");
	CHECK(l_fills >= 480u && v != NULL && strcmp(l_text, v->lines[0]) == 0 && l_text_y == 205u,
	      "logo: the picture drawn, its line '%s'", l_text);
	press(0x0a);			/* a knob click starts no hold */
	CHECK(M.armed == S15_ARM_NONE, "logo: no hold from a knob click");
	s15_menu_host_event(&M, 0x06, true);
	s15_menu_host_event(&M, 0x06, false);
	CHECK(M.armed == S15_ARM_NONE && L.saves == 0u, "logo: no hold from a host's key");
	ev(0x06, true);
	tick(2000u);
	CHECK(M.armed == S15_ARM_LOGO_SAVE, "logo: 1 held");
	s15_menu_render(&M, &g, &d);
	v = screen_vec("logo_view_held");
	CHECK(v != NULL && strcmp(l_text, v->lines[0]) == 0, "logo: the hold's line '%s'", l_text);
	ev(0x06, false);
	CHECK(M.armed == S15_ARM_NONE && L.saves == 0u && M.screen == S15_SCR_LOGO_VIEW,
	      "logo: released early, nothing saved");
	ev(0x06, true);
	press(0x15);			/* another key only cancels */
	CHECK(M.armed == S15_ARM_NONE && L.saves == 0u && M.screen == S15_SCR_LOGO_VIEW,
	      "logo: another key only cancels");
	ev(0x06, false);
	L.save_rc = S15_STORE_SAVED;
	hold(0x06);
	CHECK(L.saves == 1u && M.screen == S15_SCR_LOGO_DONE, "logo: saved once");
	expect_screen("logo_saved");
	press(0x06);
	CHECK(M.screen == S15_SCR_LOGO_DONE, "logo: only 8 leaves the result");
	press(0x15);
	CHECK(M.screen == S15_SCR_DISPLAY, "logo: back to Display");

	/* a save that fails, or is refused */
	logo_start(S15_LOGO_BUILTIN);
	press(0x13);
	logo_drop();
	L.save_rc = S15_STORE_FAILED;
	hold(0x06);
	expect_screen("logo_failed");
	logo_start(S15_LOGO_BUILTIN);
	press(0x13);
	logo_drop();
	L.save_rc = S15_STORE_UNUSABLE;
	hold(0x06);
	expect_screen("logo_unusable");

	/* 8 on the view: a blank disk again */
	logo_start(S15_LOGO_BUILTIN);
	press(0x13);
	logo_drop();
	press(0x15);
	CHECK(M.screen == S15_SCR_LOGO && L.disks == 2u && L.saves == 0u, "logo: 8 cancels the view");
	expect_screen("logo");

	/* pictures not taken */
	{
		static const struct { uint8_t r; const char *why; uint32_t size; const char *scr; } t[] = {
			{ S15_LOGO_NONE, NULL, 0, "logo_none" },
			{ S15_LOGO_MANY, NULL, 0, "logo_many" },
			{ S15_LOGO_BIG, NULL, 53556u, "logo_big" },
			{ S15_LOGO_REFUSED, "interlaced PNG", 0, "logo_refused" },
		};

		for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
			logo_start(S15_LOGO_BUILTIN);
			L.pic.result = t[i].r;
			L.pic.why = t[i].why;
			L.pic.size = t[i].size;
			L.pic.px = NULL;
			press(0x13);
			logo_drop();
			CHECK(M.screen == S15_SCR_LOGO, "logo: %s, the disk's screen", t[i].scr);
			expect_screen(t[i].scr);
		}
	}
	/* an acquisition after the release: nothing read */
	logo_start(S15_LOGO_BUILTIN);
	press(0x13);
	s15_up_released(&M, T);
	s15_up_acquired(&M);
	tick(5000u);
	s15_up_tick(&M, T);
	CHECK(L.loads == 0u, "logo: taken again by the host, not read");

	/* the removal, held on 5 */
	logo_start(S15_LOGO_CUSTOM);
	press(0x13);
	expect_screen("logo_custom");
	ev(0x12, true);
	expect_screen("logo_armed");
	ev(0x12, false);
	CHECK(L.removes == 0u && M.screen == S15_SCR_LOGO, "logo: released early");
	expect_screen("logo_custom");
	s15_menu_host_event(&M, 0x12, true);
	s15_menu_host_event(&M, 0x12, false);
	CHECK(M.armed == S15_ARM_NONE, "logo: no removal from a host");
	L.remove_rc = S15_STORE_SAVED;
	hold(0x12);
	CHECK(L.removes == 1u && M.screen == S15_SCR_LOGO_DONE, "logo: removed");
	expect_screen("logo_removed");

	/* the factory reset (System, 7 held) removes the logo after the
	 * settings' clear; a failed removal is said and stops nothing */
	logo_start(S15_LOGO_CUSTOM);
	press(0x15);
	press(0x15);
	press(0x12);
	L.remove_rc = S15_STORE_SAVED;
	hold(0x14);
	CHECK(F.clears == 1u && L.removes == 1u && M.screen == S15_SCR_RESULT &&
	      !appended(s15_reset_logo_failed), "logo: the reset removes it");
	logo_start(S15_LOGO_CUSTOM);
	press(0x15);
	press(0x15);
	press(0x12);
	L.remove_rc = S15_STORE_FAILED;
	hold(0x14);
	CHECK(F.clears == 1u && L.removes == 1u && M.screen == S15_SCR_RESULT &&
	      appended(s15_reset_logo_failed) && on_screen("back:8 Back to System"),
	      "logo: a failed removal said, the reset done");

	/* Device Info 2 */
	logo_start(S15_LOGO_CUSTOM);
	press(0x15);
	press(0x15);
	press(0x09);
	press(0x06);
	expect_screen("info2_logo");
	logo_start(S15_LOGO_BUILTIN);
	press(0x15);
	press(0x15);
	press(0x09);
	press(0x06);
	expect_screen("info2_logo_builtin");
}

int main(void)
{
	test_rules();
	test_screens();
	test_status();
	test_boot_prompt();
	test_keys();
	test_packs();
	test_reset_and_system();
	test_format();
	test_factory();
	test_no_hold();
	test_trusted_key();
	test_os_once();
	test_os_write();
	test_hold();
	test_hold_end();
	test_upgrade();
	test_select_screen();
	test_select_canceled();
	test_run_end_skipped();
	test_run_end_lines();
	test_continue();
	test_os_files();
	test_os_save();
	test_os_list();
	test_done_restart();
	test_start_menu();
	test_power();
	test_reset_settings();
	test_step_labels_fit();
	test_indicator();
	test_keytest_end_draws();
	test_gray();
	test_op1f();
	test_host_link();
	test_psoc_warn();
	test_logo();
	return check_done("test_s15_menu");
}
