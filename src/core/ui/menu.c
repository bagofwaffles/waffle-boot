/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15 held mode: screens and transitions.
 */
#include "waffle/ui/menu.h"

#include <stddef.h>
#include <string.h>

#include "waffle/util/bytes.h"

#define DLC "/yaffs2/content/dlc"

static void open_main(struct s15_menu *m);
static void open_system(struct s15_menu *m);
static void draw_system(struct s15_menu *m, unsigned armed);
static void open_upgrade(struct s15_menu *m, bool midi);
static void open_os_files(struct s15_menu *m);
static void os_write(struct s15_menu *m, const char *host_name, enum s15_screen back);
static bool os_once_from(struct s15_menu *m, const char *name, struct s15_buf *why);

/* ---- small helpers -------------------------------------------------- */

static bool bit(const uint8_t *set, unsigned k)
{
	return (((unsigned)set[k / 8u] >> (k % 8u)) & 1u) != 0u;
}

static void set_bit(uint8_t *set, unsigned k, bool v)
{
	if (v)
		set[k / 8u] = (uint8_t)(set[k / 8u] | (1u << (k % 8u)));
	else
		set[k / 8u] = (uint8_t)(set[k / 8u] & ~(1u << (k % 8u)));
}

static void line(struct s15_menu *m, const char *s)
{
	s15_console_append(&m->con, s);
}

/* A line in a style. */
static void sline(struct s15_menu *m, enum s15_style st, const char *s)
{
	s15_console_add(&m->con, st, s);
}

static void blank(struct s15_menu *m)
{
	line(m, "");
}

/* The console cleared under a new name in the title bar; the
 * screen and its state stay. */
static void view(struct s15_menu *m, const char *title)
{
	m->title = title;
	m->changes++;
	s15_console_clear(&m->con);
}

/* Leaving a screen: the key test ends with its LEDs (S-07.045), and
 * a hold under way is canceled. */
static void leave(struct s15_menu *m)
{
	if (m->keytest) {
		m->keytest = false;
		m->changes++;
		m->env->keytest_leds(m->env->ctx, false);
	}
	m->armed = S15_ARM_NONE;
	m->pending = 0;
	m->osw = S15_OSW_VIEW_NONE;
	m->osw_host = false;
}

static void offer_drop(struct s15_menu *m);
static void draw_key(struct s15_menu *m, bool armed);

/* A screen is opened or drawn: what belongs to the screen it leaves goes. */
static void enter(struct s15_menu *m, enum s15_screen s, const char *title)
{
	if (m->screen == S15_SCR_KEY && s != S15_SCR_KEY)
		offer_drop(m);		/* S-15.206: an offer lasts while its screen does */
	leave(m);
	m->screen = s;
	view(m, title);
}

/* An erasing action's result: its view, left with digit 8 alone. */
static void result_back(struct s15_menu *m)
{
	m->screen = S15_SCR_RESULT;
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to System");
}

/* S-10a.010: a USB set started; the status bar's USB word follows it. */
/* The set first: starting it can draw the screen (S-15.100), and the status
 * word says USB only once the set is up. */
static void usb(struct s15_menu *m, enum s15_usb_set set)
{
	m->env->usb_set(m->env->ctx, set);
	m->usb = set;
	m->changes++;
}

static bool refused(struct s15_menu *m)
{
	return m->env->volume_refused(m->env->ctx);
}

static bool slave_lost(struct s15_menu *m)
{
	return m->env->slave_lost != NULL && m->env->slave_lost(m->env->ctx);
}

/* S-15.191, S-12.062: before the session's first write to the drive, a
 * mount restored from a checkpoint gives way to a scan, under this line. */
static bool files_restored(struct s15_menu *m)
{
	return m->boot->files_way == S15_FILES_RESTORED && m->env->files_scan != NULL &&
	       !slave_lost(m);
}

static void check_files(struct s15_menu *m)
{
	if (!files_restored(m))
		return;
	sline(m, S15_ST_DIM, s15_checking_files);
	m->env->files_scan(m->env->ctx);
}

void s15_check_files(struct s15_menu *m)
{
	if (m->boot != NULL && m->env != NULL)
		check_files(m);
}

/* The same as the first thing a screen shows, before its own lines. */
static void check_files_on(struct s15_menu *m, enum s15_screen s, const char *title)
{
	if (!files_restored(m))
		return;
	enter(m, s, title);
	blank(m);
	check_files(m);
}

static bool path_join(char *out, size_t cap, const char *a, const char *b)
{
	size_t n = 0, i;
	bool fit = true;

	for (i = 0; a[i] != '\0'; i++)
		if (n + 1u < cap)
			out[n++] = a[i];
		else
			fit = false;
	if (n + 1u < cap)
		out[n++] = '/';
	else
		fit = false;
	for (i = 0; b[i] != '\0'; i++)
		if (n + 1u < cap)
			out[n++] = b[i];
		else
			fit = false;
	out[n] = '\0';
	return fit;
}

/* ---- holds: S-15.015 ----------------------------------------------- */

#define HOLD_MS S15_HOLD_MS

/* A knob click starts no hold: it is the easiest key to press by accident,
 * and the white knob is one (S-15.016). */
static bool knob_click(const struct s15_menu *m, unsigned key)
{
	return s15_knob_click(m->dev, key);
}

/* The hold's row, the screen's last: added, or replaced (not logged,
 * S-15.004) when what it shows has changed. */
static void hold_row(struct s15_menu *m, bool add)
{
	uint32_t t = m->now_ms - m->arm_ms;
	struct s15_buf b;
	unsigned fill, left;

	if (t > HOLD_MS)
		t = HOLD_MS;
	fill = (unsigned)(t * 100u / HOLD_MS);
	left = (unsigned)((HOLD_MS - t + 999u) / 1000u);
	if (!add && fill == m->arm_fill && left == m->arm_left)
		return;
	m->arm_fill = fill;
	m->arm_left = left;
	s15_hold_bar(&b, fill, left);
	if (add)
		sline(m, S15_ST_STEP_RUN, b.s);
	else
		s15_console_set(&m->con, S15_ST_STEP_RUN, b.s);
}

/* The item's key went down, the screen drawn with the item held: the hold
 * starts now. */
static void hold_begin(struct s15_menu *m, enum s15_arm a, unsigned key)
{
	m->armed = a;
	m->arm_key = key;
	m->arm_host = m->host_event;
	m->arm_ms = m->now_ms;
	hold_row(m, true);
}

/* An item whose label names its hold: armed while it is held. */
static void named_item(struct s15_menu *m, unsigned digit, const char *label, bool armed)
{
	struct s15_buf b;

	s15_buf_init(&b);
	s15_buf_dec(&b, digit);
	s15_buf_str(&b, " ");
	s15_buf_str(&b, label);
	s15_buf_str(&b, s15_hold_named);
	sline(m, armed ? S15_ST_ARMED : S15_ST_ITEM, b.s);
}

/* The held item's row: its label alone; the bar on the last row says the
 * rest. */
static void held_item(struct s15_menu *m, unsigned digit, const char *label)
{
	struct s15_buf b;

	s15_buf_init(&b);
	s15_buf_dec(&b, digit);
	s15_buf_str(&b, " ");
	s15_buf_str(&b, label);
	sline(m, S15_ST_ARMED, b.s);
}

/* ---- the option and its screen: S-15.140 ---------------------------- */

static void set_option(struct s15_menu *m, bool on)
{
	m->option_on = on;
	m->env->option(m->env->ctx, on);   /* erases, programs, sends nothing */
}

static void draw_settings(struct s15_menu *m);
static void open_display(struct s15_menu *m);
static void opt_step(struct s15_menu *m, enum s15_opt o);
static void open_power(struct s15_menu *m);
static void power_changed(struct s15_menu *m, size_t at);

/* The option's screen: what it allows, its item, the way back; the item
 * held in place, its hold's row to follow. */
static void draw_option(struct s15_menu *m, bool armed)
{
	enter(m, S15_SCR_OPTION, "Protected Writes");
	blank(m);
	for (size_t i = 0; i < S15_OPTION_PROMPT_LINES; i++)
		sline(m, s15_option_prompt_style[i], s15_option_prompt[i]);
	blank(m);
	named_item(m, 2u, s15_option_turn_on, armed);
	sline(m, S15_ST_BACK, "8 Back to Settings");
}

/* Settings' digit 2: off at once; while off, the option's screen, with
 * no hold. The key that opened it is down already, so only a new key down
 * starts one. */
static void option_key(struct s15_menu *m)
{
	if (m->option_on) {
		set_option(m, false);
		draw_settings(m);
		return;
	}
	draw_option(m, false);
}

/* The option's screen: digit 2 starts the hold that turns it on
 * (S-15.015), 8 goes back with nothing changed. */
static void option_screen_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		draw_settings(m);
	} else if (d == 2u && !knob_click(m, key) && !m->host_event) {
		draw_option(m, true);
		hold_begin(m, S15_ARM_OPTION, key);
	}
}

/* S-11.080: this boot found an install a reset had interrupted. */
static void interrupted(struct s15_menu *m)
{
	if (!m->boot->interrupted)
		return;
	for (size_t i = 0; i < S15_INTERRUPTED_LINES; i++)
		sline(m, S15_ST_ERROR, s15_interrupted[i]);
}

/* S-15.163: a failed plain start, then why. An image marked encrypted
 * gives S-15.161's line as its why. A boot that found an interrupted
 * install attempted no start, so the two notices never meet. */
static void start_lines(struct s15_menu *m, const struct s15_start *s)
{
	struct s15_buf why, b;

	if (s->why == S15_START_OK)
		return;
	sline(m, S15_ST_ERROR, s->listed ? s15_start_failed_listed :
			       s->file ? s15_start_failed_file : s15_start_failed);
	if (s->why == S15_START_ENCRYPTED) {               /* S-15.161 */
		sline(m, S15_ST_ERROR, s15_os_reinstall);
		return;
	}
	s15_start_reason(&why, s);
	s15_reason_line(&b, why.s);
	sline(m, S15_ST_DIM, b.s);
}

/* A notice under the items, the failed start's or the interrupted
 * install's (they never meet); false when there is none. */
static bool start_failed(struct s15_menu *m)
{
	start_lines(m, &m->boot->start);
	return m->boot->start.why != S15_START_OK;
}

/* S-15.203: the board lists OS files and takes one for a write or a start. */
static bool has_os_files(const struct s15_menu *m)
{
	return m->env->os_files != NULL && m->env->os_file != NULL;
}

/* ---- the main screen: S-15.031 - S-15.032 --------------------------- */

/* Drawing the main screen (again). */
static void draw_main(struct s15_menu *m)
{
	const bool notice = m->boot->start.why != S15_START_OK || m->boot->interrupted;
	const bool files = has_os_files(m);	/* S-15.203 */

	enter(m, S15_SCR_MAIN, "Main Menu");
	/* the blank row over the items while nine rows hold it */
	if (!(files && notice && m->dev_mode))
		blank(m);
	sline(m, S15_ST_ITEM, "1 Install firmware");
	sline(m, S15_ST_ITEM, "2 Settings");
	if (m->dev_mode)
		sline(m, S15_ST_ITEM, "3 Developer menu");
	sline(m, S15_ST_ITEM, "4 Device info");
	sline(m, S15_ST_ITEM, "5 System");
	if (files)
		sline(m, S15_ST_ITEM, s15_os_files_item);
	/* S-15.031: digit 7 set apart at the bottom, by a notice when there
	 * is one, else by a blank row */
	if (!start_failed(m) && !m->boot->interrupted)
		blank(m);
	interrupted(m);
	sline(m, S15_ST_ITEM, s15_continue_item);
}

/* S-15.032: opening starts the main screen's USB set. */
static void open_main(struct s15_menu *m)
{
	usb(m, S15_USB_MAIN);
	draw_main(m);
}

/* ---- settings: S-15.170 - S-15.172 ---------------------------------- */

static void option_item(struct s15_menu *m)
{
	if (m->option_on)
		sline(m, S15_ST_ITEM_ON, s15_option_item_on);
	else
		sline(m, S15_ST_ITEM, s15_option_item_off);
}

/* ---- the boot logo (waffle/flash/logo.h) ---------------------------------- */

/* S-02.112: the save and the removal, by the unit's own keys alone. */

/* n bytes in KiB, one decimal, rounded down. */
static void kib(struct s15_buf *b, uint32_t n)
{
	s15_buf_dec(b, n / 1024u);
	s15_buf_str(b, ".");
	s15_buf_dec(b, n % 1024u * 10u / 1024u);
	s15_buf_str(b, " KiB");
}

/* Display's item 6, its state read again as Display is drawn. */
static void logo_item(struct s15_menu *m)
{
	static const char *const hint[] = { "Built-in", "Custom", "No room", "Unavailable" };
	struct s15_buf b;

	if (m->env->logo_state == NULL)
		return;
	m->env->logo_state(m->env->ctx, &m->logo);
	if (m->logo.state > S15_LOGO_UNAVAILABLE)
		m->logo.state = S15_LOGO_UNAVAILABLE;
	s15_buf_init(&b);
	s15_buf_str(&b, "6 Boot logo\t");
	s15_buf_str(&b, hint[m->logo.state]);
	sline(m, S15_ST_ITEM, b.s);
}

/* The disk's screen: what to drop, the room, and the removal while one is
 * stored, held in place (its hold's row to follow). */
static void draw_logo(struct s15_menu *m, bool armed)
{
	struct s15_buf b;

	enter(m, S15_SCR_LOGO, "Boot Logo");
	blank(m);
	sline(m, S15_ST_HEAD, "Drop one PNG on the disk, then eject");
	s15_buf_init(&b);
	s15_buf_str(&b, "Up to 480 x 222. ");
	kib(&b, m->logo.room);
	s15_buf_str(&b, " free");
	sline(m, S15_ST_DIM, b.s);
	blank(m);
	if (armed) {
		held_item(m, 5u, "Remove");
		blank(m);
	} else if (m->logo.state == S15_LOGO_CUSTOM) {
		sline(m, S15_ST_ITEM, "5 Remove\tBack to built-in");
		sline(m, S15_ST_DIM, s15_hold_line);
		blank(m);
	}
	sline(m, S15_ST_BACK, "8 Back to Display");
}

/* Display's 6: a blank disk offered, its screen. */
static void open_logo(struct s15_menu *m)
{
	m->logo_due = false;
	m->pic.px = NULL;
	m->env->logo_disk(m->env->ctx);
	m->usb = S15_USB_DISK;
	m->changes++;
	draw_logo(m, false);
}

/* A picture to approve: the screen as the front will draw it (s15_menu_render()),
 * its lines logged. */
static void draw_logo_view(struct s15_menu *m)
{
	struct s15_buf b;

	enter(m, S15_SCR_LOGO_VIEW, "Boot Logo");
	m->changes++;
	s15_buf_init(&b);
	kib(&b, m->pic.size);
	s15_buf_str(&b, " of ");
	kib(&b, m->pic.room);
	sline(m, S15_ST_TEXT, b.s);
	sline(m, S15_ST_KEYS, "`1` Save (hold to select)   `8` Cancel");
}

/* The released disk read: the picture to approve, or why not and the
 * disk's screen again. */
static void logo_read(struct s15_menu *m)
{
	struct s15_buf b;

	sline(m, S15_ST_DIM, "Reading...");
	memset(&m->pic, 0, sizeof m->pic);
	m->env->logo_load(m->env->ctx, &m->pic);
	if (m->pic.result == S15_LOGO_READY && m->pic.px != NULL) {
		draw_logo_view(m);
		return;
	}
	m->pic.px = NULL;
	draw_logo(m, false);
	s15_buf_init(&b);
	switch (m->pic.result) {
	case S15_LOGO_NONE:
		s15_buf_str(&b, "No PNG file on the disk");
		break;
	case S15_LOGO_MANY:
		s15_buf_str(&b, "More than one file: drop one");
		break;
	case S15_LOGO_BIG:
		s15_buf_str(&b, "Too big: ");
		kib(&b, m->pic.size);
		s15_buf_str(&b, ", ");
		kib(&b, m->pic.room);
		s15_buf_str(&b, " free");
		break;
	case S15_LOGO_REFUSED:
	default:
		s15_buf_str(&b, "Not taken: ");
		s15_buf_str(&b, m->pic.why != NULL ? m->pic.why : "unreadable");
		break;
	}
	sline(m, S15_ST_ERROR, b.s);
}

/* A save's or a removal's result, left with 8 alone; the disk withdrawn. */
static void logo_done(struct s15_menu *m, enum s15_store_save r, bool saved)
{
	usb(m, S15_USB_MAIN);
	m->pic.px = NULL;
	enter(m, S15_SCR_LOGO_DONE, "Boot Logo");
	blank(m);
	if (r == S15_STORE_SAVED)
		sline(m, S15_ST_OK, saved ? "Saved: shown from the next start" :
					     "Removed: built-in from the next start");
	else if (r == S15_STORE_UNUSABLE)
		sline(m, S15_ST_ERROR, "Not saved: slot can't keep it now");
	else
		sline(m, S15_ST_ERROR, "Not saved: flash write failed");
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Display");
}

static void logo_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		m->logo_due = false;
		usb(m, S15_USB_MAIN);
		open_display(m);
	} else if (d == 5u && m->logo.state == S15_LOGO_CUSTOM && !knob_click(m, key) &&
		   !m->host_event) {
		draw_logo(m, true);
		hold_begin(m, S15_ARM_LOGO_REMOVE, key);
	}
}

/* Only a key on the unit saves: never a host's, never a knob click. */
static void logo_view_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		open_logo(m);
	} else if (d == 1u && !knob_click(m, key) && !m->host_event) {
		hold_begin(m, S15_ARM_LOGO_SAVE, key);
		m->changes++;
	}
}

void s15_logo_pixels(const uint16_t *px, const struct s15_draw_ops *d)
{
	for (unsigned r = 0; r < S15_HANDOVER_ROWS; r++) {
		const uint16_t *col = px + (size_t)r * S15_HANDOVER_VISIBLE;
		const uint16_t sx = (uint16_t)(S15_HANDOVER_ROWS - 1u - r);

		for (unsigned c = 0; c < S15_HANDOVER_VISIBLE;) {
			unsigned n = 1;

			while (c + n < S15_HANDOVER_VISIBLE && col[c + n] == col[c])
				n++;
			d->fill(d->ctx, sx, (uint16_t)c, 1, (uint16_t)n, col[c]);
			c += n;
		}
	}
}

/* The view's line over its picture's bottom rows: the sizes and keys, or
 * the hold's time left. */
static void render_logo_view(const struct s15_menu *m, const struct s15_geometry *g,
			     const struct s15_draw_ops *d)
{
	const unsigned y = g->status_y;
	struct s15_buf b;
	unsigned x;

	s15_logo_pixels(m->pic.px, d);
	d->fill(d->ctx, 0, (uint16_t)y, g->width, (uint16_t)(g->height - y), S15_BLACK);
	s15_buf_init(&b);
	if (m->armed == S15_ARM_LOGO_SAVE) {
		s15_buf_str(&b, "Saving in ");
		s15_buf_dec(&b, m->arm_left);
		s15_buf_str(&b, " s: release to cancel");
	} else {
		kib(&b, m->pic.size);
		s15_buf_str(&b, " of ");
		kib(&b, m->pic.room);
		s15_buf_str(&b, "  1 Save (hold to select)  8 Cancel");
	}
	x = (g->width - (unsigned)b.n * g->glyph_w) / 2u;
	d->text(d->ctx, (uint16_t)x, (uint16_t)s15_status_text_y(g), b.s, b.n, S15_TEXT, S15_BLACK);
}

static void logo_tick(struct s15_menu *m, uint32_t now_ms)
{
	if (m->logo_due && m->screen == S15_SCR_LOGO && m->armed == S15_ARM_NONE &&
	    (int32_t)(now_ms - m->logo_due_ms) >= 0) {
		m->logo_due = false;
		logo_read(m);
	}
}

/* S-15.209: the Power item, with power-settings and a PSoC that keeps them */
static bool has_power(const struct s15_menu *m)
{
	return wb_has(m->dev, WB_F_POWER_SETTINGS) && m->env->power_set != NULL &&
	       m->env->power_ready != NULL && m->env->power_ready(m->env->ctx);
}

/* S-15.170: the items, with a blank row above 8 while they leave room for
 * one line under them */
static void draw_settings(struct s15_menu *m)
{
	const unsigned items = 4u + (has_power(m) ? 1u : 0u) +
			       (wb_has(m->dev, WB_F_MTP_TWO_ITEMS) ? 1u : 0u) +
			       (m->env->settings_save != NULL ? 1u : 0u);

	enter(m, S15_SCR_SETTINGS, "Settings");
	blank(m);
	sline(m, S15_ST_ITEM, m->dev_mode ? "1 Developer mode\tOn" :
					    "1 Developer mode\tOff");
	option_item(m);
	sline(m, S15_ST_ITEM, "3 Display");
	if (has_power(m))                                  /* S-15.209 */
		sline(m, S15_ST_ITEM, "4 Power");
	if (wb_has(m->dev, WB_F_MTP_TWO_ITEMS))     /* S-15.174, S-15.196 */
		sline(m, S15_ST_ITEM, m->mtp_macos ? "5 MTP target\tmacOS" :
						      "5 MTP target\tWindows");
	if (m->env->settings_save != NULL)                 /* S-15.175 */
		sline(m, S15_ST_ITEM, m->start_menu ? "6 Start in boot menu\tOn" :
						       "6 Start in boot menu\tOff");
	/* S-15.207: a trusted session says so, in red; S-15.202: so does a
	 * session with no hold */
	if (m->host_link && m->host_trusted)
		sline(m, S15_ST_ITEM_ON, s15_host_link_trusted);
	else if (m->host_link && m->dev_mode && m->host_no_hold)
		sline(m, S15_ST_ITEM_ON, s15_host_link_no_hold);
	else
		sline(m, S15_ST_ITEM, m->host_link ? "7 Host link\tOn" : "7 Host link\tOff");
	if (items < 7u)
		blank(m);
	sline(m, S15_ST_BACK, "8 Back to Main Menu");
}

#define SETTING(f) offsetof(struct s15_settings, f)
_Static_assert(sizeof(struct s15_settings) == SETTING(nav) + 1u && SETTING(nav) == 10u,
	       "eleven settings of one byte each");

/* S-15.172, S-15.193: the settings saved in the running slot's settings
 * sector, by a key on the unit alone, with the one setting that key changed:
 * m->saved holds the rest, so a setting changed by a host is not saved along
 * with it. `at` is the setting's offset; each is one byte. A setting changed
 * by a host's key, or one that cannot be saved, lasts for this start; one line
 * says so. Start in boot menu is read only at a start, so its item shows what
 * a start reads after the save. */
static void settings_changed(struct s15_menu *m, size_t at)
{
	struct s15_settings s, now;
	enum s15_store_save r = S15_STORE_SAVED;

	if (m->env->settings_save != NULL && !m->host_event) {
		s.dev_mode = m->dev_mode;
		s.scheme = m->scheme;
		s.mtp_macos = m->mtp_macos;
		s.start_menu = m->start_menu;
		s.host_link = m->host_link;
		s.key_set = m->key_set;	/* the board keeps the key itself (S-02.114) */
		s.power_confirm = m->power_confirm;
		s.auto_off = m->auto_off;
		s.text_size = m->text_size;
		s.compact = m->compact;
		s.nav = m->nav;
		((uint8_t *)&m->saved)[at] = ((const uint8_t *)&s)[at];
		m->saved.key_set = m->key_set;
		now = m->saved;
		r = m->env->settings_save(m->env->ctx, &m->saved, &now);
		m->saved.start_menu = m->start_menu = now.start_menu;
	}
	if (m->screen == S15_SCR_DISPLAY)
		open_display(m);
	else if (m->screen == S15_SCR_POWER)
		open_power(m);
	else
		draw_settings(m);
	if (m->host_event)
		sline(m, S15_ST_WARN, s15_settings_host);
	else if (m->env->settings_save == NULL)
		sline(m, S15_ST_WARN, s15_settings_this_start);
	else if (r == S15_STORE_FAILED)
		sline(m, S15_ST_WARN, s15_settings_failed);
	else if (r == S15_STORE_UNUSABLE)
		sline(m, S15_ST_WARN, s15_settings_unusable);
}

static void settings_key(struct s15_menu *m, unsigned key)
{
	switch (s15_digit(m->dev, key)) {
	case 1:
		m->dev_mode = !m->dev_mode;
		/* S-15.202: the item is Developer mode's; off with it */
		if (!m->dev_mode)
			m->host_no_hold = false;
		settings_changed(m, SETTING(dev_mode));
		break;
	case 2:
		/* S-10c.127: never from a host, Protected writes */
		if (!m->host_event)
			option_key(m);      /* S-15.140 */
		break;
	case 3:
		open_display(m);
		break;
	case 4:
		/* S-15.209: not from the white knob, which gives digit 4 too */
		if (has_power(m) && key != m->dev->keys.confirm)
			open_power(m);
		break;
	case 5:
		/* S-15.196: no MTP target without mtp-two-items */
		if (wb_has(m->dev, WB_F_MTP_TWO_ITEMS))
			opt_step(m, S15_OPT_MTP);
		break;
	case 6:
		/* S-15.193: a host's key leaves Start in boot menu as it is */
		if (m->env->settings_save != NULL && !m->host_event) {
			m->start_menu = !m->start_menu;
			settings_changed(m, SETTING(start_menu));
		}
		break;
	case 7:
		/* S-15.176: the Host link setting, saved as the others are */
		m->host_link = !m->host_link;
		settings_changed(m, SETTING(host_link));
		break;
	case 8:
		open_main(m);
		break;
	default:
		break;
	}
}

/* ---- the display: the look and the boot logo ------------------------ */

/*
 * The settings with a list of choices: each choice's name and the value the
 * setting holds for it, in the order a key steps through them, round and
 * round. The names of the color schemes are gfx.c's, by the value.
 */
struct choice {
	const char *name;
	uint8_t value;
};

/* S-15.223 */
static const struct choice nav_choices[] = {
	{ "Tabs", UI_NAV_TABS },
	{ "Buttons", UI_NAV_BUTTONS },
	{ "Pages", UI_NAV_PAGES },
	{ "One knob", UI_NAV_KNOB },
	{ "Unfold", UI_NAV_UNFOLD },
};
/* S-15.221 */
static const struct choice spacing_choices[] = { { "Normal", 0u }, { "Compact", 1u } };
/* S-15.220 */
static const struct choice size_choices[] = {
	{ "Small", UI_SIZE_SMALL },
	{ "Normal", UI_SIZE_NORMAL },
	{ "Large", UI_SIZE_LARGE },
};
/* S-15.211: Auto-off's minutes, 0 off */
static const struct choice auto_off_choices[] = {
	{ "Off", 0u }, { "15 min", 15u }, { "30 min", 30u }, { "1 hour", 60u },
};
/* S-15.174 */
static const struct choice mtp_choices[] = { { "macOS", 1u }, { "Windows", 0u } };

#define CHOICES(t) { t, sizeof(t) / sizeof((t)[0]) }

static const struct {
	const struct choice *c;
	size_t n;
} options[S15_OPT_COUNT] = {
	[S15_OPT_NAV] = CHOICES(nav_choices),
	[S15_OPT_SPACING] = CHOICES(spacing_choices),
	[S15_OPT_SIZE] = CHOICES(size_choices),
	[S15_OPT_AUTO_OFF] = CHOICES(auto_off_choices),
	[S15_OPT_MTP] = CHOICES(mtp_choices),
};

unsigned s15_menu_opt_count(enum s15_opt o)
{
	return o == S15_OPT_SCHEME ? (unsigned)UI_SCHEME_COUNT :
	       (unsigned)o < S15_OPT_COUNT ? (unsigned)options[o].n : 0u;
}

const char *s15_menu_opt_name(enum s15_opt o, unsigned i)
{
	if (i >= s15_menu_opt_count(o))
		return "";
	return o == S15_OPT_SCHEME ? ui_scheme_name((enum ui_scheme)i) : options[o].c[i].name;
}

/* The value o's setting holds. */
static uint8_t opt_value(const struct s15_menu *m, enum s15_opt o)
{
	switch (o) {
	case S15_OPT_NAV: return m->nav;
	case S15_OPT_SCHEME: return m->scheme;
	case S15_OPT_SPACING: return m->compact ? 1u : 0u;
	case S15_OPT_SIZE: return m->text_size;
	case S15_OPT_AUTO_OFF: return m->auto_off;
	case S15_OPT_MTP: return m->mtp_macos ? 1u : 0u;
	case S15_OPT_COUNT:
	default: return 0u;
	}
}

/* The choice in force; one past the last for a value that is none. */
static unsigned opt_at(const struct s15_menu *m, enum s15_opt o)
{
	const uint8_t v = opt_value(m, o);
	const unsigned n = s15_menu_opt_count(o);

	for (unsigned i = 0; i < n; i++)
		if ((o == S15_OPT_SCHEME ? i : options[o].c[i].value) == v)
			return i;
	return n;
}

unsigned s15_menu_opt(const struct s15_menu *m, enum s15_opt o)
{
	const unsigned i = opt_at(m, o);

	return i < s15_menu_opt_count(o) ? i : 0u;
}

/* o's setting at its choice i, taken into force and saved. */
static void opt_put(struct s15_menu *m, enum s15_opt o, unsigned i)
{
	const uint8_t v = o == S15_OPT_SCHEME ? (uint8_t)i : options[o].c[i].value;
	size_t at;

	switch (o) {
	case S15_OPT_NAV: m->nav = v; at = SETTING(nav); break;
	case S15_OPT_SCHEME: m->scheme = v; at = SETTING(scheme); break;
	case S15_OPT_SPACING: m->compact = v != 0u; at = SETTING(compact); break;
	case S15_OPT_SIZE: m->text_size = v; at = SETTING(text_size); break;
	case S15_OPT_AUTO_OFF: m->auto_off = v; at = SETTING(auto_off); break;
	case S15_OPT_MTP: m->mtp_macos = v != 0u; at = SETTING(mtp_macos); break;
	case S15_OPT_COUNT:
	default: return;
	}
	m->changes++;   /* a look's change moves or colors every pixel */
	if (o == S15_OPT_AUTO_OFF)
		power_changed(m, at);
	else
		settings_changed(m, at);
}

/* The next choice after the one in force, round again after the last; the
 * first after a value that is none. */
static void opt_step(struct s15_menu *m, enum s15_opt o)
{
	const unsigned i = opt_at(m, o) + 1u;

	opt_put(m, o, i < s15_menu_opt_count(o) ? i : 0u);
}

/* "D Label\t<the choice in force>" */
static void opt_item(struct s15_menu *m, const char *label, enum s15_opt o)
{
	struct s15_buf b;

	s15_buf_init(&b);
	s15_buf_str(&b, label);
	s15_buf_str(&b, "\t");
	s15_buf_str(&b, s15_menu_opt_name(o, s15_menu_opt(m, o)));
	sline(m, S15_ST_ITEM, b.s);
}

/* S-15.177: Settings' 3: the navigation style (S-15.223) on digit 1, the
 * color scheme (S-15.173) on digit 3, set here and saved as Settings' items
 * are, the row spacing (S-15.221) on digit 5, the boot logo's item
 * (S-02.112) on digit 6, the text size (S-15.220) on digit 7; 8 back to
 * Settings. */
static void open_display(struct s15_menu *m)
{
	enter(m, S15_SCR_DISPLAY, "Display");
	blank(m);
	opt_item(m, "1 Navigation", S15_OPT_NAV);
	opt_item(m, "3 Color scheme", S15_OPT_SCHEME);
	opt_item(m, "5 Row spacing", S15_OPT_SPACING);
	logo_item(m);
	opt_item(m, "7 Text size", S15_OPT_SIZE);
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Settings");
}

static void display_key(struct s15_menu *m, unsigned key)
{
	switch (s15_digit(m->dev, key)) {
	case 1:
		opt_step(m, S15_OPT_NAV);
		break;
	case 3:
		opt_step(m, S15_OPT_SCHEME);
		break;
	case 5:
		opt_step(m, S15_OPT_SPACING);
		break;
	case 7:
		opt_step(m, S15_OPT_SIZE);
		break;
	case 6:
		if (m->env->logo_state != NULL && m->logo.state <= S15_LOGO_CUSTOM)
			open_logo(m);
		break;
	case 8:
		draw_settings(m);
		break;
	default:
		break;
	}
}

/* ---- the power settings: S-15.209 - S-15.211 ------------------------- */

/* S-15.209: Settings' 4: Confirm power-on on 1, Auto-off on 2, saved as
 * Settings' items are; 8 back to Settings. */
static void open_power(struct s15_menu *m)
{
	enter(m, S15_SCR_POWER, "Power");
	blank(m);
	/* S-15.210: on, the unit needs a key after the switch: red */
	if (m->power_confirm)
		sline(m, S15_ST_ITEM_ON, "1 Confirm power-on every boot\tOn");
	else
		sline(m, S15_ST_ITEM, "1 Confirm power-on every boot\tOff");
	sline(m, S15_ST_DIM, "   (confirmed with key E5)");
	/* the PSoC's one-shot, whatever the setting */
	sline(m, S15_ST_DIM, "   Holding E5 when turning off will enable");
	sline(m, S15_ST_DIM, "   power-on confirm one time.");
	opt_item(m, "2 Auto power-off", S15_OPT_AUTO_OFF);
	sline(m, S15_ST_DIM, "   Power down after no key activity");
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Settings");
}

/* S-07.089: the values in force to the PSoC, saved or not, then saved */
static void power_changed(struct s15_menu *m, size_t at)
{
	m->env->power_set(m->env->ctx, m->power_confirm, m->auto_off);
	settings_changed(m, at);
}

static void power_key(struct s15_menu *m, unsigned key)
{
	switch (s15_digit(m->dev, key)) {
	case 1:
		m->power_confirm = !m->power_confirm;   /* S-15.210 */
		power_changed(m, SETTING(power_confirm));
		break;
	case 2:
		opt_step(m, S15_OPT_AUTO_OFF);		/* S-15.211 */
		break;
	case 8:
		draw_settings(m);
		break;
	default:
		break;
	}
}

/* ---- the factory reset: S-15.050 - S-15.052 ------------------------- */

/* The restart line's text appended to b (S-15 question 3). */
static void restart_text(const struct s15_menu *m, struct s15_buf *b)
{
	struct s15_buf r;

	s15_restart_line(m->dev, &r);
	s15_buf_str(b, r.s);
}

/* S-02.105: the running slot's settings sector cleared, and the settings
 * at their defaults from here on; a clear that failed says so. */
static void clear_settings(struct s15_menu *m)
{
	struct s15_settings d;

	if (m->env->settings_clear == NULL)
		return;
	switch (m->env->settings_clear(m->env->ctx)) {
	case S15_STORE_SAVED:
		s15_settings_defaults(&d, m->dev);
		m->saved = d;
		if (m->scheme != d.scheme)
			m->changes++;	/* every pixel changes, not only the lines */
		m->dev_mode = d.dev_mode;
		m->host_no_hold = false;	/* S-15.202 */
		m->key_set = false;		/* S-02.114: the record is gone */
		m->scheme = d.scheme;
		m->mtp_macos = d.mtp_macos;
		m->start_menu = d.start_menu;
		m->host_link = d.host_link;
		m->power_confirm = d.power_confirm;
		m->auto_off = d.auto_off;
		if (m->text_size != d.text_size)
			m->changes++;
		m->text_size = d.text_size;
		if (m->compact != d.compact)
			m->changes++;
		m->compact = d.compact;
		if (m->nav != d.nav)
			m->changes++;
		m->nav = d.nav;
		if (has_power(m))	/* S-07.089 */
			m->env->power_set(m->env->ctx, m->power_confirm, m->auto_off);
		break;
	case S15_STORE_FAILED:
		sline(m, S15_ST_WARN, s15_reset_settings_failed);
		break;
	case S15_STORE_UNUSABLE:
	default:
		break;
	}
	/* S-02.112: the reset removes a stored boot logo too, its header erased
	 * under the logo's own rule and range check; a failure is said as the
	 * settings' is and stops nothing. */
	if (m->env->logo_remove != NULL &&
	    m->env->logo_remove(m->env->ctx) == S15_STORE_FAILED)
		sline(m, S15_ST_WARN, s15_reset_logo_failed);
}

/* S-15.052: what the reset removes, device.reset_removes (S-18.030): the
 * S-15 list, or the device's own paths and nothing else. */
static size_t reset_dirs(const struct wb_device *dev, const char *const **dirs)
{
	static const char *const list[] = { "/yaffs2/user", "/yaffs2/logs", DLC };

	if (dev->mem.reset_only != NULL) {
		*dirs = dev->mem.reset_only;
		return dev->mem.reset_only_n;
	}
	*dirs = list;
	return sizeof list / sizeof list[0];
}

/* S-03.073, S-16.014: the OS FAT volume's erase, with fat-region alone */
static void erase_os_fat(struct s15_menu *m)
{
	if (wb_has(m->dev, WB_F_FAT_REGION))
		m->env->erase_os_fat(m->env->ctx);
}

static void factory_reset(struct s15_menu *m)
{
	const char *const *dirs;
	const size_t n = reset_dirs(m->dev, &dirs);
	struct s15_buf b;
	bool ok = true;

	enter(m, S15_SCR_RESULT, "Factory Reset");
	check_files(m);
	line(m, "Removing...");
	if (refused(m) || slave_lost(m)) {
		/* S-12.052: nothing removed or erased on the yaffs2 volume;
		 * S-15.052: the OS FAT volume's erase and the settings' clear
		 * are made all the same. */
		erase_os_fat(m);
		clear_settings(m);
		sline(m, S15_ST_ERROR, slave_lost(m) ? s15_reset_lost :
						       s15_reset_unreadable);
		result_back(m);
		return;
	}
	for (size_t i = 0; i < n; i++)
		ok = m->env->remove_tree(m->env->ctx, dirs[i]) && ok;
	erase_os_fat(m);                                  /* S-16.014 */
	clear_settings(m);
	/* S-15.052: a failed removal does not stop the reset; one line of
	 * required information replaces the OK line. */
	if (ok) {
		s15_buf_init(&b);
		s15_buf_str(&b, "User data removed. ");
		restart_text(m, &b);
		sline(m, S15_ST_OK, b.s);
	} else {
		sline(m, S15_ST_ERROR, s15_reset_incomplete);
	}
	result_back(m);
}

/* ---- the installed OS as a file: S-15.231 --------------------------- */

/* Nothing to save to without the drive. */
static bool can_save_os(struct s15_menu *m)
{
	return m->env->os_save != NULL && has_os_files(m) && !refused(m) && !slave_lost(m);
}

void s15_os_save_progress(struct s15_menu *m, uint32_t done, uint32_t total)
{
	const unsigned p = s15_progress(done, total);
	struct s15_buf b;

	if (!m->os_saving || p == m->osw_p)
		return;
	s15_os_save_row(&b, p);
	if (m->osw_p == ~0u)
		sline(m, S15_ST_STEP_RUN, b.s);
	else
		s15_console_set(&m->con, S15_ST_STEP_RUN, b.s);
	m->osw_p = p;
}

/* Nothing is removed or overwritten, so a press starts it. */
static void save_os(struct s15_menu *m)
{
	struct s15_os_saved r = { false, false, "", S15_OSW_WHY_NONE, 0u, 0u, 0u };
	struct s15_buf b, why;

	enter(m, S15_SCR_RESULT, "Save OS");
	check_files(m);
	line(m, s15_os_save_reading);
	m->busy = m->os_saving = true;
	m->osw_p = ~0u;
	m->env->os_save(m->env->ctx, &r);
	m->busy = m->os_saving = false;
	view(m, "Save OS");
	blank(m);
	if (r.ok) {
		s15_os_saved_row(&b, r.name, r.there);
		sline(m, S15_ST_OK, b.s);
		sline(m, S15_ST_DIM, s15_os_save_listed);
	} else {
		sline(m, S15_ST_ERROR, s15_os_save_failed);
		s15_osw_reason(&why, r.why, r.part, r.value, r.limit);
		if (why.n != 0u) {
			s15_reason_line(&b, why.s);
			sline(m, S15_ST_DIM, b.s);
		}
	}
	result_back(m);
}

/* ---- content packs: S-15.041 - S-15.043 ----------------------------- */

static void read_packs(struct s15_menu *m)
{
	const struct s15_env_ops *e = m->env;
	uint8_t manifest[511];

	m->npacks = 0;
	while (m->npacks < S15_PACKS_MAX &&
	       e->pack_dir(e->ctx, m->npacks, m->dirs[m->npacks])) {
		char name[64];
		size_t n;

		m->dirs[m->npacks][S15_NAME_MAX] = '\0';
		n = e->read_manifest(e->ctx, m->dirs[m->npacks], manifest,
				     sizeof manifest);
		(void)s15_manifest_name(n != 0u ? manifest : NULL, n, name);
		(void)s15_pack_label(name, m->dirs[m->npacks],
				     m->labels[m->npacks]);
		m->npacks++;
	}
}

/* S-15.042: the list; pack `pending` (0: none) held, its hold's row to
 * follow, or `after` rows of the caller's. With none held, the hold line
 * under the packs when it fits. The blank rows go first when they would
 * not fit. */
static void draw_packs(struct s15_menu *m, unsigned pending, unsigned after)
{
	struct s15_buf b;
	const unsigned base = m->npacks + 1u + (pending != 0u ? 1u : after);
	const bool hint = pending == 0u && base + 1u <= S15_ROWS;
	const unsigned need = base + (hint ? 1u : 0u);

	enter(m, S15_SCR_PACKS, "Content Packs");
	m->pending = pending;
	if (need + 2u <= S15_ROWS)
		blank(m);
	for (unsigned i = 0; i < m->npacks; i++) {
		if (pending == i + 1u) {
			held_item(m, i + 1u, m->labels[i]);
			continue;
		}
		s15_buf_init(&b);
		s15_buf_dec(&b, i + 1u);
		s15_buf_str(&b, " ");
		s15_buf_str(&b, m->labels[i]);
		sline(m, S15_ST_ITEM, b.s);
	}
	if (hint)
		sline(m, S15_ST_DIM, s15_hold_line);
	if (need + 1u <= S15_ROWS)
		blank(m);
	sline(m, S15_ST_BACK, "8 Back to System");
}

/* The list, or the system menu again without item 3. */
static void open_packs(struct s15_menu *m)
{
	read_packs(m);
	if (m->npacks == 0u) {
		m->packs_item = false;
		draw_system(m, 0u);
		return;
	}
	draw_packs(m, 0, 0);
}

/* S-15.043 */
static void remove_pack(struct s15_menu *m, unsigned n)
{
	char path[sizeof DLC + S15_NAME_MAX + 1u];
	char label[64];
	struct s15_buf b;
	bool ok;

	for (size_t i = 0; i < sizeof label; i++)
		label[i] = m->labels[n - 1u][i];
	view(m, "Content Packs");
	check_files(m);
	s15_buf_init(&b);
	s15_buf_str(&b, "Removing ");
	s15_buf_str(&b, label);
	s15_buf_str(&b, "...");
	line(m, b.s);
	ok = path_join(path, sizeof path, DLC, m->dirs[n - 1u]) &&
	     m->env->remove_tree(m->env->ctx, path);
	if (!ok) {
		/* S-15.043: the list drawn again, then the line after it. */
		read_packs(m);
		if (m->npacks == 0u) {
			m->packs_item = false;
			draw_system(m, 0u);
		} else {
			draw_packs(m, 0, 1);
		}
		s15_pack_failed_line(&b, label);
		sline(m, S15_ST_ERROR, b.s);
		return;
	}
	s15_buf_init(&b);
	s15_buf_str(&b, label);
	s15_buf_str(&b, " removed.");
	sline(m, S15_ST_OK, b.s);
	read_packs(m);
	if (m->npacks != 0u) {
		draw_packs(m, 0, 0);
		return;
	}
	(void)m->env->remove_tree(m->env->ctx, DLC);
	sline(m, S15_ST_OK, "All packs removed.");
	s15_restart_line(m->dev, &b);
	line(m, b.s);
	m->packs_item = false;
	result_back(m);
}

/* S-15.042: a pack's digit starts the hold of its removal. */
static void packs_key(struct s15_menu *m, unsigned key)
{
	unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		m->packs_item = true;     /* S-15.042: drawn again, not opened */
		draw_system(m, 0u);
		return;
	}
	if (d < 1u || d > 7u || d > m->npacks || knob_click(m, key))
		return;
	draw_packs(m, d, 0);
	hold_begin(m, S15_ARM_PACK, key);
}

/* ---- the OS files: S-15.203 - S-15.205 ------------------------------ */

#define OS_NAME_ROW 36u		/* a name's characters on a list row */
#define OS_NAME_LINE 50u	/* and on a line of its own */

static void read_os_files(struct s15_menu *m)
{
	s15_os_files_init(&m->osf);
	m->osf_read = !refused(m) && !slave_lost(m) &&
		      m->env->os_files(m->env->ctx, &m->osf);
	if (!m->osf_read)
		s15_os_files_init(&m->osf);
}

/* S-15.203: the list, one row a file with its size, on digits 1 to 7; an
 * empty list says how files get there; a list that can't be read says
 * so. The blank rows go first when they would not fit. */
static void draw_os_files(struct s15_menu *m)
{
	struct s15_buf b, name, size;
	const unsigned n = m->osf.n;

	enter(m, S15_SCR_OS_FILES, "OS Files");
	if (!m->osf_read || n == 0u) {
		blank(m);
		if (!m->osf_read) {
			sline(m, S15_ST_ERROR, s15_os_files_unread);
			if (slave_lost(m))
				sline(m, S15_ST_WARN, s15_drive_lost);
		} else {
			line(m, m->osf.more != 0u ? s15_os_files_long : s15_os_files_none);
			sline(m, S15_ST_DIM, s15_os_files_how);
		}
		blank(m);
		sline(m, S15_ST_BACK, "8 Back to Main Menu");
		return;
	}
	if (m->osf.more != 0u) {
		s15_buf_init(&b);
		s15_buf_str(&b, "/os: the first ");
		s15_buf_dec(&b, n);
		s15_buf_str(&b, " of ");
		s15_buf_dec(&b, n + m->osf.more);
		sline(m, S15_ST_DIM, b.s);
	} else {
		sline(m, S15_ST_DIM, s15_os_files_where);
	}
	if (n + 3u <= S15_ROWS)
		blank(m);
	for (unsigned i = 0; i < n; i++) {
		s15_name_text(&name, m->osf.name[i], OS_NAME_ROW);
		s15_size_text(&size, m->osf.size[i]);
		s15_buf_init(&b);
		s15_buf_dec(&b, i + 1u);
		s15_buf_str(&b, " ");
		s15_buf_str(&b, name.s);
		s15_buf_str(&b, "\t");
		s15_buf_str(&b, size.s);
		sline(m, S15_ST_ITEM, b.s);
	}
	if (n + 4u <= S15_ROWS)
		blank(m);
	sline(m, S15_ST_BACK, "8 Back to Main Menu");
}

static void open_os_files(struct s15_menu *m)
{
	m->osf_main = false;
	read_os_files(m);
	draw_os_files(m);
}

/* Where an OS file's screens go back to: the list, or the main screen it
 * was opened from. */
static void os_files_back(struct s15_menu *m)
{
	if (m->osf_main) {
		m->osf_main = false;
		open_main(m);
	} else {
		open_os_files(m);
	}
}

static const char *os_back_row(const struct s15_menu *m)
{
	return m->osf_main ? "8 Back to Main Menu" : "8 Back to OS Files";
}

/* The file shown, its name as a line shows it. */
static void os_name(const struct s15_menu *m, struct s15_buf *out)
{
	s15_name_text(out, m->osf.name[m->osf_at], OS_NAME_LINE);
}

/* S-15.204: the file and its three actions; install and remove are
 * confirmed by their own keys held (S-15.015), armed the one held, its
 * hold's row to follow. after: rows the caller adds under it. */
static void draw_os_file(struct s15_menu *m, unsigned armed, unsigned after)
{
	struct s15_buf b, size;

	enter(m, S15_SCR_OS_FILE, "OS File");
	if (after == 0u)
		blank(m);
	os_name(m, &b);
	sline(m, S15_ST_HEAD, b.s);
	s15_size_text(&size, m->osf.size[m->osf_at]);
	s15_buf_init(&b);
	s15_buf_str(&b, size.s);
	s15_buf_str(&b, " in /os");
	sline(m, S15_ST_DIM, b.s);
	if (after == 0u)
		blank(m);
	sline(m, S15_ST_ITEM, s15_os_once_item);
	if (armed == 2u)
		held_item(m, 2u, "Install");
	else
		sline(m, S15_ST_ITEM, s15_os_install_item);
	if (armed == 3u)
		held_item(m, 3u, "Remove");
	else
		sline(m, S15_ST_ITEM, s15_os_remove_item);
	if (armed == 0u && after == 0u)
		sline(m, S15_ST_DIM, s15_hold_line);
	sline(m, S15_ST_BACK, os_back_row(m));
}

/* S-15.203: a file's digit opens its screen. */
static void os_files_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		open_main(m);
		return;
	}
	if (d < 1u || d > m->osf.n || !s15_os_file_path(&m->osf, d - 1u, m->osf_path,
							   sizeof m->osf_path))
		return;
	m->osf_at = d - 1u;
	draw_os_file(m, 0u, 0u);
}

/* S-15.204: Install, S-15.094's OS write from the file, which goes into
 * the inactive boot partition and is made active last (S-03.055); 8 then
 * goes back to the list. */
static void os_install(struct s15_menu *m)
{
	m->env->os_file(m->env->ctx, m->osf_path, m->osf_at);
	os_write(m, m->osf_path, m->osf_main ? S15_SCR_MAIN : S15_SCR_OS_FILES);
	m->osf_main = false;
	m->env->os_file(m->env->ctx, NULL, 0u);
}

/* S-15.204: Boot once, S-15.194's restart for this file; when it can't
 * start, its screen again under the reason. */
static void os_boot_once(struct s15_menu *m)
{
	struct s15_buf name, why, b;

	os_name(m, &name);
	m->env->os_file(m->env->ctx, m->osf_path, m->osf_at);
	if (os_once_from(m, name.s, &why))
		return;		/* the restart is under way */
	m->env->os_file(m->env->ctx, NULL, 0u);
	draw_os_file(m, 0u, 2u);
	s15_buf_init(&b);
	s15_buf_str(&b, name.s);
	s15_buf_str(&b, " was not started");
	sline(m, S15_ST_ERROR, b.s);
	s15_reason_line(&b, why.s);
	sline(m, S15_ST_DIM, b.s);
}

/* S-15.205: the removal, the scan before a write first (S-15.191); its
 * result is a view of its own, left with 8 alone. */
static void os_remove(struct s15_menu *m)
{
	struct s15_buf name, b;
	bool ok;

	os_name(m, &name);
	enter(m, S15_SCR_OS_DONE, "OS Files");
	check_files(m);
	s15_buf_init(&b);
	s15_buf_str(&b, "Removing ");
	s15_buf_str(&b, name.s);
	s15_buf_str(&b, "...");
	line(m, b.s);
	ok = m->env->remove_tree(m->env->ctx, m->osf_path);
	view(m, "OS Files");
	blank(m);
	s15_buf_init(&b);
	s15_buf_str(&b, name.s);
	s15_buf_str(&b, ok ? " removed." : " not removed.");
	sline(m, ok ? S15_ST_OK : S15_ST_ERROR, b.s);
	sline(m, S15_ST_DIM, s15_os_kept);
	blank(m);
	sline(m, S15_ST_BACK, os_back_row(m));
}

/* S-15.204: 1 restarts at once, 2 and 3 start their holds, 8 goes back. */
static void os_file_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		os_files_back(m);
	} else if (d == 1u) {
		os_boot_once(m);
	} else if ((d == 2u || d == 3u) && !knob_click(m, key) && !m->host_event) {
		draw_os_file(m, d, 0u);
		hold_begin(m, d == 2u ? S15_ARM_OS_INSTALL : S15_ARM_OS_REMOVE, key);
	}
}

/* ---- the Info screen and its second page: S-15.081, S-15.082 -------- */

/* A value of a Device Info row; a tab in it (a serial the host set,
 * S-10c.056) would move the next column, so it shows as '?'. */
static void info_value(struct s15_buf *b, const char *v)
{
	for (size_t i = 0; v != NULL && v[i] != '\0'; i++)
		s15_buf_strn(b, v[i] == '\t' ? "?" : &v[i], 1);
}

/* A Device Info row: "Key\tValue" or "Key\tValue\tKey\tValue". */
static void info_row(struct s15_menu *m, const char *k1, const char *v1,
		     const char *k2, const char *v2)
{
	struct s15_buf b;

	s15_buf_init(&b);
	s15_buf_str(&b, k1);
	s15_buf_str(&b, "\t");
	info_value(&b, v1);
	if (k2 != NULL) {
		s15_buf_str(&b, "\t");
		s15_buf_str(&b, k2);
		s15_buf_str(&b, "\t");
		info_value(&b, v2);
	}
	sline(m, S15_ST_KV, b.s);
}

/* The start log's fill: entries used of S15_LOG_ENTRIES, or its state. */
static void log_fill(struct s15_buf *v, const struct s15_boot *b)
{
	s15_buf_init(v);
	switch ((enum s15_log)b->start_log) {
	case S15_LOG_OK:
		s15_buf_dec(v, b->start_log_used);
		s15_buf_str(v, " of ");
		s15_buf_dec(v, S15_LOG_ENTRIES);
		break;
	case S15_LOG_FULL:
		s15_buf_str(v, "Full");
		break;
	case S15_LOG_ODD:
		s15_buf_str(v, "Not valid");
		break;
	case S15_LOG_NONE:
		s15_buf_str(v, "Not used");
		break;
	case S15_LOG_UNREAD:
	default:
		s15_buf_str(v, "Not read");
		break;
	}
}

/* Serials, then the unit's state on the left, versions on the right;
 * digit 1 opens the second page (S-15.082). */
static void open_info(struct s15_menu *m)
{
	const struct s15_boot *b = m->boot;
	struct s15_buf start;
	/* A slave that answered at the start can stop later in the boot. */
	const enum s15_slave slave = b->slave == S15_SLAVE_OK && slave_lost(m) ?
				     S15_SLAVE_LOST : b->slave;
	const char *dsp2 = slave == S15_SLAVE_NO_OS ? s15_slave_no_os :
			   slave == S15_SLAVE_ABSENT ? s15_slave_absent :
			   slave == S15_SLAVE_NO_START ? s15_slave_no_start :
			   slave == S15_SLAVE_LOST ? s15_slave_lost :
			   "OK";

	enter(m, S15_SCR_INFO, "Device Info");
	info_row(m, "Unit S/N", b->unit_serial, "Firmware", b->os_version);
	info_row(m, "DSP S/N", b->chip_serial, "Blackfin", b->sw_version);
	info_row(m, "Backplane S/N", b->psoc_serial, "Bootloader", b->version);
	info_row(m, "Keys", b->provisioned ? "Provisioned" : "None",
		 "BLE", b->ble_version);
	if (wb_has(m->dev, WB_F_SECOND_CPU))
		info_row(m, "DSP2", dsp2, "Backplane", b->psoc_version);
	else
		info_row(m, "Backplane", b->psoc_version, NULL, NULL);
	/* S-15.163 the failed step; S-18.004 an unidentified device, its n
	 * and c on the second page, which also names it when both apply */
	if (b->start.why != S15_START_OK) {
		s15_start_info(&start, &b->start);
		info_row(m, "OS start", start.s, NULL, NULL);
	} else if (b->dev_how == WB_DEV_UNKNOWN) {
		sline(m, S15_ST_WARN, s15_device_unknown);
	} else {
		blank(m);
	}
	sline(m, S15_ST_ITEM, "1 More");
	sline(m, S15_ST_ITEM, "2 Battery");                /* S-15.208 */
	sline(m, S15_ST_BACK, "8 Back to Main Menu");
}

/* S-15.082: the selected slot's start log, read again as the page opens.
 * The rows below it are free for more of the unit's state. */
static void open_info2(struct s15_menu *m)
{
	const struct s15_boot *b = m->boot;
	struct s15_buf v;

	if (m->env->start_log_read != NULL)
		m->env->start_log_read(m->env->ctx);
	enter(m, S15_SCR_INFO2, "Device Info 2");
	s15_buf_init(&v);
	if ((enum s15_log)b->start_log == S15_LOG_UNREAD) {
		s15_buf_str(&v, "Not read");
	} else {
		s15_buf_str(&v, "Slot ");
		s15_buf_dec(&v, b->start_log_slot + 1u);
	}
	info_row(m, "Start log", v.s, NULL, NULL);
	log_fill(&v, b);
	info_row(m, "Starts logged", v.s, NULL, NULL);
	if ((enum s15_log)b->start_log == S15_LOG_OK) {
		s15_buf_init(&v);
		s15_buf_dec(&v, b->start_log_unfinished);
		s15_buf_str(&v, " at the end");
		info_row(m, "Unfinished", v.s, NULL, NULL);
	}
	if (b->start_log_erase != 0u) {
		s15_buf_init(&v);
		s15_buf_dec(&v, b->start_log_erase);
		s15_buf_str(&v, " used");
		info_row(m, "Erased at", v.s, NULL, NULL);
	}
	if (b->files_way != S15_FILES_NONE) {			/* S-15.192 */
		s15_files_text(&v, b->files_way, b->files_objects);
		info_row(m, "Files", v.s, NULL, NULL);
	}
	if (b->dev_how == WB_DEV_UNKNOWN) {			/* S-18.004 */
		s15_first_stage_text(&v, b->first_stage_n, b->first_stage_c);
		info_row(m, "Device", v.s, NULL, NULL);
	}
	if (m->env->logo_state != NULL) {		/* S-02.110: the boot logo's room */
		m->env->logo_state(m->env->ctx, &m->logo);
		s15_buf_init(&v);
		if (m->logo.state == S15_LOGO_NO_ROOM) {
			s15_buf_str(&v, "No room");
		} else {
			s15_buf_str(&v, m->logo.state == S15_LOGO_CUSTOM ? "Custom, " : "Built-in, ");
			if (m->logo.state == S15_LOGO_CUSTOM) {
				s15_buf_dec(&v, m->logo.stored);
				s15_buf_str(&v, " of ");
			}
			s15_buf_dec(&v, m->logo.room);
			s15_buf_str(&v, m->logo.state == S15_LOGO_CUSTOM ? " bytes" : " bytes free");
		}
		info_row(m, "Boot logo", v.s, NULL, NULL);
	}
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Device Info");
}

/* ---- the Battery page: S-15.208 ------------------------------------ */

static bool battery_gauge(const struct s15_menu *m)
{
	return wb_has(m->dev, WB_F_PMIC_PASS_THROUGH);	/* S-07.088 */
}

/* Opened with nothing read yet: the board reads at once. */
static void open_battery(struct s15_menu *m)
{
	struct s15_buf b[S15_BATTERY_ROWS];
	enum s15_style st[S15_BATTERY_ROWS];
	size_t n;

	enter(m, S15_SCR_BATTERY, "Battery");
	wb_fill((uint8_t *)&m->batt, 0, sizeof m->batt);
	m->batt_opened = true;
	n = s15_battery_lines(&m->batt, battery_gauge(m), b, st);
	for (size_t i = 0; i < n; i++)
		sline(m, st[i], b[i].s);
}

bool s15_menu_battery_shown(const struct s15_menu *m)
{
	return m->screen == S15_SCR_BATTERY;
}

bool s15_menu_battery_opened(struct s15_menu *m)
{
	const bool o = m->batt_opened && m->screen == S15_SCR_BATTERY;

	m->batt_opened = false;
	return o;
}

/* The rows the values changed, in place and not logged (S-15.004). */
void s15_menu_battery(struct s15_menu *m, const struct s15_battery *v)
{
	struct s15_buf b[S15_BATTERY_ROWS];
	enum s15_style st[S15_BATTERY_ROWS];
	size_t n;

	m->batt = *v;
	if (m->screen != S15_SCR_BATTERY)
		return;
	n = s15_battery_lines(&m->batt, battery_gauge(m), b, st);
	for (size_t i = 0; i < n; i++) {
		size_t len;
		const char *row = s15_console_row(&m->con, (unsigned)i, &len);

		if (len != b[i].n || s15_console_row_style(&m->con, (unsigned)i) != st[i] ||
		    !wb_equal((const uint8_t *)row, (const uint8_t *)b[i].s, len))
			s15_console_put(&m->con, (unsigned)i, st[i], b[i].s);
	}
}

/* ---- the system menu and the key test: S-15.060 - S-15.065 ---------- */

/* S-15.060; S-15.050, S-15.061: item 7 or 2 held in place (armed its digit,
 * else 0), its hold's row to follow. */
static void draw_system(struct s15_menu *m, unsigned armed)
{
	const bool save = m->save_item && !slave_lost(m);	/* S-15.231 */

	enter(m, S15_SCR_SYSTEM, "System");
	/* the blank row over the items while nine rows hold it */
	if (!(save && m->packs_item))
		blank(m);
	sline(m, S15_ST_ITEM, "1 Key test");
	named_item(m, 2u, "Reset volume calibration", armed == 2u);
	if (m->packs_item)
		sline(m, S15_ST_ITEM, "3 Remove content packs");
	if (save)
		sline(m, S15_ST_ITEM, s15_os_save_item);
	sline(m, S15_ST_ITEM, "5 Format drive\tErases all: reinstall after");
	if (armed == 7u)
		held_item(m, 7u, "Factory reset");
	else
		sline(m, S15_ST_ITEM, "7 Factory reset\tYour data only");
	if (armed == 0u)
		sline(m, S15_ST_DIM, s15_hold_line);
	/* No pack item then: dir_exists() does not answer. */
	if (slave_lost(m))
		sline(m, S15_ST_WARN, s15_drive_lost);
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Main Menu");
}

/* S-15.060: opening checks content/dlc again; a refused volume has
 * none. */
static void open_system(struct s15_menu *m)
{
	/* the check and the list are content-packs' (S-15.060) */
	m->packs_item = wb_has(m->dev, WB_F_CONTENT_PACKS) &&
			!refused(m) && !slave_lost(m) &&
			m->env->dir_exists(m->env->ctx, DLC);
	m->save_item = can_save_os(m);
	draw_system(m, 0u);
}

/* S-15.061: the request, and its result's view. */
static void reset_volcal(struct s15_menu *m)
{
	m->env->volcal_reset(m->env->ctx);
	view(m, "Volume Calibration");
	blank(m);
	sline(m, S15_ST_OK, "Volume calibration reset.");
	result_back(m);
}

static void keytest_start(struct s15_menu *m)
{
	s15_keytest_start(&m->kt, m->dev);
	m->keytest = true;
	m->changes++;
	m->env->keytest_leds(m->env->ctx, true);
}

/* S-15.064, S-15.065 */
static void keytest_event(struct s15_menu *m, unsigned key, bool down)
{
	m->changes++;
	if (!s15_keytest_event(&m->kt, key, down))
		return;
	m->black_once = true;          /* the screen cleared to black */
	open_system(m);                /* leave() ends the test and its LEDs */
}

static void open_format(struct s15_menu *m);

/* S-15.060, S-15.050 */
static void system_key(struct s15_menu *m, unsigned key)
{
	switch (s15_digit(m->dev, key)) {
	case 1:
		keytest_start(m);
		break;
	case 2:
		/* S-15.061: the unit's own key, as an OS file's holds */
		if (knob_click(m, key) || m->host_event)
			break;
		draw_system(m, 2u);
		hold_begin(m, S15_ARM_VOLCAL, key);
		break;
	case 3:
		if (m->packs_item)
			open_packs(m);
		break;
	case 4:
		/* the unit's own key; the white knob gives digit 4 too */
		if (!knob_click(m, key) && !m->host_event && can_save_os(m))
			save_os(m);
		break;
	case 5:
		open_format(m);
		break;
	case 7:
		/* S-10c.127: never from a host, the factory reset */
		if (m->host_event)
			break;
		draw_system(m, 7u);                   /* S-15.050 */
		hold_begin(m, S15_ARM_RESET, key);
		break;
	case 8:
		open_main(m);
		break;
	default:
		break;
	}
}

/* ---- the format menu: S-15.071 - S-15.073 --------------------------- */

/* S-15.071, S-15.073: the menu, its item held, or offered (the hold
 * line under it), or neither while the format runs. */
static void draw_format(struct s15_menu *m, bool armed, bool offer)
{
	enter(m, S15_SCR_FORMAT, "Format Drive");
	blank(m);
	if (slave_lost(m))
		sline(m, S15_ST_WARN, s15_drive_lost);
	else if (m->refused)
		sline(m, S15_ST_WARN, s15_format_unreadable);
	if (armed || offer) {
		sline(m, S15_ST_HEAD, "Erase the whole internal drive?");
		sline(m, S15_ST_DIM, "Projects, sounds and packs are lost.");
		sline(m, S15_ST_DIM, "The firmware has to be installed again after.");
		if (!slave_lost(m) && !m->refused)
			blank(m);	/* a warning takes its row */
	}
	if (armed)
		held_item(m, 1u, "Format drive");
	else
		sline(m, S15_ST_ITEM, "1 Format drive");
	if (!armed && offer)
		sline(m, S15_ST_DIM, s15_hold_line);
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to System");
}

static void open_format(struct s15_menu *m)
{
	m->refused = refused(m);
	draw_format(m, false, true);
}

/* S-15.072: the mount after the format alone sets the refused state; a
 * failed format shows its error line and the format menu stays current. */
static void run_format(struct s15_menu *m)
{
	bool ok;

	draw_format(m, false, false);
	line(m, "Formatting...");
	ok = m->env->format(m->env->ctx);
	m->refused = refused(m);
	if (!ok) {
		sline(m, S15_ST_ERROR, "Format failed");
		return;
	}
	sline(m, S15_ST_OK, "Done.");
	open_upgrade(m, false);
}

static void format_key(struct s15_menu *m, unsigned key)
{
	/* S-15.071, S-15.016: digit 1 but its knob click (0x06 or 0x0E, not
	 * 0x0A, on the OP-XY) */
	if (s15_digit(m->dev, key) == 1u && !knob_click(m, key)) {
		draw_format(m, true, false);
		hold_begin(m, S15_ARM_FORMAT, key);
	}
	else if (s15_digit(m->dev, key) == 8u)
		open_system(m);
}

/* ---- going back to where a host's action began ------------------------ */

static void draw_factory(struct s15_menu *m, bool armed);

/* The screen a host's approval or job came over, drawn again; the developer
 * menu only while developer mode is on. */
static void redraw(struct s15_menu *m, enum s15_screen s)
{
	if (s == S15_SCR_SETTINGS)
		draw_settings(m);
	else if (s == S15_SCR_DISPLAY)
		open_display(m);
	else if (s == S15_SCR_POWER)
		open_power(m);
	else if (s == S15_SCR_SYSTEM)
		draw_system(m, 0u);
	else if (s == S15_SCR_INFO)
		open_info(m);
	else if (s == S15_SCR_INFO2)
		open_info2(m);
	else if (s == S15_SCR_BATTERY)
		open_battery(m);
	else if (s == S15_SCR_FACTORY && m->dev_mode)
		draw_factory(m, false);
	else if (s == S15_SCR_OS_FILES && has_os_files(m))
		open_os_files(m);
	else
		draw_main(m);
}

/* Where a host's job goes back to: the screen shown, when redraw() knows it. */
static enum s15_screen back_of(const struct s15_menu *m)
{
	const enum s15_screen s = m->screen;

	if (s == S15_SCR_FACTORY)
		return m->mtp == S15_MTP_OFF && m->osw == S15_OSW_VIEW_NONE ? s : S15_SCR_MAIN;
	return s == S15_SCR_SETTINGS || s == S15_SCR_DISPLAY || s == S15_SCR_POWER ||
	       s == S15_SCR_SYSTEM || s == S15_SCR_INFO || s == S15_SCR_INFO2 ||
	       s == S15_SCR_BATTERY ? s : S15_SCR_MAIN;
}

static const char *back_title(enum s15_screen s)
{
	return s == S15_SCR_SETTINGS ? "Settings" : s == S15_SCR_DISPLAY ? "Display" :
	       s == S15_SCR_POWER ? "Power" : s == S15_SCR_SYSTEM ? "System" :
	       s == S15_SCR_INFO ? "Device Info" : s == S15_SCR_INFO2 ? "Device Info 2" :
	       s == S15_SCR_BATTERY ? "Battery" :
	       s == S15_SCR_FACTORY ? "Developer" : s == S15_SCR_OS_FILES ? "OS Files" :
	       "Main Menu";
}

/* A host's file as the drive shows it, "/yaffs2" left off, its tail kept
 * when the line would be too long. */
static void osw_name_of(struct s15_menu *m, const char *path)
{
	static const char drive[] = "/yaffs2/";
	const size_t max = sizeof m->osw_name - 1u;
	size_t n, k = 0;

	if (wb_equal((const uint8_t *)path, (const uint8_t *)drive, sizeof drive - 1u))
		path += sizeof drive - 2u;	/* the "/" kept */
	n = wb_strlen(path);
	if (n > max) {
		m->osw_name[k++] = '.';
		m->osw_name[k++] = '.';
		m->osw_name[k++] = '.';
		path += n - (max - 3u);
		n = max - 3u;
	}
	wb_copy((uint8_t *)m->osw_name + k, (const uint8_t *)path, n);
	m->osw_name[k + n] = '\0';
}

/* A host's OS write names its own file: its read step's row is
 * "Read file", not "Read /os.ldr". */
static void osw_host_row(const struct s15_menu *m, struct s15_buf *b)
{
	struct s15_buf r;
	const char *tab = b->s;

	while (*tab != '\0' && *tab != '\t')
		tab++;
	if (!m->osw_host || m->osw_step != (int)S15_OSW_STEP_READ || *tab == '\0')
		return;
	s15_buf_init(&r);
	s15_buf_str(&r, "Read file");
	s15_buf_str(&r, tab);
	*b = r;
}

/* ---- the factory menu: S-15.092 - S-15.095 -------------------------- */

/* The items keep their digits; digit 1 is no item. Armed: item 5 held in
 * place, its hold's row to follow. */
static void draw_factory(struct s15_menu *m, bool armed)
{
	enter(m, S15_SCR_FACTORY, "Developer");
	blank(m);
	if (!wb_has(m->dev, WB_F_MTP_TWO_ITEMS))     /* S-15.196 */
		sline(m, S15_ST_ITEM, s15_mtp_item_shift);
	else
		sline(m, S15_ST_ITEM, m->mtp_macos ? "2 MTP file transfer\tmacOS" :
						      "2 MTP file transfer\tWindows");
	sline(m, S15_ST_ITEM, s15_once_item);
	/* S-15.202: this start's approval with no hold, in red while on */
	if (m->host_no_hold)
		sline(m, S15_ST_ITEM_ON, s15_no_hold_item_on);
	else
		sline(m, S15_ST_ITEM, s15_no_hold_item_off);
	named_item(m, 5u, "Write /os.ldr to boot partition", armed);
	sline(m, S15_ST_ITEM, s15_restart_item);
	/* S-15.206: with the item, no blank row above the way back, so that
	 * a two-line reason under the screen leaves every item shown */
	if (m->env->key_save != NULL)
		sline(m, S15_ST_ITEM, m->key_set ? s15_key_item_set : s15_key_item_none);
	else
		blank(m);
	sline(m, S15_ST_BACK, "8 Back to Main Menu");
}

static void open_factory(struct s15_menu *m)
{
	m->mtp = S15_MTP_OFF;
	m->busy = false;
	draw_factory(m, false);
}

/* S-15.093 */
static void mtp_on(struct s15_menu *m, enum s15_mtp mtp)
{
	m->mtp = mtp;
	check_files_on(m, S15_SCR_FACTORY, "MTP File Transfer");	/* before the drive */
	usb(m, mtp == S15_MTP_VENDOR ? S15_USB_MTP_VENDOR : S15_USB_MTP);
	enter(m, S15_SCR_FACTORY, "MTP File Transfer");
	blank(m);
	line(m, "Drive shared over USB.");
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Developer");
}

/* S-15.094: a step's row, appended (and logged) with its label alone. */
void s15_osw_step(struct s15_menu *m, enum s15_osw_step step)
{
	if (m->osw != S15_OSW_VIEW_RUNNING || (unsigned)step >= S15_OSW_STEP_COUNT)
		return;
	sline(m, S15_ST_STEP_RUN, step == S15_OSW_STEP_READ && m->osw_host ?
				  "Read file" : s15_osw_label(step));
	m->osw_step = (int)step;
	m->osw_p = ~0u;
}

/* S-15.094: replaced only when p changes; not logged. */
void s15_osw_progress(struct s15_menu *m, uint32_t done, uint32_t total)
{
	struct s15_buf b;
	unsigned p = s15_progress(done, total);

	if (m->osw != S15_OSW_VIEW_RUNNING || m->osw_step < 0 || p == m->osw_p)
		return;
	m->osw_p = p;
	s15_osw_progress_row(&b, (enum s15_osw_step)m->osw_step, p);
	osw_host_row(m, &b);
	s15_console_set(&m->con, S15_ST_STEP_RUN, b.s);
}

void s15_osw_done(struct s15_menu *m, uint32_t a, uint32_t b)
{
	struct s15_buf row;

	if (m->osw != S15_OSW_VIEW_RUNNING || m->osw_step < 0)
		return;
	s15_osw_done_row(&row, (enum s15_osw_step)m->osw_step, a, b);
	osw_host_row(m, &row);
	s15_console_set(&m->con, S15_ST_STEP_OK, row.s);
	m->osw_step = -1;
}

/* S-15.094: the outcome's lines under the steps, after a success the
 * restart, then the back line. */
static void osw_outcome(struct s15_menu *m, const struct s15_osw_end *e)
{
	struct s15_buf b, why;
	enum s15_style st;

	if (e->result == S15_OSW_OK) {
		sline(m, S15_ST_OK, s15_osw_written);
	} else {
		if (m->osw_step >= 0) {
			s15_osw_failed_row(&b, (enum s15_osw_step)m->osw_step);
			osw_host_row(m, &b);
			s15_console_set(&m->con, S15_ST_STEP_FAIL, b.s);
		}
		if (e->result == S15_OSW_UNREADABLE && m->osw_host) {
			s15_buf_init(&b);
			s15_buf_str(&b, "Can't read ");
			s15_buf_str(&b, m->osw_name);
			sline(m, S15_ST_ERROR, b.s);
		} else {
			sline(m, S15_ST_ERROR, e->result == S15_OSW_UNREADABLE ?
					       s15_os_ldr_unreadable : s15_os_write_failed);
		}
		if (e->why != S15_OSW_WHY_NONE) {
			if (m->osw_host && e->result == S15_OSW_UNREADABLE)
				s15_file_reason(&why, e->why, e->value, e->limit);
			else
				s15_osw_reason(&why, e->why, e->part, e->value, e->limit);
			s15_reason_line(&b, why.s);
			sline(m, S15_ST_DIM, b.s);
		}
		s15_osw_emmc_line(&b, &st, e->emmc, e->target);
		sline(m, st, b.s);
	}
	if (e->select0_failed)
		sline(m, S15_ST_WARN, s15_osw_select0_failed);
	m->osw_step = -1;
	/* S-15.190: a success offers the restart into the OS */
	if (e->result == S15_OSW_OK)
		sline(m, S15_ST_ITEM, s15_restart_item);
	if (m->osw_host) {
		s15_buf_init(&b);
		s15_buf_str(&b, "8 Back to ");
		s15_buf_str(&b, back_title(m->osw_back));
		sline(m, S15_ST_BACK, b.s);
	} else {
		sline(m, S15_ST_BACK, s15_osw_back);
	}
}

/* S-15.094, S-16.123: busy only while the write runs; the screen then
 * waits for digit 8, or digit 6 (restart) after a success. */
static void os_write(struct s15_menu *m, const char *host_name, enum s15_screen back)
{
	struct s15_osw_end e = { S15_OSW_FAILED, S15_OSW_WHY_NONE,
				 S15_OSW_EMMC_UNTOUCHED, 0, 0, 0, 0, false };
	struct s15_buf b;

	m->busy = true;
	enter(m, S15_SCR_FACTORY, "Write OS");
	m->osw = S15_OSW_VIEW_RUNNING;
	m->osw_step = -1;
	m->osw_host = host_name != NULL;
	m->osw_back = back;
	if (m->osw_host) {
		osw_name_of(m, host_name);
		s15_buf_init(&b);
		s15_buf_str(&b, "Looking for ");
		s15_buf_str(&b, m->osw_name);
		s15_buf_str(&b, "...");
		line(m, b.s);
	} else {
		line(m, "Looking for /os.ldr...");
	}
	m->env->os_write(m->env->ctx, &e);
	m->osw_end = e;
	osw_outcome(m, &e);
	m->osw_written = e.result == S15_OSW_OK;
	m->osw = S15_OSW_VIEW_DONE;
	m->busy = false;
}

/* S-15.095: the line is on the panel before the shutdown begins (the
 * board's reset_w7 sends the frame first), so the seconds until the unit
 * comes back do not look like a key that did nothing. */
static void restart(struct s15_menu *m)
{
	sline(m, S15_ST_WARN, s15_restarting);
	m->env->reset_w7(m->env->ctx);
}

/* S-15.204: /os read again still has the file shown at its place, which is
 * all the next start knows of it (S-04.072, S-05.044). */
static bool os_place_same(struct s15_menu *m)
{
	const char *const name = m->osf.name[m->osf_at];
	struct s15_os_files now;

	s15_os_files_init(&now);
	return m->env->os_files(m->env->ctx, &now) && m->osf_at < now.n &&
	       wb_equal((const uint8_t *)name, (const uint8_t *)now.name[m->osf_at],
			wb_strlen(name) + 1u);
}

/* S-15.194: the check, then the restart into a start from the file (name
 * NULL: /yaffs2/os.ldr; S-15.204: an OS file's), its line under the screen
 * shown; from then on no key acts. False when it does not start, *why
 * then the reason for s15_reason_line(). */
static bool os_once_from(struct s15_menu *m, const char *name, struct s15_buf *why)
{
	struct s15_os_file file = { S15_OSW_WHY_NONE, 0, 0 };
	struct s15_buf b;
	enum s15_once r;

	if (m->env->os_once_check == NULL || m->env->os_once == NULL)
		r = S15_ONCE_DISABLED;
	else
		r = m->env->os_once_check(m->env->ctx, &file);
	if (r == S15_ONCE_STARTED && name != NULL && !os_place_same(m)) {
		r = S15_ONCE_FILE;
		file.why = S15_OSW_WHY_MOVED;
	}
	if (r == S15_ONCE_STARTED) {
		/* the line under the screen that was showing, whole on the
		 * panel before the shutdown begins */
		leave(m);
		m->screen = S15_SCR_STARTING;
		m->changes++;
		if (name == NULL) {
			sline(m, S15_ST_WARN, s15_once_restarting);
		} else {
			s15_buf_init(&b);
			s15_buf_str(&b, "Restarting into ");
			s15_buf_str(&b, name);
			s15_buf_str(&b, " once");
			sline(m, S15_ST_WARN, b.s);
		}
		m->env->os_once(m->env->ctx);
		return true;
	}
	if (name != NULL && r == S15_ONCE_FILE)
		s15_file_reason(why, file.why, file.value, file.limit);
	else
		s15_once_reason(why, r, &file);
	return false;
}

/* S-15.194: the restart into a start from /yaffs2/os.ldr, or the reason
 * there is none, under the developer menu drawn again. That start boots
 * whatever start in boot menu says (S-04.014). */
static void os_once(struct s15_menu *m, bool host)
{
	const enum s15_screen back = host ? back_of(m) : S15_SCR_FACTORY;
	struct s15_buf why, b;

	if (os_once_from(m, NULL, &why))
		return;
	if (host)
		redraw(m, back);	/* never the developer menu for a host */
	else
		draw_factory(m, false);
	sline(m, S15_ST_ERROR, s15_once_not_started);
	s15_reason_line(&b, why.s);
	sline(m, S15_ST_DIM, b.s);
}

/* S-15.190: the restart offered after an install or an OS write starts the
 * OS, whatever reason this boot took. */
static void restart_to_os(struct s15_menu *m)
{
	if (m->env->continue_os != NULL)
		(void)s15_menu_continue(m);
	else
		restart(m);
}

/* S-15.092 */
static void factory_key(struct s15_menu *m, unsigned key)
{
	unsigned d = s15_digit(m->dev, key);

	if (m->mtp != S15_MTP_OFF) {
		if (d == 8u) {                     /* S-15.093: 8 turns it off */
			m->mtp = S15_MTP_OFF;
			usb(m, S15_USB_SERIAL);
			draw_factory(m, false);
		}
		return;
	}
	if (m->busy)
		return;
	if (m->osw != S15_OSW_VIEW_NONE) {        /* S-15.094 */
		if (d == 8u && m->osw_host)
			redraw(m, m->osw_back);    /* a host's write: where it began */
		else if (d == 8u)
			draw_factory(m, false);    /* back, drawn again */
		else if (d == 6u && m->osw_written)
			restart_to_os(m);                  /* S-15.190 */
		return;
	}
	switch (d) {
	case 2:
		/* S-15.174; S-15.196: shift held at this key down chooses */
		if (wb_has(m->dev, WB_F_MTP_TWO_ITEMS))
			mtp_on(m, m->mtp_macos ? S15_MTP_VENDOR : S15_MTP_STANDARD);
		else
			mtp_on(m, m->shift ? S15_MTP_VENDOR : S15_MTP_STANDARD);
		break;
	case 3:
		os_once(m, false);                 /* S-15.194 */
		break;
	case 4:
		/* S-15.202: the unit's own key alone, for this start; never a
		 * host's, nor the white knob, which gives digit 4 too */
		if (!m->host_event && key != m->dev->keys.confirm) {
			m->host_no_hold = !m->host_no_hold;
			draw_factory(m, false);
		}
		break;
	case 5:
		/* S-15.094: the unit's own key, as an OS file's Install */
		if (knob_click(m, key) || m->host_event)
			break;
		draw_factory(m, true);
		hold_begin(m, S15_ARM_OS_WRITE, key);
		break;
	case 6:
		restart(m);                        /* S-15.095 */
		break;
	case 7:
		/* S-15.206: opened by the unit's own key */
		if (m->env->key_save != NULL && !m->host_event)
			draw_key(m, false);
		break;
	case 8:
		open_main(m);
		break;
	default:
		break;
	}
}

/* ---- the trusted key: S-15.206 ------------------------------------- */

/* The offered key's row on its screen. */
#define KEY_ROW 2u

/* An offer's bytes and the row that showed them, wiped. */
static void offer_drop(struct s15_menu *m)
{
	static const char blanks[] = "                                ";

	if (m->offer_len == 0u)
		return;
	if (m->screen == S15_SCR_KEY)
		s15_console_put(&m->con, KEY_ROW, S15_ST_TEXT, blanks);
	wb_wipe(m->offer, sizeof m->offer);
	m->offer_len = 0u;
}

/*
 * The screen: with an offer, the key in full and its hold to trust it;
 * else whether a key is set, and its hold to forget it. The key's row is
 * drawn but not logged: no log line ever holds the key. The held item
 * stays in place, its hold's row to follow.
 */
static void draw_key(struct s15_menu *m, bool armed)
{
	enter(m, S15_SCR_KEY, "Trusted Key");
	blank(m);
	if (m->offer_len != 0u) {
		char k[S15_KEY_MAX + 1u];

		sline(m, S15_ST_HEAD, s15_key_offer);
		wb_copy((uint8_t *)k, m->offer, m->offer_len);
		k[m->offer_len] = '\0';
		blank(m);
		s15_console_set(&m->con, S15_ST_TEXT, k);	/* row KEY_ROW, not logged */
		wb_wipe(k, sizeof k);
		if (m->key_set)
			sline(m, S15_ST_DIM, s15_key_replaces);
		blank(m);
		named_item(m, 1u, "Trust", armed);
		sline(m, S15_ST_BACK, "8 Cancel");
		return;
	}
	if (!m->key_set) {
		line(m, s15_key_none);
		blank(m);
	} else {
		line(m, s15_key_set);
		if (m->key_locked)
			sline(m, S15_ST_WARN, s15_key_locked);
		blank(m);
		if (armed) {
			held_item(m, 5u, "Forget key");
		} else {
			sline(m, S15_ST_ITEM, "5 Forget key");
			sline(m, S15_ST_DIM, s15_hold_line);
		}
		blank(m);
	}
	sline(m, S15_ST_BACK, "8 Back to Developer");
}

/* A save that did not take: why, under the screen. */
static void key_failed(struct s15_menu *m, enum s15_store_save r)
{
	if (r == S15_STORE_UNUSABLE)
		sline(m, S15_ST_ERROR, s15_key_unusable);
	else if (r != S15_STORE_SAVED)
		sline(m, S15_ST_ERROR, s15_key_failed);
}

/* 1 held: the offered key saved; the offer goes either way. */
static void key_trust(struct s15_menu *m)
{
	bool set = m->key_set;
	const enum s15_store_save r = m->env->key_save(m->env->ctx, m->offer, m->offer_len, &set);

	m->key_set = set;
	offer_drop(m);
	draw_key(m, false);
	if (r == S15_STORE_SAVED)
		sline(m, S15_ST_OK, s15_key_saved);
	else
		key_failed(m, r);
}

/* 5 held: the key forgotten; its result is a view of its own. */
static void key_forget(struct s15_menu *m)
{
	bool set = m->key_set;
	const enum s15_store_save r = m->env->key_save(m->env->ctx, NULL, 0u, &set);

	m->key_set = set;
	enter(m, S15_SCR_KEY_DONE, "Trusted Key");
	blank(m);
	if (r == S15_STORE_SAVED)
		sline(m, S15_ST_OK, s15_key_forgotten);
	else
		key_failed(m, r);
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Trusted Key");
}

/* Only the unit's own keys reach here (s15_menu_key()); a knob click
 * starts no hold. */
static void key_screen_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u && m->offer_len != 0u) {
		offer_drop(m);
		draw_key(m, false);
	} else if (d == 8u) {
		draw_factory(m, false);
	} else if (d == 1u && m->offer_len != 0u && !knob_click(m, key)) {
		draw_key(m, true);
		hold_begin(m, S15_ARM_KEY_TRUST, key);
	} else if (d == 5u && m->offer_len == 0u && m->key_set && !knob_click(m, key)) {
		draw_key(m, true);
		hold_begin(m, S15_ARM_KEY_FORGET, key);
	}
}

bool s15_menu_key_offer(struct s15_menu *m, const uint8_t *key, size_t n)
{
	if (!m->dev_mode || m->screen != S15_SCR_KEY || m->offer_len != 0u ||
	    m->armed != S15_ARM_NONE || m->busy || m->hold || n < S15_KEY_MIN ||
	    n > S15_KEY_MAX)
		return false;
	for (size_t i = 0; i < n; i++)
		if (key[i] < 0x20u || key[i] > 0x7Eu)
			return false;
	wb_copy(m->offer, key, n);
	m->offer_len = (uint8_t)n;
	draw_key(m, false);
	return true;
}

bool s15_menu_key_offered(const struct s15_menu *m)
{
	return m->offer_len != 0u;
}

void s15_menu_host_trust(struct s15_menu *m, bool trusted, bool locked)
{
	if (m->host_trusted == trusted && m->key_locked == locked)
		return;
	m->host_trusted = trusted;
	m->key_locked = locked;
	if (m->armed != S15_ARM_NONE)
		return;				/* drawn when the hold ends */
	if (m->screen == S15_SCR_SETTINGS)
		draw_settings(m);
	else if (m->screen == S15_SCR_KEY && m->offer_len == 0u)
		draw_key(m, false);
}

/* ---- the host link's approval ------------------------------------- */

/* S-15.198: the approval screen and its keys. */
static void draw_approve(struct s15_menu *m, bool armed)
{

	enter(m, S15_SCR_APPROVE, "Host Link");
	blank(m);
	sline(m, S15_ST_HEAD, "Allow this computer?");
	sline(m, S15_ST_DIM, "It can read and change files, install and restart.");
	sline(m, S15_ST_DIM, "Allowed until the unit restarts.");
	blank(m);
	named_item(m, 1u, "Allow", armed);
	sline(m, S15_ST_BACK, "8 Cancel");
}

static bool approve_from(const struct s15_menu *m)
{
	const enum s15_screen s = m->screen;

	if (s == S15_SCR_FACTORY)
		return m->mtp == S15_MTP_OFF && m->osw == S15_OSW_VIEW_NONE;
	return s == S15_SCR_MAIN || s == S15_SCR_SETTINGS || s == S15_SCR_DISPLAY ||
	       s == S15_SCR_POWER || s == S15_SCR_SYSTEM || s == S15_SCR_INFO ||
	       s == S15_SCR_INFO2 || s == S15_SCR_BATTERY;
}

bool s15_menu_approve_open(struct s15_menu *m)
{
	if (m->screen == S15_SCR_APPROVE)
		return true;
	if (m->busy || m->hold || m->keytest || m->armed != S15_ARM_NONE ||
	    m->activity != S15_ACT_IDLE || !approve_from(m))
		return false;
	m->approve_back = m->screen;
	m->approve_ms = m->now_ms;
	m->approve = S15_APPROVE_PENDING;
	draw_approve(m, false);
	return true;
}

/* The answer, and the screen it came from drawn again. */
static void approve_end(struct s15_menu *m, enum s15_approve a)
{
	m->approve = a;
	redraw(m, m->approve_back);
}

enum s15_approve s15_menu_approve_result(struct s15_menu *m)
{
	const enum s15_approve a = m->approve;

	if (a != S15_APPROVE_PENDING)
		m->approve = S15_APPROVE_NONE;
	return a;
}

/* 1 held for 5 s allows, 8 refuses; a knob click starts no hold. */
static void approve_key(struct s15_menu *m, unsigned key)
{
	const unsigned d = s15_digit(m->dev, key);

	if (d == 8u) {
		approve_end(m, S15_APPROVE_REFUSED);
	} else if (d == 1u && !knob_click(m, key)) {
		draw_approve(m, true);
		hold_begin(m, S15_ARM_APPROVE, key);
	}
}

/* ---- the host link's PSoC requests (S-15.200) ------------------------ */

static const char *warn_title(const struct s15_menu *m)
{
	return m->warn == S15_WARN_RESET ? "Backplane Reset" : "Backplane Link";
}

/* The countdown's row, the warning's sixth. */
#define WARN_ROW_LEFT 5u

static void warn_left(const struct s15_menu *m, struct s15_buf *b)
{
	s15_buf_init(b);
	s15_buf_str(b, m->warn == S15_WARN_RESET ? "Resets in " : "Starts in ");
	s15_buf_dec(b, m->warn_s);
	s15_buf_str(b, " s.");
}

static void draw_warn(struct s15_menu *m)
{
	const bool reset = m->warn == S15_WARN_RESET;
	struct s15_buf b;

	enter(m, S15_SCR_WARN, warn_title(m));
	blank(m);
	sline(m, S15_ST_HEAD, reset ? "A computer asks to reset the backplane." :
				      "A computer asks for the backplane link.");
	line(m, reset ? "The whole unit switches off and starts again." :
			"Keys stop working until the computer ends it.");
	sline(m, S15_ST_WARN, "Switch the unit off now to stop it.");
	blank(m);
	warn_left(m, &b);
	sline(m, S15_ST_DIM, b.s);
	sline(m, S15_ST_BACK, "8 Cancel");
}

bool s15_menu_warn_open(struct s15_menu *m, enum s15_warn what, unsigned seconds)
{
	if (m->screen == S15_SCR_WARN && m->warn == what) {
		struct s15_buf b;

		/* the seconds' row alone, not logged each second */
		if (m->warn_s != seconds) {
			m->warn_s = seconds;
			warn_left(m, &b);
			s15_console_put(&m->con, WARN_ROW_LEFT, S15_ST_DIM, b.s);
		}
		return true;
	}
	if (m->screen == S15_SCR_WARN || m->screen == S15_SCR_BRIDGE)
		return false;
	if (m->busy || m->hold || m->keytest || m->armed != S15_ARM_NONE ||
	    m->activity != S15_ACT_IDLE || !approve_from(m))
		return false;
	m->warn_back = m->screen;
	m->warn = what;
	m->warn_s = seconds;
	m->warn_canceled = false;
	draw_warn(m);
	return true;
}

bool s15_menu_warn_canceled(struct s15_menu *m)
{
	const bool c = m->warn_canceled;

	m->warn_canceled = false;
	return c;
}

void s15_menu_warn_bridge(struct s15_menu *m)
{
	if (m->screen != S15_SCR_WARN)
		return;
	enter(m, S15_SCR_BRIDGE, warn_title(m));
	blank(m);
	sline(m, S15_ST_HEAD, "A computer has the backplane link.");
	line(m, "Keys do not work until the computer ends it.");
	sline(m, S15_ST_DIM, "To end it here, switch the unit off.");
}

void s15_menu_warn_resetting(struct s15_menu *m, unsigned seconds)
{
	struct s15_buf b;

	if (m->screen != S15_SCR_WARN)
		return;
	enter(m, S15_SCR_BRIDGE, warn_title(m));
	blank(m);
	sline(m, S15_ST_HEAD, "Resetting the backplane.");
	line(m, "The whole unit switches off and starts again.");
	s15_buf_init(&b);
	s15_buf_str(&b, "If it has not in ");
	s15_buf_dec(&b, seconds);
	s15_buf_str(&b, " s, the menu comes back.");
	sline(m, S15_ST_DIM, b.s);
}

void s15_menu_warn_close(struct s15_menu *m)
{
	if (m->screen == S15_SCR_WARN || m->screen == S15_SCR_BRIDGE)
		redraw(m, m->warn_back);
}

/* The unit's own 8 cancels the countdown; no other key acts. */
static void warn_key(struct s15_menu *m, unsigned key)
{
	if (s15_digit(m->dev, key) == 8u) {
		m->warn_canceled = true;
		redraw(m, m->warn_back);
	}
}

bool s15_menu_os_write(struct s15_menu *m, const char *path, struct s15_osw_end *e)
{
	if (m->busy || m->hold || m->activity != S15_ACT_IDLE)
		return false;
	os_write(m, path, back_of(m));
	*e = m->osw_end;
	return true;
}

void s15_menu_os_once(struct s15_menu *m)
{
	os_once(m, true);
}

/* ---- the upgrade screen: S-15.100 - S-15.115 ------------------------ */

/* S-15.100 - S-15.102: the opening lines. */
static void draw_upgrade(struct s15_menu *m)
{
	struct s15_buf b;

	enter(m, S15_SCR_UPGRADE, "Install Firmware");
	m->restart_ok = false;
	if (m->midi) {                                     /* S-15.102 */
		interrupted(m);
		line(m, "Preparing...");
		return;
	}
	if (m->boot->interrupted)                          /* S-11.080 */
		interrupted(m);
	else
		blank(m);                                  /* S-15.100 */
	s15_buf_init(&b);
	s15_buf_str(&b, "1. Connect the ");
	s15_buf_str(&b, m->dev->ident.product_text);
	s15_buf_str(&b, " to a computer");
	line(m, b.s);
	line(m, "2. Copy the firmware to the new disk");
	line(m, "3. Eject the disk");
	sline(m, S15_ST_DIM, "Waiting...");
	blank(m);
	sline(m, S15_ST_BACK, "8 Back to Main Menu");
}

static void open_upgrade(struct s15_menu *m, bool midi)
{
	m->midi = midi;
	m->scan_due_set = false;
	check_files_on(m, S15_SCR_UPGRADE, "Install Firmware");
	if (midi) {
		usb(m, S15_USB_MAIN);  /* S-15.102 */
		draw_upgrade(m);
		return;
	}
	draw_upgrade(m);
	/* S-15.100, S-16.161: the system information before the disk. */
	if (m->shift)
		m->env->system_info(m->env->ctx);
	usb(m, S15_USB_DISK);
}

/* S-15.103: idle while no scan, host transfer or run is in progress and
 * no zip has been read in this boot. A scan that found nothing and a
 * refusal at checks 1 - 15 or for the product word leave it idle; a run
 * or a refusal at checks 16 - 17 ends it (S-15.115). */
static bool upgrade_idle(const struct s15_menu *m)
{
	return m->activity == S15_ACT_IDLE && !m->final;
}

/* S-15.103: digit 8 leaves the disk form whenever it is idle. */
static bool can_leave(const struct s15_menu *m)
{
	return m->screen == S15_SCR_UPGRADE && !m->midi && upgrade_idle(m);
}

/* S-15.103: a host transfer's begin, refused or not, ends the scans for
 * the rest of the boot. */
static bool can_scan(const struct s15_menu *m)
{
	return can_leave(m) && !m->begun;
}

/* A run, or a refusal at checks 16 - 17, has read the package's zip. */
static void zip_read(struct s15_menu *m)
{
	m->final = true;
	if (m->from_disk)
		m->disk_read = true;                /* S-11.049, S-15.115 */
}

/* S-15.104: the upgrade screen made current without its opening lines or
 * a USB set. */
static void make_upgrade_current(struct s15_menu *m)
{
	enter(m, S15_SCR_UPGRADE, "Install Firmware");
	m->row_step = -1;
	m->restart_ok = false;
}

static void prepare(struct s15_menu *m)
{
	make_upgrade_current(m);
	m->prog_key = -1;
	sline(m, S15_ST_HEAD, "Preparing");
}

static void start_scan(struct s15_menu *m)
{
	m->scan_due_set = false;
	m->activity = S15_ACT_SCAN;
	m->from_disk = true;
	prepare(m);
	m->env->scan_now(m->env->ctx);
}

static void upgrade_key(struct s15_menu *m, unsigned key)
{
	if (s15_digit(m->dev, key) == 8u && can_leave(m)) {
		/* S-15.103: back while nothing is under way; the main
		 * screen's USB set withdraws the disk. */
		m->scan_due_set = false;
		open_main(m);
	} else if (s15_digit(m->dev, key) == 6u && m->restart_ok &&
		   m->activity == S15_ACT_IDLE) {
		restart_to_os(m);                   /* S-15.190 */
	}
}

void s15_up_acquired(struct s15_menu *m)
{
	m->scan_due_set = false;                    /* not released now */
	m->logo_due = false;
}

/* S-15.105: 2 s after the release, not before 5 s of uptime. The boot
 * logo's disk is read 2 s after its release, as well. */
void s15_up_released(struct s15_menu *m, uint32_t now_ms)
{
	uint32_t due = now_ms + 2000u;

	if (m->screen == S15_SCR_LOGO) {
		m->logo_due = true;
		m->logo_due_ms = due;
		return;
	}

	if (!can_scan(m))
		return;
	if (due < 5000u)
		due = 5000u;
	m->scan_due_ms = due;
	m->scan_due_set = true;
}

void s15_up_tick(struct s15_menu *m, uint32_t now_ms)
{
	logo_tick(m, now_ms);
	if (m->scan_due_set && can_scan(m) &&
	    (int32_t)(now_ms - m->scan_due_ms) >= 0)
		start_scan(m);
}

/* S-15.104 */
void s15_up_transfer_begin(struct s15_menu *m, uint32_t len)
{
	m->scan_due_set = false;
	m->activity = S15_ACT_TRANSFER;
	m->begun = true;                            /* S-15.103 */
	m->from_disk = false;
	m->transfer_total = len;
	prepare(m);
	check_files(m);		/* the host waits for the begin's reply */
}

/* The Transfer row is appended at a begin that starts a
 * transfer, not at one refused. */
void s15_up_transfer_started(struct s15_menu *m)
{
	if (m->transfer_total != 0u)
		s15_up_phase(m, S15_PH_TRANSFER);
}

/* After every 20th chunk and after the last. */
void s15_up_transfer_chunk(struct s15_menu *m, uint32_t n, uint32_t done,
			   bool last)
{
	if (m->transfer_total == 0u || (n % 20u != 0u && !last))
		return;
	s15_up_progress(m, done, m->transfer_total);
}

/* Nothing under way: the back line again when digit 8 leaves. */
static void ended(struct s15_menu *m)
{
	m->activity = S15_ACT_IDLE;
	if (can_leave(m)) {
		blank(m);
		sline(m, S15_ST_BACK, "8 Back to Main Menu");
	}
}

static const char *const no_package = "No valid package";

void s15_up_not_found(struct s15_menu *m)
{
	sline(m, S15_ST_WARN, no_package);
	ended(m);
}

/* No package exists to refuse, so neither
 * the not-found line nor a reason line. */
void s15_up_no_transfer(struct s15_menu *m)
{
	sline(m, S15_ST_ERROR, "Transfer did not start");
	ended(m);
}

void s15_up_refused(struct s15_menu *m, const char *reason)
{
	struct s15_buf b;

	sline(m, S15_ST_WARN, no_package);           /* once */
	s15_reason_line(&b, reason);
	sline(m, S15_ST_DIM, b.s);
	ended(m);
}

/* The phases' rows (S15_ST_STEP_RUN); a label is at most
 * S15_STEP_LABEL_MAX characters, or it meets the row's bar. */
static const char *const phase_label[] = {
	[S15_PH_DECRYPT] = "Decrypting",
	[S15_PH_EXTRACT_FIRMWARE] = "Unpacking",
	[S15_PH_EXTRACT_CONTENT] = "Unpacking",
	[S15_PH_TRANSFER] = "Transfer",
};

void s15_up_phase(struct s15_menu *m, enum s15_phase phase)
{
	sline(m, S15_ST_STEP_RUN, phase_label[phase]);
	m->prog_key = (int)phase;
	m->prog_p = ~0u;
}

static void progress_line(struct s15_menu *m, const char *label, unsigned p)
{
	struct s15_buf b;

	s15_buf_init(&b);
	s15_buf_str(&b, label);
	s15_buf_str(&b, "\t");
	s15_buf_dec(&b, p);
	s15_buf_str(&b, "%");
	/* not logged (S-15.004) */
	s15_console_set(&m->con, S15_ST_STEP_RUN, b.s);
}

/* Replaced only when p changes. */
void s15_up_progress(struct s15_menu *m, uint32_t done, uint32_t total)
{
	unsigned p = s15_progress(done, total);

	if (m->prog_key < 0 || m->prog_key > (int)S15_PH_TRANSFER ||
	    p == m->prog_p)
		return;
	m->prog_p = p;
	progress_line(m, phase_label[m->prog_key], p);
}

static void outcome(struct s15_menu *m, enum s15_outcome o, unsigned skipped,
		    bool content_only, bool cont)
{
	const char *out[2];
	enum s15_style st[2];
	struct s15_buf parts[2], rline;
	size_t n;

	/* a completed run names the parts it did not update, then ends */
	n = o == S15_OUT_FAILED ? 0u : s15_not_updated(parts, st, skipped);
	for (size_t i = 0; i < n; i++)
		sline(m, st[i], parts[i].s);
	n = s15_outcome_lines(m->dev, out, &rline, st, o, skipped != 0u,
			      m->boot->reason == 40u, content_only, cont);
	for (size_t i = 0; i < n; i++)
		sline(m, st[i], out[i]);
}

void s15_up_extract_refused(struct s15_menu *m, const char *reason,
			    bool content_only)
{
	struct s15_buf b;

	sline(m, S15_ST_ERROR, "Operation 3 failed");
	s15_reason_line(&b, reason);
	sline(m, S15_ST_DIM, b.s);
	outcome(m, S15_OUT_FAILED, 0, content_only, false);
	zip_read(m);
	ended(m);
}

/* Step progress keys are kept apart from the phases. */
#define STEP_KEY(step) (16 + (int)(step))

void s15_up_run_start(struct s15_menu *m, enum s15_run_kind kind,
		      const char *version, const char *name, bool stock,
		      bool te_signed)
{
	struct s15_buf hdr[S15_RUN_HEADER_MAX];
	enum s15_style st[S15_RUN_HEADER_MAX];
	size_t n;

	m->scan_due_set = false;
	m->activity = S15_ACT_RUN;
	m->content_only = kind == S15_RUN_CONTENT;
	m->prog_key = -1;
	make_upgrade_current(m);
	n = s15_run_header(hdr, st, kind, version, name, stock, te_signed);
	for (size_t i = 0; i < n; i++)
		sline(m, st[i], hdr[i].s);
}

void s15_up_step_start(struct s15_menu *m, enum s15_step step)
{
	if (m->content_only && step != S15_STEP_CONTENT) {
		m->prog_key = -1;                   /* no line of its own */
		m->row_step = -1;
		return;
	}
	sline(m, S15_ST_STEP_RUN, s15_step_label(step));
	m->row_step = (int)step;
	m->prog_key = STEP_KEY(step);
	m->prog_p = ~0u;
}

void s15_up_step_progress(struct s15_menu *m, enum s15_step step,
			  uint32_t done, uint32_t total)
{
	struct s15_buf b;
	unsigned p = s15_progress(done, total);

	if (m->prog_key != STEP_KEY(step) || p == m->prog_p)
		return;
	m->prog_p = p;
	if (s15_step_progress_line(&b, step, p) == S15_OP_REPLACE)
		s15_console_set(&m->con, S15_ST_STEP_RUN, b.s);
}

void s15_up_step_result(struct s15_menu *m, enum s15_step step,
			enum s15_result result, const char *version,
			bool refused_start, const char *cause)
{
	struct s15_buf b, row;
	enum s15_style st = S15_ST_TEXT;

	switch (s15_result_line(&b, &st, step, result, version,
				m->content_only)) {
	case S15_OP_REPLACE:
		if (m->row_step == (int)step)
			s15_console_set(&m->con, st, b.s);
		else
			sline(m, st, b.s);
		break;
	case S15_OP_APPEND:
		if (m->row_step == (int)step) {
			s15_failed_row(&row, step, cause);
			s15_console_set(&m->con, S15_ST_STEP_FAIL, row.s);
		}
		sline(m, st, b.s);
		if (step == S15_STEP_BOOTLOADER && refused_start)
			sline(m, S15_ST_ERROR, s15_reset_needed);  /* S-02.090 */
		break;
	case S15_OP_NONE:
	default:
		break;
	}
	m->prog_key = -1;
	m->row_step = -1;
}

void s15_up_step_note(struct s15_menu *m, enum s15_note note)
{
	const char *out[S15_NOTE_LINES];
	enum s15_style st[S15_NOTE_LINES];
	const size_t n = s15_note_lines(out, st, note);

	for (size_t i = 0; i < n; i++)
		sline(m, st[i], out[i]);
}

/* S-15.116: the selection's rows. */
void s15_up_select(struct s15_menu *m, const struct s15_select_info *info,
		   const struct s15_select *s, uint32_t now_ms)
{
	struct s15_buf b[S15_ROWS];
	enum s15_style st[S15_ROWS];
	const size_t n = s15_select_lines(info, s, now_ms, b, st);

	make_upgrade_current(m);
	m->prog_key = -1;	/* S-15.116: no key but the selection's */
	for (size_t i = 0; i < n; i++)
		sline(m, st[i], b[i].s);
}

/* The rows whose text the time changed; not logged (S-15.004). */
void s15_up_select_time(struct s15_menu *m, const struct s15_select_info *info,
			const struct s15_select *s, uint32_t now_ms)
{
	struct s15_buf b[S15_ROWS];
	enum s15_style st[S15_ROWS];
	const size_t n = s15_select_lines(info, s, now_ms, b, st);

	for (size_t i = 0; i < n; i++) {
		size_t len;
		const char *row = s15_console_row(&m->con, (unsigned)i, &len);

		if (len != b[i].n || s15_console_row_style(&m->con, (unsigned)i) !=
		    st[i] || !wb_equal((const uint8_t *)row,
				       (const uint8_t *)b[i].s, len))
			s15_console_put(&m->con, (unsigned)i, st[i], b[i].s);
	}
}

/* S-11.096: nothing was written, so the zip does not count as read
 * (S-15.103): the screen is idle again, 8 goes back as ended() offers it,
 * the disk may be offered again and a new package taken; 6 restarts as
 * after a run that did nothing (S-15.115). */
void s15_up_canceled(struct s15_menu *m)
{
	const char *out[2];
	enum s15_style st[2];
	struct s15_buf rline;
	size_t n;

	make_upgrade_current(m);
	m->prog_key = -1;
	m->restart_ok = m->boot->reason != 40u;
	n = s15_outcome_lines(m->dev, out, &rline, st, S15_OUT_NOTHING, true,
			      false, false, m->restart_ok);
	for (size_t i = 0; i < n; i++)
		sline(m, st[i], out[i]);
	if (m->restart_ok)
		sline(m, S15_ST_ITEM, s15_restart_item);
	ended(m);
}

static bool is_line(const char *s, size_t n, const char *line)
{
	return n == wb_strlen(line) && wb_equal((const uint8_t *)s, (const uint8_t *)line, n);
}

/* The lines that were true only while the run lasted, taken out. */
static void run_over(struct s15_menu *m)
{
	for (unsigned i = m->con.count; i-- > 0u;) {
		size_t n;
		const char *s = s15_console_row(&m->con, i, &n);

		if (is_line(s, n, s15_keep_power) || is_line(s, n, s15_may_go_dark))
			s15_console_drop(&m->con, i);
	}
}

/* S-15.115 */
void s15_up_run_end(struct s15_menu *m, enum s15_outcome o,
		    unsigned skipped)
{
	/* outside reason 40, whose unit restarts by itself after a run done */
	if (o != S15_OUT_DONE || m->boot->reason != 40u)
		run_over(m);
	/* a completed run (S-11.060), outside reason 40, offers the restart */
	m->restart_ok = o != S15_OUT_FAILED && m->boot->reason != 40u;
	outcome(m, o, skipped, m->content_only, m->restart_ok);
	if (m->restart_ok)
		sline(m, S15_ST_ITEM, s15_restart_item);
	zip_read(m);
	ended(m);
}

bool s15_up_disk_offerable(const struct s15_menu *m)
{
	return !m->disk_read;
}

/* ---- continue to the OS: S-15.190, S-05.033 ------------------------ */

enum s15_continue s15_menu_continue_check(const struct s15_menu *m)
{
	if (m->busy || m->hold || m->activity != S15_ACT_IDLE ||
	    m->env->continue_os == NULL ||
	    m->screen == S15_SCR_STARTING || m->screen == S15_SCR_NONE ||
	    m->screen == S15_SCR_WARN || m->screen == S15_SCR_BRIDGE)
		return S15_CONT_BUSY;
	return S15_CONT_STARTED;
}

/* The line under the screen that was showing, whole on the panel before
 * the shutdown begins (the board's continue_os sends the frame first);
 * from here no key acts. */
static void starting(struct s15_menu *m, enum s15_style st, const char *line)
{
	leave(m);
	m->screen = S15_SCR_STARTING;
	m->changes++;
	sline(m, st, line);
}

enum s15_continue s15_menu_continue(struct s15_menu *m)
{
	const enum s15_continue c = s15_menu_continue_check(m);

	if (c == S15_CONT_BUSY)
		return c;
	starting(m, S15_ST_WARN, s15_cont_restarting);
	m->env->continue_os(m->env->ctx);
	return c;
}

enum s15_continue s15_menu_trial_ok(struct s15_menu *m)
{
	const enum s15_continue c = s15_menu_continue_check(m);

	if (c == S15_CONT_STARTED)
		starting(m, S15_ST_OK, s15_trial_ok_line);
	return c;
}

/* ---- keys: S-15.010 - S-15.013, S-15.031 ---------------------------- */

static void main_key(struct s15_menu *m, unsigned key)
{
	unsigned d = s15_digit(m->dev, key);

	/* S-15.031: digit 8 is the back key below this screen, no item here */
	if (key == S15_KEY_HELP || d == 4u)
		open_info(m);
	else if (d == 1u)
		open_upgrade(m, false);
	else if (d == 2u)
		draw_settings(m);
	else if (d == 3u && m->dev_mode)
		open_factory(m);
	else if (d == 5u)
		open_system(m);
	else if (d == 6u && has_os_files(m))
		open_os_files(m);	/* S-15.203 */
	else if (d == 7u)
		restart_to_os(m);	/* S-15.031, S-15.190 */
}

/* S-15.015: a hold ended early: the screen as it was. */
static void hold_cancel(struct s15_menu *m)
{
	const enum s15_arm a = m->armed;

	m->armed = S15_ARM_NONE;
	m->pending = 0;
	switch (a) {
	case S15_ARM_RESET:
	case S15_ARM_VOLCAL:
		draw_system(m, 0u);
		break;
	case S15_ARM_OS_WRITE:
		draw_factory(m, false);
		break;
	case S15_ARM_FORMAT:
		draw_format(m, false, true);
		break;
	case S15_ARM_PACK:
		draw_packs(m, 0, 0);
		break;
	case S15_ARM_OPTION:
		draw_option(m, false);
		break;
	case S15_ARM_APPROVE:
		draw_approve(m, false);
		break;
	case S15_ARM_LOGO_SAVE:
		m->changes++;		/* the view's line, as it was */
		break;
	case S15_ARM_LOGO_REMOVE:
		draw_logo(m, false);
		break;
	case S15_ARM_OS_INSTALL:
	case S15_ARM_OS_REMOVE:
		draw_os_file(m, 0u, 0u);
		break;
	case S15_ARM_KEY_TRUST:
	case S15_ARM_KEY_FORGET:
		draw_key(m, false);
		break;
	case S15_ARM_NONE:
	default:
		break;
	}
}

/* S-15.015: the hold reached its time: its action, once. The key still
 * down then does nothing more. */
static void hold_run(struct s15_menu *m)
{
	const enum s15_arm a = m->armed;
	const unsigned pack = m->pending;

	m->armed = S15_ARM_NONE;
	m->pending = 0;
	switch (a) {
	case S15_ARM_RESET:
		factory_reset(m);                   /* S-15.052 */
		break;
	case S15_ARM_FORMAT:
		run_format(m);                      /* S-15.072 */
		break;
	case S15_ARM_PACK:
		remove_pack(m, pack);               /* S-15.043 */
		break;
	case S15_ARM_OPTION:
		set_option(m, true);                /* S-15.140 */
		draw_settings(m);
		break;
	case S15_ARM_APPROVE:
		approve_end(m, S15_APPROVE_ALLOWED);
		break;
	case S15_ARM_LOGO_SAVE:
		logo_done(m, m->env->logo_save(m->env->ctx), true);
		break;
	case S15_ARM_LOGO_REMOVE:
		logo_done(m, m->env->logo_remove(m->env->ctx), false);
		break;
	case S15_ARM_OS_INSTALL:
		os_install(m);                      /* S-15.204 */
		break;
	case S15_ARM_OS_REMOVE:
		os_remove(m);                       /* S-15.205 */
		break;
	case S15_ARM_KEY_TRUST:
		key_trust(m);                       /* S-15.206 */
		break;
	case S15_ARM_KEY_FORGET:
		key_forget(m);                      /* S-15.206 */
		break;
	case S15_ARM_VOLCAL:
		reset_volcal(m);                    /* S-15.061 */
		break;
	case S15_ARM_OS_WRITE:
		os_write(m, NULL, S15_SCR_FACTORY); /* S-15.094 */
		break;
	case S15_ARM_NONE:
	default:
		break;
	}
}

static bool hold_due(const struct s15_menu *m)
{
	return m->armed != S15_ARM_NONE && m->now_ms - m->arm_ms >= HOLD_MS;
}

/*
 * S-15.015: the time is over. The key's release may still wait on the link,
 * behind a long call, or have been lost there, so the unit's keys are read
 * first: a release among them ends the hold, and with no answer nothing
 * runs. A host's keys are its queue's alone.
 */
static void hold_end(struct s15_menu *m)
{
	const bool known = m->arm_host || m->env->keys_read == NULL ||
			   m->env->keys_read(m->env->ctx);

	if (!hold_due(m))
		return;
	if (known)
		hold_run(m);
	else
		hold_cancel(m);
}

void s15_menu_time(struct s15_menu *m, uint32_t now_ms)
{
	m->now_ms = now_ms;
	if (m->screen == S15_SCR_APPROVE && m->armed == S15_ARM_NONE &&
	    now_ms - m->approve_ms >= S15_APPROVE_MS)
		approve_end(m, S15_APPROVE_TIMEOUT);
}

void s15_menu_tick(struct s15_menu *m, uint32_t now_ms)
{
	s15_menu_time(m, now_ms);
	if (hold_due(m))
		hold_end(m);
	else if (m->armed != S15_ARM_NONE)
		hold_row(m, false);
}

static void key_down(struct s15_menu *m, unsigned key)
{
	enum s15_screen s = m->screen;

	/* S-15.015: during a hold any other key down only cancels it */
	if (m->armed != S15_ARM_NONE) {
		if (key != m->dev->keys.precomp)	/* S-07.032 */
			hold_cancel(m);
		return;
	}
	switch (s) {
	case S15_SCR_MAIN:
		main_key(m, key);
		break;
	case S15_SCR_PACKS:
		packs_key(m, key);
		break;
	case S15_SCR_INFO:
		if (s15_digit(m->dev, key) == 8u)           /* S-15.081 */
			open_main(m);
		else if (s15_digit(m->dev, key) == 1u)      /* S-15.082 */
			open_info2(m);
		else if (s15_digit(m->dev, key) == 2u)      /* S-15.208 */
			open_battery(m);
		break;
	case S15_SCR_INFO2:
		if (s15_digit(m->dev, key) == 8u)           /* S-15.082 */
			open_info(m);
		break;
	case S15_SCR_BATTERY:
		if (s15_digit(m->dev, key) == 8u)           /* S-15.208 */
			open_info(m);
		break;
	case S15_SCR_SYSTEM:
		system_key(m, key);
		break;
	case S15_SCR_SETTINGS:
		settings_key(m, key);
		break;
	case S15_SCR_DISPLAY:
		display_key(m, key);
		break;
	case S15_SCR_POWER:
		power_key(m, key);          /* S-15.209 */
		break;
	case S15_SCR_OPTION:
		option_screen_key(m, key);  /* S-15.140 */
		break;
	case S15_SCR_APPROVE:
		approve_key(m, key);
		break;
	case S15_SCR_WARN:
		warn_key(m, key);
		break;
	case S15_SCR_FORMAT:
		format_key(m, key);
		break;
	case S15_SCR_FACTORY:
		factory_key(m, key);
		break;
	case S15_SCR_UPGRADE:
		upgrade_key(m, key);
		break;
	case S15_SCR_RESULT:
		if (s15_digit(m->dev, key) == 8u)
			open_system(m);
		break;
	case S15_SCR_LOGO:
		logo_key(m, key);
		break;
	case S15_SCR_LOGO_VIEW:
		logo_view_key(m, key);
		break;
	case S15_SCR_LOGO_DONE:
		if (s15_digit(m->dev, key) == 8u)
			open_display(m);
		break;
	case S15_SCR_OS_FILES:
		os_files_key(m, key);
		break;
	case S15_SCR_OS_FILE:
		os_file_key(m, key);
		break;
	case S15_SCR_OS_DONE:
		if (s15_digit(m->dev, key) == 8u)   /* S-15.205 */
			os_files_back(m);
		break;
	case S15_SCR_KEY:
		key_screen_key(m, key);             /* S-15.206 */
		break;
	case S15_SCR_KEY_DONE:
		if (s15_digit(m->dev, key) == 8u)   /* S-15.206 */
			draw_key(m, false);
		break;
	case S15_SCR_STARTING:                      /* S-15.190: no key */
	case S15_SCR_BRIDGE:                        /* S-15.200: no key */
	case S15_SCR_NONE:
	default:
		break;                              /* S-15.014 */
	}
}

void s15_menu_key(struct s15_menu *m, unsigned key, bool down)
{
	bool was_down;

	if (key >= m->dev->keys.count)        /* S-15.014 */
		return;
	/* the approval, the PSoC warning and the trusted key (S-15.206) read
	 * the unit's own keys alone */
	if (m->host_event && (m->screen == S15_SCR_APPROVE || m->screen == S15_SCR_WARN ||
			      m->screen == S15_SCR_BRIDGE || m->screen == S15_SCR_KEY ||
			      m->screen == S15_SCR_KEY_DONE))
		return;
	was_down = bit(m->down, key);
	set_bit(m->down, key, down);
	if (m->screen == S15_SCR_APPROVE)
		m->approve_ms = m->now_ms;	/* S-15.198: its time starts again */
	/* S-15.013: nothing acts before the first screen. */
	if (m->screen == S15_SCR_NONE)
		return;
	/* A key down across the start acts only after an up and a down. */
	if (bit(m->stale, key)) {
		if (!down)
			set_bit(m->stale, key, false);
		return;
	}
	/* S-15.012: shift is not tracked during the key test; after it the
	 * state is what it was when the test began, until the next shift
	 * event. */
	if (m->keytest) {                           /* S-15.064 */
		keytest_event(m, key, down);
		return;
	}
	if (key == m->dev->keys.shift)        /* S-15.012 */
		m->shift = down;
	/* S-15.015: the held key's release before the time cancels */
	if (!down && was_down && m->armed != S15_ARM_NONE && key == m->arm_key) {
		hold_cancel(m);
		return;
	}
	/* S-15.010: key-down events only; a repeated down is no new event. */
	if (down && !was_down)
		key_down(m, key);
}

/* A key down while held counts as one across the start (S-15.013): it acts
 * only after an up and a down. Shift is still tracked (S-15.012). */
void s15_menu_event(struct s15_menu *m, unsigned key, bool down)
{
	if (m->hold && down && key < m->dev->keys.count &&
	    key != m->dev->keys.shift &&
	    m->screen != S15_SCR_NONE && !bit(m->down, key))
		set_bit(m->stale, key, true);
	s15_menu_key(m, key, down);
}

void s15_menu_host_event(struct s15_menu *m, unsigned key, bool down)
{
	m->host_event = true;
	s15_menu_event(m, key, down);
	m->host_event = false;
}

void s15_menu_hold(struct s15_menu *m)
{
	m->hold = true;
}

bool s15_menu_held(const struct s15_menu *m)
{
	return m->hold;
}

void s15_menu_release(struct s15_menu *m)
{
	m->hold = false;
}

/* ---- start and frames ---------------------------------------------- */

void s15_menu_init(struct s15_menu *m, const struct wb_device *dev,
		   const struct s15_boot *boot,
		   const struct s15_env_ops *env, struct s14_log *log)
{
	unsigned i;

	s15_console_init(&m->con, log);
	m->dev = dev;
	m->boot = boot;
	m->env = env;
	m->screen = S15_SCR_NONE;
	m->title = "Starting";
	m->usb = S15_USB_MAIN;
	for (i = 0; i < sizeof m->down; i++) {
		m->down[i] = 0;
		m->stale[i] = 0;
	}
	m->shift = false;
	m->option_on = false;            /* Off after any reset */
	m->dev_mode = false;
	m->host_no_hold = false;         /* S-15.202: off at every start */
	m->key_set = false;              /* S-15.206 */
	m->key_locked = false;
	m->host_trusted = false;
	m->offer_len = 0u;
	wb_fill(m->offer, 0u, sizeof m->offer);
	m->scheme = (uint8_t)s15_scheme_default(dev);	/* S-15.173 */
	m->mtp_macos = true;
	m->start_menu = false;
	m->host_link = true;
	m->power_confirm = false;	/* S-15.210, S-15.211 */
	m->auto_off = 0u;
	m->text_size = UI_SIZE_LARGE;	/* S-15.220: s15_settings_defaults()'s */
	m->compact = true;		/* S-15.221 */
	m->nav = UI_NAV_TABS;		/* S-15.223 */
	s15_settings_defaults(&m->saved, dev);
	m->approve = S15_APPROVE_NONE;
	m->approve_back = S15_SCR_MAIN;
	m->approve_ms = 0;
	m->warn = S15_WARN_BRIDGE;
	m->warn_s = 0;
	m->warn_canceled = false;
	m->warn_back = S15_SCR_MAIN;
	m->packs_item = false;
	m->armed = S15_ARM_NONE;
	m->arm_key = 0;
	m->arm_host = false;
	m->arm_ms = 0;
	m->arm_fill = 0;
	m->arm_left = 0;
	m->now_ms = 0;
	m->npacks = 0;
	m->pending = 0;
	m->refused = false;
	m->osf_read = false;
	m->osf_main = false;
	m->mtp = S15_MTP_OFF;
	m->busy = false;
	m->osw = S15_OSW_VIEW_NONE;
	m->osw_step = -1;
	m->osw_p = 0;
	m->osw_written = false;
	m->restart_ok = false;
	m->keytest = false;
	m->black_once = false;
	m->changes = 0;
	m->midi = false;
	m->activity = S15_ACT_IDLE;
	m->final = false;
	m->begun = false;
	m->from_disk = false;
	m->disk_read = false;
	m->scan_due_set = false;
	m->scan_due_ms = 0;
	m->content_only = false;
	m->prog_key = -1;
	m->row_step = -1;
	m->prog_p = 0;
	m->transfer_total = 0;
}

/* ---- the view's queries and its tabs (waffle/ui/view.h) ------------- */

/* Read from the key handlers above: the holds key_down() would begin. */
enum s15_arm s15_menu_arm_of(const struct s15_menu *m, unsigned digit)
{
	if (m->screen == S15_SCR_NONE || m->keytest || m->hold ||
	    m->armed != S15_ARM_NONE)
		return S15_ARM_NONE;
	switch (m->screen) {
	case S15_SCR_SYSTEM:
		return digit == 7u ? S15_ARM_RESET :
		       digit == 2u ? S15_ARM_VOLCAL : S15_ARM_NONE;
	case S15_SCR_FACTORY:
		return digit == 5u && m->mtp == S15_MTP_OFF && !m->busy &&
		       m->osw == S15_OSW_VIEW_NONE ? S15_ARM_OS_WRITE : S15_ARM_NONE;
	case S15_SCR_FORMAT:
		return digit == 1u ? S15_ARM_FORMAT : S15_ARM_NONE;
	case S15_SCR_PACKS:
		return digit >= 1u && digit <= 7u && digit <= m->npacks ?
		       S15_ARM_PACK : S15_ARM_NONE;
	case S15_SCR_OPTION:
		return digit == 2u ? S15_ARM_OPTION : S15_ARM_NONE;
	case S15_SCR_APPROVE:
		return digit == 1u ? S15_ARM_APPROVE : S15_ARM_NONE;
	case S15_SCR_LOGO:
		return digit == 5u && m->logo.state == S15_LOGO_CUSTOM ?
		       S15_ARM_LOGO_REMOVE : S15_ARM_NONE;
	case S15_SCR_LOGO_VIEW:
		return digit == 1u ? S15_ARM_LOGO_SAVE : S15_ARM_NONE;
	case S15_SCR_OS_FILE:
		return digit == 2u ? S15_ARM_OS_INSTALL :
		       digit == 3u ? S15_ARM_OS_REMOVE : S15_ARM_NONE;
	case S15_SCR_KEY:
		if (digit == 1u && m->offer_len != 0u)
			return S15_ARM_KEY_TRUST;
		return digit == 5u && m->offer_len == 0u && m->key_set ?
		       S15_ARM_KEY_FORGET : S15_ARM_NONE;
	case S15_SCR_MAIN:
	case S15_SCR_INFO:
	case S15_SCR_SETTINGS:
	case S15_SCR_UPGRADE:
	case S15_SCR_RESULT:
	case S15_SCR_STARTING:
	case S15_SCR_INFO2:
	case S15_SCR_LOGO_DONE:
	case S15_SCR_NONE:
	case S15_SCR_DISPLAY:
	case S15_SCR_OS_FILES:
	case S15_SCR_OS_DONE:
	case S15_SCR_WARN:
	case S15_SCR_BRIDGE:
	case S15_SCR_KEY_DONE:
	case S15_SCR_BATTERY:
	case S15_SCR_POWER:
	default:
		return S15_ARM_NONE;
	}
}

/* The screen whose key steps o's setting. */
static enum s15_screen opt_screen(enum s15_opt o)
{
	return o == S15_OPT_AUTO_OFF ? S15_SCR_POWER :
	       o == S15_OPT_MTP ? S15_SCR_SETTINGS : S15_SCR_DISPLAY;
}

/* S-15.218, S-15.223: a setting put on one of its choices, changed and
 * saved as its digit's key changes and saves it, only where that key would
 * act now. */
bool s15_menu_opt_set(struct s15_menu *m, enum s15_opt o, unsigned i)
{
	if (i >= s15_menu_opt_count(o) || m->screen != opt_screen(o) || m->keytest ||
	    m->hold || m->busy || m->armed != S15_ARM_NONE)
		return false;
	if (i != s15_menu_opt(m, o))
		opt_put(m, o, i);
	return true;
}

bool s15_menu_set_scheme(struct s15_menu *m, unsigned scheme)
{
	return s15_menu_opt_set(m, S15_OPT_SCHEME, scheme);
}

/* Whether the main screen's keys would act now. */
static bool main_idle(const struct s15_menu *m)
{
	return m->screen == S15_SCR_MAIN && !m->keytest && !m->hold && !m->busy &&
	       m->armed == S15_ARM_NONE && has_os_files(m);
}

/* S-15.203 */
bool s15_menu_os_files_scan(struct s15_menu *m)
{
	if (!main_idle(m))
		return false;
	read_os_files(m);
	return true;
}

/* S-15.204 */
bool s15_menu_os_file(struct s15_menu *m, unsigned place)
{
	if (!main_idle(m) || !m->osf_read || place >= m->osf.n ||
	    !s15_os_file_path(&m->osf, place, m->osf_path, sizeof m->osf_path))
		return false;
	m->osf_at = place;
	m->osf_main = true;
	draw_os_file(m, 0u, 0u);
	return true;
}

static bool tab_screen(enum s15_screen s)
{
	return s == S15_SCR_MAIN || s == S15_SCR_SETTINGS || s == S15_SCR_SYSTEM;
}

/* The digits' route: 8 back to Main Menu (open_main()), then Main Menu's 2
 * or 5; Main Menu itself from Settings or System is their 8 alone. */
bool s15_menu_goto(struct s15_menu *m, enum s15_screen s)
{
	if (!tab_screen(m->screen) || !tab_screen(s) || m->keytest || m->hold ||
	    m->busy || m->armed != S15_ARM_NONE)
		return false;
	if (s == m->screen)
		return true;
	if (m->screen != S15_SCR_MAIN)
		open_main(m);
	if (s == S15_SCR_SETTINGS)
		draw_settings(m);
	else if (s == S15_SCR_SYSTEM)
		open_system(m);
	return true;
}

void s15_menu_keys_down(struct s15_menu *m, const uint8_t bitmap[(S15_NKEYS + 7u) / 8u])
{
	for (unsigned i = 0; i < sizeof m->down; i++)
		m->down[i] = (uint8_t)(m->down[i] | bitmap[i]);
}

/* S-15.020 */
void s15_menu_start(struct s15_menu *m)
{
	/* S-15.172: the settings as this start read them; the board
	 * fills the boot's values after s15_menu_init(). */
	m->saved = m->boot->settings;
	m->dev_mode = m->boot->settings.dev_mode;
	m->scheme = m->boot->settings.scheme;        /* S-15.173 */
	m->mtp_macos = m->boot->settings.mtp_macos;  /* S-15.174 */
	m->start_menu = m->boot->settings.start_menu; /* S-15.175 */
	m->host_link = m->boot->settings.host_link;
	m->key_set = m->boot->settings.key_set;      /* S-15.206 */
	m->power_confirm = m->boot->settings.power_confirm;	/* S-15.210 */
	m->auto_off = m->boot->settings.auto_off;	/* S-15.211 */
	m->text_size = m->boot->settings.text_size < UI_SIZE_COUNT ?
			       m->boot->settings.text_size : (uint8_t)UI_SIZE_NORMAL;	/* S-15.220 */
	m->compact = m->boot->settings.compact;	/* S-15.221 */
	m->nav = m->boot->settings.nav < UI_NAV_COUNT ? m->boot->settings.nav :
						       (uint8_t)UI_NAV_TABS;	/* S-15.223 */
	for (unsigned i = 0; i < sizeof m->down; i++)
		m->stale[i] = m->down[i];         /* S-15.013 */
	m->hold = false;	/* here: s15_menu_init() runs before the key read */
	switch (m->boot->reason) {
	case 30:
		open_upgrade(m, false);
		break;
	case 40:
		open_upgrade(m, true);
		break;
	default:
		open_main(m);
		break;
	}
}

void s15_menu_frame(const struct s15_menu *m, struct s15_frame *f)
{
	const struct s15_boot *b = m->boot;

	f->title = m->keytest ? "Key Test" : m->title;
	f->version = b->version;
	f->status = 0;
	f->slot = b->running_known ? (uint8_t)b->running_slot : S15_SLOT_UNKNOWN;
	if (m->usb == S15_USB_DISK || m->usb == S15_USB_MTP ||
	    m->usb == S15_USB_MTP_VENDOR)
		f->status |= S15_STATUS_USB;
	f->option_on = m->option_on;
	f->fatal = false;
	f->gray = s15_scheme_gray(m->scheme);  /* S-15.173 */
	/* S-15.224: Buttons is in the scheme's own colors, which for Amber
	 * and Mono are the console look's and its grays */
	f->pal = m->nav == UI_NAV_BUTTONS && m->scheme > UI_SCHEME_MONO ?
			 ui_palette((enum ui_scheme)m->scheme) : NULL;
}

void s15_menu_render(struct s15_menu *m, const struct s15_geometry *g,
		     const struct s15_draw_ops *d)
{
	struct s15_frame f;

	s15_menu_frame(m, &f);
	if (m->keytest) {
		s15_render_keytest(&m->kt, g, d, &f);
		return;
	}
	if (m->screen == S15_SCR_LOGO_VIEW && m->pic.px != NULL) {
		render_logo_view(m, g, d);
		return;
	}
	if (m->black_once) {
		/* S-15.065: cleared to black at the key test's end; the frame
		 * stays. The console follows in the next render. */
		m->black_once = false;
		m->changes++;
		s15_render_black(g, d);
		s15_render_frame(&f, g, d);
		return;
	}
	s15_render_console(&m->con, g, d, &f);
}

uint32_t s15_menu_changes(const struct s15_menu *m)
{
	return m->con.changes + m->changes;
}
