/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's view (waffle/ui/view.h), S-15.213 - S-15.219: the model
 * built from the menu's console rows, the keys and knobs turned into the
 * digit keys' events, and the motion's clock. src/core/ui/view_draw.c draws
 * the model.
 */
#include "view_priv.h"

#include "waffle/ui/lines.h"
#include "waffle/util/bytes.h"

const char *const ui_tab_names[UI_TAB_COUNT] = { "Boot", "Install", "Settings", "System" };

_Static_assert(S15_SCR_POWER < UV_PAGE_NAV && S15_SCR_NONE < UV_PAGE_NAV,
	       "a screen's page is one of the view's own");
_Static_assert(UI_SCHEME_COUNT <= UI_VIEW_ROWS, "a row a scheme");

/* The highlight and the scroll follow their targets critically damped, at
 * omega 0.075 per ms: from rest about 36 % of the way after one TE period,
 * 71 % after two, 95 % at 64 ms, and a single item's move at rest by 82 ms.
 * They are at rest once within their tolerance: SEL_EPS of 1024 an item
 * (well under a pixel of a row), and half a pixel of the scroll. */
#define SPRING_W16 4915			/* omega times 65536 */
#define SPRING_Q30 996156983u		/* exp(-omega * 1 ms) times 2^30 */
#define SPRING_MIN_MS 14u		/* past 1 / omega: the envelope falls from here */
#define SPRING_MAX_MS 1000u
#define SEL_EPS 16
#define SCROLL_SUB 16			/* t_scroll's units a pixel */
#define SCROLL_EPS 8

/* ---- what the view adds to the menu's items ---- */

static const struct uv_entry table[] = {
	/* Boot: the main screen */
	{ S15_SCR_MAIN, 7, UI_ICON_PLAY, 0, 0, "Start", NULL, NULL,
	  "Starts the installed OS", "start" },
	{ S15_SCR_MAIN, 6, UI_ICON_LIST, UV_HIDE, 9, NULL, NULL, NULL, NULL, NULL },	/* its section below */
	{ S15_SCR_MAIN, 4, UI_ICON_INFO, UV_NEXT, 2, "Device", NULL, NULL,
	  "Serials, versions, battery", NULL },
	{ S15_SCR_MAIN, 3, UI_ICON_CHIP, UV_NEXT, 3, "Device", NULL, NULL,
	  "Files, test starts, restart", NULL },
	{ S15_SCR_MAIN, 1, UI_ICON_INSTALL, UV_HIDE, 9, NULL, NULL, NULL, NULL, NULL },
	{ S15_SCR_MAIN, 2, UI_ICON_SLIDERS, UV_HIDE, 9, NULL, NULL, NULL, NULL, NULL },
	{ S15_SCR_MAIN, 5, UI_ICON_CHIP, UV_HIDE, 9, NULL, NULL, NULL, NULL, NULL },
	{ UV_PAGE_INSTALL, 1, UI_ICON_INSTALL, UV_NEXT, 0, "From a computer", NULL, NULL,
	  "From a computer over USB", NULL },
	/* Settings */
	{ S15_SCR_SETTINGS, 3, UI_ICON_HALF, UV_NEXT, 0, "Unit", NULL, NULL,
	  "Colors, rows, logo, text", NULL },
	{ S15_SCR_SETTINGS, 4, UI_ICON_POWER, UV_NEXT, 1, "Unit", NULL, NULL,
	  "Power-on and auto-off", NULL },
	{ S15_SCR_SETTINGS, 6, UI_ICON_LIST, 0, 2, "Unit", NULL, NULL,
	  "Every start opens this menu", NULL },
	{ S15_SCR_SETTINGS, 1, UI_ICON_CHIP, 0, 3, "Access", NULL, NULL,
	  "Developer menu, serial port", NULL },
	{ S15_SCR_SETTINGS, 2, UI_ICON_LOCK, UV_NO_TURN, 4, "Access", NULL, NULL,
	  "Allows bootloader updates", NULL },
	{ S15_SCR_SETTINGS, 7, UI_ICON_LINK, 0, 5, "Access", NULL, NULL,
	  "Computers may connect", NULL },
	{ S15_SCR_SETTINGS, 5, UI_ICON_FILE, 0, 6, "Access", NULL, NULL,
	  "The computer that gets files", NULL },
	{ S15_SCR_DISPLAY, 1, UI_ICON_PANES, UV_NEXT | UV_PICK, 0, NULL, NULL, NULL,
	  "How the keys and knobs work", NULL },
	{ S15_SCR_DISPLAY, 3, UI_ICON_HALF, UV_NEXT | UV_PICK, 0, NULL, NULL, NULL,
	  "Sixteen, shown as you turn", NULL },
	{ S15_SCR_DISPLAY, 5, UI_ICON_LIST, UV_CYCLE, 0, NULL, NULL, NULL,
	  "How close the rows sit", NULL },
	{ S15_SCR_DISPLAY, 6, UI_ICON_FILE, UV_NEXT, 0, NULL, NULL, NULL,
	  "Your picture at power-on", NULL },
	{ S15_SCR_DISPLAY, 7, UI_ICON_SLIDERS, UV_CYCLE, 0, NULL, NULL, NULL,
	  "Small, Normal or Large", NULL },
	{ S15_SCR_POWER, 1, UI_ICON_POWER, 0, 0, NULL, NULL, NULL,
	  "Starts only after key E5", NULL },
	{ S15_SCR_POWER, 2, UI_ICON_POWER, UV_CYCLE, 0, NULL, NULL, NULL,
	  "When nothing is touched", NULL },
	{ S15_SCR_OPTION, 2, UI_ICON_LOCK, 0, 0, NULL,
	  "Until the unit restarts.", "Turn on protected writes?",
	  "Until the unit restarts", NULL },
	{ S15_SCR_LOGO, 5, UI_ICON_WARNING, 0, 0, NULL,
	  "Back to the built-in logo.", "Remove the boot logo?",
	  "Back to the built-in logo", NULL },
	/* System */
	{ S15_SCR_SYSTEM, 1, UI_ICON_CHIP, 0, 0, "Check", NULL, NULL,
	  "Shows each key you press", NULL },
	{ S15_SCR_SYSTEM, 2, UI_ICON_SLIDERS, 0, 1, "Check",
	  "The volume knob is measured again.", "Reset the calibration?",
	  "The knob is measured again", NULL },
	{ S15_SCR_SYSTEM, 4, UI_ICON_FILE, 0, 2, "OS", NULL, NULL,
	  "Adds it to Boot's OS files", "save" },
	{ S15_SCR_SYSTEM, 3, UI_ICON_WARNING, UV_NEXT, 3, "Erase", NULL, NULL,
	  "Keeps your projects", NULL },
	{ S15_SCR_SYSTEM, 5, UI_ICON_WARNING, UV_NEXT, 4, "Erase", NULL, NULL,
	  "Erases all: reinstall after", NULL },
	{ S15_SCR_SYSTEM, 7, UI_ICON_WARNING, 0, 5, "Erase",
	  "Remove your data, packs and settings.", "Factory reset?",
	  "Removes data, packs, settings", NULL },
	{ S15_SCR_PACKS, 0, UI_ICON_FILE, UV_ANY, 0, NULL,
	  "Remove this content pack.", "Remove %s?",
	  "Removes this content pack", NULL },
	{ S15_SCR_FORMAT, 1, UI_ICON_WARNING, 0, 0, NULL,
	  "Erases all: install the firmware after.", "Format the drive?",
	  "Erases all: reinstall after", NULL },
	/* Boot's screens below it */
	{ S15_SCR_INFO, 1, UI_ICON_INFO, UV_NEXT, 0, NULL, NULL, NULL,
	  "The unit in more detail", NULL },
	{ S15_SCR_INFO, 2, UI_ICON_BATTERY, UV_NEXT, 0, NULL, NULL, NULL,
	  "Charge, voltage, health", NULL },
	{ S15_SCR_OS_FILES, 0, UI_ICON_FILE, UV_ANY | UV_NEXT, 0, NULL, NULL, NULL,
	  "Boot once, install, remove", NULL },
	{ S15_SCR_OS_FILE, 1, UI_ICON_PLAY, 0, 0, NULL, NULL, NULL,
	  "Writes nothing", "start" },
	{ S15_SCR_OS_FILE, 2, UI_ICON_INSTALL, 0, 0, NULL,
	  "Replaces the OS at restart.", "Install this OS file?",
	  "Becomes the installed OS", NULL },
	{ S15_SCR_OS_FILE, 3, UI_ICON_WARNING, 0, 0, NULL,
	  "Delete the file from the drive.", "Remove this OS file?",
	  "Deletes the file", NULL },
	{ S15_SCR_FACTORY, 2, UI_ICON_LINK, 0, 0, NULL, NULL, NULL,
	  "Shares the drive over USB", "share" },
	{ S15_SCR_FACTORY, 3, UI_ICON_PLAY, 0, 0, NULL, NULL, NULL,
	  "Writes nothing", "start" },
	{ S15_SCR_FACTORY, 4, UI_ICON_LINK, 0, 0, NULL, NULL, NULL,
	  "No key press on the unit", NULL },
	{ S15_SCR_FACTORY, 5, UI_ICON_INSTALL, 0, 0, NULL,
	  "Replaces the OS at restart.", "Write /os.ldr as the OS?",
	  "Becomes the installed OS", NULL },
	{ S15_SCR_FACTORY, 6, UI_ICON_POWER, 0, 0, NULL, NULL, NULL,
	  "Starts the unit again", "restart" },
	{ S15_SCR_FACTORY, 7, UI_ICON_LOCK, UV_NEXT, 0, NULL, NULL, NULL,
	  "A computer that needs no hold", NULL },
	{ S15_SCR_KEY, 1, UI_ICON_LOCK, 0, 0, NULL,
	  "Save this key for trusted sessions.", "Trust this key?",
	  "Later sessions need no hold", NULL },
	{ S15_SCR_KEY, 5, UI_ICON_WARNING, 0, 0, NULL,
	  "Remove the stored key.", "Forget the key?",
	  "Later sessions need a hold", NULL },
	{ S15_SCR_APPROVE, 1, UI_ICON_LINK, 0, 0, NULL, NULL, "Allow this computer?",
	  "It may change this unit", NULL },
	/* the upgrade screen and its selection */
	{ S15_SCR_UPGRADE, 1, UI_ICON_INSTALL, 0, 0, NULL, "Install the rows at Yes.", "%s?",
	  "Installs the rows at Yes", "" },
	{ S15_SCR_UPGRADE, 6, UI_ICON_POWER, 0, 0, NULL, NULL, NULL,
	  "Starts the unit again", "restart" },
};

const struct uv_entry *uv_lookup(unsigned page, unsigned digit)
{
	for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
		const struct uv_entry *e = &table[i];

		if (e->page == page && (e->digit == digit || (e->flags & UV_ANY) != 0u))
			return e;
	}
	return NULL;
}

const char *uv_name(const struct ui_view *v)
{
	static const char *const names[] = {
		[S15_SCR_MAIN] = "Boot",
		[S15_SCR_PACKS] = "Packs",
		[S15_SCR_INFO] = "Device info",
		[S15_SCR_SYSTEM] = "System",
		[S15_SCR_SETTINGS] = "Settings",
		[S15_SCR_FACTORY] = "Developer",
		[S15_SCR_UPGRADE] = "Install",
		[S15_SCR_RESULT] = "Result",
		[S15_SCR_STARTING] = "Starting",
		[S15_SCR_INFO2] = "More info",
		[S15_SCR_OPTION] = "Protected",
		[S15_SCR_APPROVE] = "Computer",
		[S15_SCR_FORMAT] = "Format drive",
		[S15_SCR_DISPLAY] = "Display",
		[S15_SCR_LOGO] = "Boot logo",
		[S15_SCR_LOGO_VIEW] = "Boot logo",
		[S15_SCR_LOGO_DONE] = "Boot logo",
		[S15_SCR_OS_FILES] = "OS files",
		[S15_SCR_OS_FILE] = "OS file",
		[S15_SCR_OS_DONE] = "OS file",
		[S15_SCR_WARN] = "Warning",
		[S15_SCR_BRIDGE] = "Bridge",
		[S15_SCR_KEY] = "Trusted key",
		[S15_SCR_KEY_DONE] = "Trusted key",
		[S15_SCR_BATTERY] = "Battery",
		[S15_SCR_POWER] = "Power",
	};
	const char *s;

	if (v->pick != UI_PICK_NONE)
		return v->pick == UI_PICK_NAV ? "Navigation" : "Color scheme";
	if (v->page == S15_SCR_FACTORY && v->menu->osw != S15_OSW_VIEW_NONE)
		return "Write OS";
	if (v->page == S15_SCR_FACTORY && v->menu->mtp != S15_MTP_OFF)
		return "Files by USB";
	s = v->page < sizeof names / sizeof names[0] ? names[v->page] : NULL;
	return s != NULL ? s : "";
}

/* ---- small helpers ---- */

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

/* n characters of s into out (cap bytes), ended. */
void uv_copy(char *out, size_t cap, const char *s, size_t n)
{
	if (cap == 0u)
		return;
	if (n > cap - 1u)
		n = cap - 1u;
	wb_copy((uint8_t *)out, (const uint8_t *)s, n);
	out[n] = '\0';
}

/* s appended to out (cap bytes). */
void uv_append(char *out, size_t cap, const char *s, size_t n)
{
	size_t at = wb_strlen(out);

	if (at + 1u < cap)
		uv_copy(out + at, cap - at, s, n);
}

static bool same(const char *a, size_t n, const char *b)
{
	return wb_strlen(b) == n && wb_equal((const uint8_t *)a, (const uint8_t *)b, n);
}

static bool ends_with(const char *a, size_t n, const char *b)
{
	const size_t k = wb_strlen(b);

	return n >= k && wb_equal((const uint8_t *)a + n - k, (const uint8_t *)b, k);
}

static bool starts_with(const char *a, size_t n, const char *b)
{
	const size_t k = wb_strlen(b);

	return n >= k && wb_equal((const uint8_t *)a, (const uint8_t *)b, k);
}

/* The length of s's first tab-separated part from `from`. */
size_t uv_part(const char *s, size_t n, size_t from)
{
	size_t i = from;

	while (i < n && s[i] != '\t')
		i++;
	return i - from;
}

/* "D Label": its digit, 1 to 8, or 0. */
static unsigned lead_digit(const char *s, size_t n)
{
	if (n >= 1u && s[0] >= '1' && s[0] <= '8' && (n == 1u || s[1] == ' ' || s[1] == '\t'))
		return (unsigned)(s[0] - '0');
	return 0;
}

/* ---- the tween ---- */

void uv_tween(struct ui_tween *t, int32_t from, int32_t to, uint32_t now, unsigned ms,
		  bool motion)
{
	t->from = motion ? from : to;
	t->to = to;
	t->vel = 0;
	t->t0 = now;
	t->dur = (uint16_t)(motion ? ms : 0u);
	t->spring = false;
}

static bool tween_done(const struct ui_tween *t, uint32_t now)
{
	return t->dur == 0u || now - t->t0 >= t->dur;
}

/* x shifted right by k, toward zero. */
static int64_t shr(int64_t x, unsigned k)
{
	return x >= 0 ? (int64_t)((uint64_t)x >> k) : -(int64_t)((uint64_t)-x >> k);
}

/* x / 16 to the nearest, halves up. */
static int32_t round16(int64_t x)
{
	const int64_t y = x + 8;

	return (int32_t)(y >= 0 ? (int64_t)((uint64_t)y >> 4) : -(int64_t)(((uint64_t)-y + 15u) >> 4));
}

/* exp(-omega * ms) times 2^30. */
static uint64_t decay(uint32_t ms)
{
	uint64_t r = 1u << 30, b = SPRING_Q30;

	if (ms > 4u * SPRING_MAX_MS)
		return 0;
	while (ms != 0u) {
		if ((ms & 1u) != 0u)
			r = r * b >> 30;
		b = b * b >> 30;
		ms >>= 1;
	}
	return r;
}

/*
 * A spring's offset from `to` and its velocity, ms after t0: x(t) = (a +
 * b t) e^(-omega t), a = from - to, b = vel + omega a. pos and vel times 16
 * and 65536.
 */
static void spring_at(const struct ui_tween *t, uint32_t ms, int64_t *pos16, int64_t *vel16)
{
	const int64_t a = (int64_t)t->from - t->to;
	const int64_t b = (int64_t)t->vel + SPRING_W16 * a;	/* units a ms, times 65536 */
	const int64_t e = (int64_t)decay(ms);
	const int64_t p = a * 65536 + b * ms;			/* a + b t, times 65536 */

	*pos16 = shr(shr(p, 12) * e, 30);
	*vel16 = shr(shr(b - SPRING_W16 * shr(p, 16), 4) * e, 26);
}

/* When a spring from offset a with velocity vel (times 65536) stays within
 * eps of its target: its envelope (|a| + |b| t) e^(-omega t), falling from
 * 1 / omega on. */
static uint16_t spring_dur(int64_t a, int64_t vel, int32_t eps)
{
	const int64_t b = vel + SPRING_W16 * a;
	const uint64_t ua = (uint64_t)(a < 0 ? -a : a), ub = (uint64_t)(b < 0 ? -b : b);
	uint64_t e = 1u << 30;

	for (uint32_t ms = 0; ms < SPRING_MAX_MS; ms++) {
		const uint64_t env = ((ua * 65536u + ub * ms) >> 12) * e >> 30;	/* times 16 */

		if (ms >= SPRING_MIN_MS && env < (uint64_t)eps * 16u)
			return (uint16_t)ms;
		e = e * SPRING_Q30 >> 30;
	}
	return (uint16_t)SPRING_MAX_MS;
}

int32_t ui_tween_at(const struct ui_tween *t, uint32_t now)
{
	int64_t p, q;

	if (tween_done(t, now))
		return t->to;
	if (t->spring) {
		int64_t pos16, vel16;

		spring_at(t, now - t->t0, &pos16, &vel16);
		return t->to + round16(pos16);
	}
	/* a cubic ease out: 1 - (1 - p)^3 */
	p = (int64_t)(now - t->t0) * UV_FULL / t->dur;
	q = UV_FULL - p;
	p = UV_FULL - q * q / UV_FULL * q / UV_FULL;
	return t->from + (int32_t)(((int64_t)t->to - t->from) * p / UV_FULL);
}

/* Retarget from where it is now. */
void uv_retarget(struct ui_tween *t, int32_t to, uint32_t now, unsigned ms, bool motion)
{
	if (t->to == to)
		return;
	uv_tween(t, ui_tween_at(t, now), to, now, ms, motion);
}

/* The spring toward to from where it is now, its velocity kept. */
static void follow(struct ui_tween *t, int32_t to, uint32_t now, int32_t eps, bool motion)
{
	int64_t pos16 = 0, vel16 = 0;
	int32_t from;

	if (t->to == to)
		return;
	if (!motion) {
		uv_tween(t, to, to, now, 0, false);
		return;
	}
	from = ui_tween_at(t, now);
	if (t->spring && !tween_done(t, now)) {
		spring_at(t, now - t->t0, &pos16, &vel16);
		from = t->to + round16(pos16);
	}
	t->from = from;
	t->vel = (int32_t)vel16;
	t->to = to;
	t->t0 = now;
	t->spring = true;
	t->dur = spring_dur((int64_t)from - to, vel16, eps);
}

/* A change besides the motions: the next frame in each buffer is drawn
 * whole. */
void uv_touch(struct ui_view *v)
{
	v->changes++;
	v->epoch++;
}

/* ---- keys ---- */

/* A key of digit d (1 to 8) that is no knob click, or WB_KEY_NONE. */
static unsigned key_of(const struct wb_device *dev, unsigned d)
{
	if (d < 1u || d > 8u)
		return WB_KEY_NONE;
	for (unsigned i = 0; i < 3u; i++) {
		const unsigned k = dev->keys.digit[d - 1u][i];

		if (k != WB_KEY_NONE && !(d <= 4u && i == dev->keys.digit_knob))
			return k;
	}
	return WB_KEY_NONE;
}

/* M1 to M4: 0 to 3, or -1. */
static int m_of(const struct wb_device *dev, unsigned key)
{
	for (unsigned i = 0; i < 4u; i++)
		if (dev->keys.digit[i][0] == key && dev->keys.digit_knob != 0u)
			return (int)i;
	return -1;
}

/* A knob's click: 0 to 3, or -1. */
static int click_of(const struct wb_device *dev, unsigned key)
{
	for (unsigned i = 0; i < 4u; i++)
		if (dev->keys.digit[i][dev->keys.digit_knob] == key)
			return (int)i;
	return -1;
}

void uv_send(struct ui_view *v, unsigned key, bool down)
{
	if (key == WB_KEY_NONE)
		return;
	if (v->emit != NULL)
		v->emit(v->emit_ctx, key, down);
	else
		s15_menu_event(v->menu, key, down);
}

void uv_press(struct ui_view *v, unsigned d)
{
	const unsigned k = key_of(v->dev, d);

	uv_send(v, k, true);
	uv_send(v, k, false);
}

/* ---- the hold's state ---- */

bool uv_select_shown(const struct ui_view *v)
{
	return v->select != NULL && v->menu->screen == S15_SCR_UPGRADE &&
	       v->select->choice == S15_SELECT_WAIT;
}

/* A hold under way, the menu's or the selection's. */
bool uv_armed(const struct ui_view *v)
{
	return v->menu->armed != S15_ARM_NONE || (uv_select_shown(v) && v->select->holding);
}

/* Whether a key down of digit d starts a hold now. */
bool uv_hold_digit(const struct ui_view *v, unsigned d)
{
	if (uv_select_shown(v))
		return d == 1u && (v->select->prompt || v->select->selected != 0u);
	return s15_menu_arm_of(v->menu, d) != S15_ARM_NONE;
}

unsigned uv_hold_left(const struct ui_view *v)
{
	if (v->menu->armed != S15_ARM_NONE)
		return v->menu->arm_left;
	return ((100u - ui_view_hold_fill(v)) * (S15_HOLD_MS / 1000u) + 99u) / 100u;
}

unsigned ui_view_hold_fill(const struct ui_view *v)
{
	if (v->menu->armed != S15_ARM_NONE)
		return v->menu->arm_fill;
	if (uv_select_shown(v) && v->select->holding)
		return s15_select_fill(v->select, v->now);
	return 0;
}

/* ---- the styles (S-15.223) ---- */

/* NULL: Tabs, whose own way this file is. */
static const struct uv_style *style_of(unsigned nav)
{
	return nav == UI_NAV_PAGES ? &uv_pages :
	       nav == UI_NAV_KNOB ? &uv_knob :
	       nav == UI_NAV_UNFOLD ? &uv_unfold : NULL;
}

/* ---- the model ---- */

/* Every screen in the Buttons style (S-15.224), and the menu's own few. */
static bool passthrough(const struct s15_menu *m)
{
	return m->nav == UI_NAV_BUTTONS || m->keytest || m->black_once ||
	       (m->screen == S15_SCR_LOGO_VIEW && m->pic.px != NULL && m->nav != UI_NAV_TABS);
}

static bool no_keys(enum s15_screen s)
{
	return s == S15_SCR_STARTING || s == S15_SCR_BRIDGE || s == S15_SCR_NONE;
}

bool uv_top_page(unsigned page)
{
	return page == S15_SCR_MAIN || page == UV_PAGE_INSTALL || page == S15_SCR_SETTINGS ||
	       page == S15_SCR_SYSTEM;
}

/* The tab a screen is under; MAIN keeps Boot or Install. */
static enum ui_tab tab_of(enum s15_screen s, enum ui_tab now)
{
	switch (s) {
	case S15_SCR_MAIN:
		return now == UI_TAB_INSTALL ? UI_TAB_INSTALL : UI_TAB_BOOT;
	case S15_SCR_SETTINGS:
	case S15_SCR_DISPLAY:
	case S15_SCR_POWER:
	case S15_SCR_OPTION:
	case S15_SCR_LOGO:
	case S15_SCR_LOGO_VIEW:
	case S15_SCR_LOGO_DONE:
		return UI_TAB_SETTINGS;
	case S15_SCR_SYSTEM:
	case S15_SCR_PACKS:
	case S15_SCR_FORMAT:
	case S15_SCR_RESULT:
		return UI_TAB_SYSTEM;
	case S15_SCR_UPGRADE:
		return UI_TAB_INSTALL;
	case S15_SCR_INFO:
	case S15_SCR_INFO2:
	case S15_SCR_BATTERY:
	case S15_SCR_OS_FILES:
	case S15_SCR_OS_FILE:
	case S15_SCR_OS_DONE:
	case S15_SCR_FACTORY:
	case S15_SCR_KEY:
	case S15_SCR_KEY_DONE:
		return UI_TAB_BOOT;
	case S15_SCR_STARTING:
	case S15_SCR_NONE:
	case S15_SCR_APPROVE:
	case S15_SCR_WARN:
	case S15_SCR_BRIDGE:
	default:
		return now;
	}
}

struct ui_row *uv_new_row(struct ui_view *v, enum ui_row_kind kind, enum s15_style st)
{
	struct ui_row *r;

	if (v->nrows >= UI_VIEW_ROWS)
		return NULL;
	r = &v->row[v->nrows++];
	wb_fill((uint8_t *)r, 0, sizeof *r);
	r->kind = (uint8_t)kind;
	r->style = (uint8_t)st;
	r->icon = UI_NO_ICON;
	return r;
}

/* An item row from "D Label[\tHint]" (or a pick's "D Label\tDetail\tState"). */
static void add_item(struct ui_view *v, unsigned page, enum s15_style st, const char *s, size_t n,
		     uint8_t holds)
{
	const unsigned d = lead_digit(s, n);
	const bool pick = st == S15_ST_PICK || st == S15_ST_PICK_ON;
	/* the selection's rows are its own, not the screen's items */
	const struct uv_entry *e = pick ? NULL : uv_lookup(page, d);
	const char *label = s + 2;
	size_t ln = n >= 2u ? uv_part(s, n, 2) : 0u;
	const char *hint = label + ln + 1;
	size_t hn = 2u + ln < n ? n - 3u - ln : 0u;
	struct ui_row *r;

	if (e != NULL && (e->flags & UV_HIDE) != 0u)
		return;
	r = uv_new_row(v, UI_ROW_ITEM, st);
	if (r == NULL)
		return;
	r->digit = (uint8_t)d;
	r->key = (uint8_t)d;	/* the console row's own digit (S-15.219) */
	r->entry = e;
	if (ends_with(label, ln, s15_hold_named))
		ln -= wb_strlen(s15_hold_named);
	uv_copy(r->text, sizeof r->text, label, ln);
	if (e != NULL) {
		r->icon = e->icon;
		r->section = e->section;
		r->help = e->help;
	}
	r->care = st == S15_ST_ITEM_ON;
	if (pick) {
		const size_t dn = uv_part(hint, hn, 0);

		r->value = UI_VAL_PICK;
		r->on = st == S15_ST_PICK_ON;
		uv_append(r->text, sizeof r->text, "\t", 1);
		uv_append(r->text, sizeof r->text, hint, dn);
		return;
	}
	if (st == S15_ST_ARMED || (holds & (1u << d)) != 0u) {
		r->value = UI_VAL_HOLD;
		/* a hint left over is the help when the table has none */
		if (r->help == NULL && hn != 0u) {
			uv_append(r->text, sizeof r->text, "\t", 1);
			uv_append(r->text, sizeof r->text, hint, hn);
		}
		return;
	}
	if (hn != 0u) {
		uv_append(r->text, sizeof r->text, "\t", 1);
		uv_append(r->text, sizeof r->text, hint, hn);
	}
	if ((same(hint, hn, "On") || same(hint, hn, "Off")) &&
	    (e == NULL || (e->flags & UV_CYCLE) == 0u)) {
		r->value = UI_VAL_SWITCH;
		r->on = same(hint, hn, "On");
		r->turn = e == NULL || (e->flags & UV_NO_TURN) == 0u;
	} else if (e != NULL && (e->flags & UV_NEXT) != 0u) {
		r->value = UI_VAL_NEXT;
	} else if (hn != 0u) {
		r->value = UI_VAL_TEXT;
	}
}

/* The text after "8 " of a back row: "Back" for "Back to ...". */
static void back_label(struct ui_soft *k, const char *s, size_t n)
{
	k->kind = UI_SOFT_BACK;
	k->digit = 8;
	if (n > 2u && starts_with(s + 2, n - 2u, "Back"))
		uv_copy(k->label, sizeof k->label, "Back", 4);
	else if (n > 2u)
		uv_copy(k->label, sizeof k->label, s + 2, n - 2u);
	else
		uv_copy(k->label, sizeof k->label, "Back", 4);
}

/* A keys row: each backquoted digit with the words after it becomes a soft
 * key; a digit after "+" (a chord) and other spans stay text. */
static void add_keys(struct ui_view *v, const char *s, size_t n, struct ui_soft act[4],
		     unsigned *nact)
{
	char rest[S15_LINE + 1u];
	size_t i = 0, o = 0;

	while (i < n) {
		bool chord = false;
		unsigned d = 0;

		if (s[i] == '`' && i + 2u < n && s[i + 2] == '`')
			d = lead_digit(s + i + 1, 1);
		for (size_t j = o; j > 0u; j--) {
			if (rest[j - 1u] == ' ')
				continue;
			chord = rest[j - 1u] == '+';
			break;
		}
		if (d != 0u && !chord && *nact < 4u) {
			size_t a = i + 3u, b;

			while (a < n && s[a] == ' ')
				a++;
			b = a;
			/* the words run to the next span or two spaces */
			while (b < n && s[b] != '`' &&
			       !(b + 2u < n && s[b] == ' ' && s[b + 1] == ' '))
				b++;
			if (ends_with(s + a, b - a, s15_hold_named))
				b -= wb_strlen(s15_hold_named);
			act[*nact].kind = UI_SOFT_KEY;
			act[*nact].digit = (uint8_t)d;
			uv_copy(act[*nact].label, sizeof act[*nact].label, s + a, b - a);
			(*nact)++;
			i = b;
			while (i < n && s[i] == ' ')
				i++;
			continue;
		}
		if (s[i] != '`' && o < S15_LINE)
			rest[o++] = s[i];
		i++;
	}
	while (o > 0u && rest[o - 1u] == ' ')
		o--;
	if (o != 0u) {
		struct ui_row *r = uv_new_row(v, UI_ROW_TEXT, S15_ST_TEXT);

		if (r != NULL)
			uv_copy(r->text, sizeof r->text, rest, o);
	}
}

/* Content first, then items by their table rank. */
static unsigned rank(unsigned page, const struct ui_row *r)
{
	const struct uv_entry *e = uv_lookup(page, r->digit);

	if (r->kind != UI_ROW_ITEM)
		return 0;
	return 1u + (e != NULL ? e->rank : 99u);
}

/* Items by their table rank, content first, gaps dropped (the top pages). */
static void order(struct ui_view *v, unsigned page)
{
	unsigned w = 0;

	for (unsigned i = 0; i < v->nrows; i++)
		if (v->row[i].kind != UI_ROW_GAP)
			v->row[w++] = v->row[i];
	v->nrows = w;
	for (unsigned i = 1; i < v->nrows; i++)
		for (unsigned j = i; j > 0u; j--) {
			struct ui_row t;

			if (rank(page, &v->row[j - 1u]) <= rank(page, &v->row[j]))
				break;
			t = v->row[j - 1u];
			v->row[j - 1u] = v->row[j];
			v->row[j] = t;
		}
}

/* The console's rows as the model's. */
static void build_console(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
			  unsigned *nact)
{
	const struct s15_console *con = &v->menu->con;
	const bool top = uv_top_page(page);

	for (unsigned i = 0; i < con->count; i++) {
		size_t n;
		const char *s = s15_console_row(con, i, &n);
		const enum s15_style st = s15_console_row_style(con, i);
		struct ui_row *r;

		switch (st) {
		case S15_ST_ITEM:
		case S15_ST_ITEM_ON:
		case S15_ST_ARMED:
		case S15_ST_PICK:
		case S15_ST_PICK_ON:
			if (lead_digit(s, n) == 8u) {
				if (!top)
					back_label(&v->soft[0], s, n);
				break;
			}
			if (lead_digit(s, n) == 0u)
				goto text;
			add_item(v, page, st, s, n, holds);
			break;
		case S15_ST_BACK:
			if (!top)
				back_label(&v->soft[0], s, n);
			break;
		case S15_ST_DIM:
			if (same(s, n, s15_hold_line))
				break;	/* the hold's chip and sheet say it */
			goto text;
		case S15_ST_KEYS:
			add_keys(v, s, n, act, nact);
			break;
		case S15_ST_STEP_RUN:
			if (starts_with(s, n, "Release to cancel\t"))
				break;	/* the hold's bar: the sheet shows it */
			goto text;
		case S15_ST_TEXT:
		case S15_ST_HEAD:
		case S15_ST_OK:
		case S15_ST_WARN:
		case S15_ST_ERROR:
		case S15_ST_KV:
		case S15_ST_STEP_OK:
		case S15_ST_STEP_SKIP:
		case S15_ST_STEP_FAIL:
		case S15_ST_PICK_OFF:
		case S15_ST_COUNT:
		default:
		text:
			if (n == 0u && st == S15_ST_TEXT) {
				if (v->nrows != 0u && v->row[v->nrows - 1u].kind != UI_ROW_GAP)
					(void)uv_new_row(v, UI_ROW_GAP, st);
				break;
			}
			r = uv_new_row(v, UI_ROW_TEXT, st);
			if (r == NULL)
				break;
			if (st == S15_ST_PICK_OFF && lead_digit(s, n) != 0u) {
				s += 2;
				n = n >= 2u ? n - 2u : 0u;
			}
			uv_copy(r->text, sizeof r->text, s, n);
			break;
		}
	}
	while (v->nrows != 0u && v->row[v->nrows - 1u].kind == UI_ROW_GAP)
		v->nrows--;
	if (top)
		order(v, page);
}

/* The Install page: Main Menu's 1 alone. */
static void build_install(struct ui_view *v)
{
	const struct s15_console *con = &v->menu->con;

	for (unsigned i = 0; i < con->count; i++) {
		size_t n;
		const char *s = s15_console_row(con, i, &n);
		const enum s15_style st = s15_console_row_style(con, i);

		if (st == S15_ST_ITEM && lead_digit(s, n) == 1u)
			add_item(v, UV_PAGE_INSTALL, st, s, n, 0);
	}
}

static enum s15_opt pick_opt(const struct ui_view *v)
{
	return v->pick == UI_PICK_NAV ? S15_OPT_NAV : S15_OPT_SCHEME;
}

/* S-15.218, S-15.223: a picker: a row a choice, the one in force marked;
 * back on M1, Select on M4. */
static void build_pick(struct ui_view *v)
{
	const enum s15_opt o = pick_opt(v);

	for (unsigned i = 0; i < s15_menu_opt_count(o); i++) {
		struct ui_row *r = uv_new_row(v, UI_ROW_ITEM, S15_ST_ITEM);
		const char *name = s15_menu_opt_name(o, i);

		if (r == NULL)
			break;
		uv_copy(r->text, sizeof r->text, name, wb_strlen(name));
		r->digit = (uint8_t)(i + 1u);
		r->icon = o == S15_OPT_NAV ? UI_ICON_PANES : UI_ICON_HALF;
		if (i == s15_menu_opt(v->menu, o)) {
			uv_append(r->text, sizeof r->text, "\tIn use", 7);
			r->value = UI_VAL_TEXT;
		}
	}
	v->soft[0].kind = UI_SOFT_BACK;
	v->soft[0].digit = 8;	/* the number key 8 is the menu's: Display's back */
	uv_copy(v->soft[0].label, sizeof v->soft[0].label, "Back", 4);
}

/* Section headings where an item's differs from the item's before it. */
static void sections(struct ui_view *v)
{
	const char *last = NULL;

	for (unsigned i = 0; i < v->nrows; i++) {
		struct ui_row *r = &v->row[i];

		if (r->kind != UI_ROW_ITEM)
			continue;
		if (r->section == last)
			r->section = NULL;
		else
			last = r->section;
	}
}

/* The soft keys: back on M1, Select on M4, a keys row's digits between. */
static void soft_keys(struct ui_view *v, const struct ui_soft act[4], unsigned nact)
{
	unsigned at = 1;

	if (v->nitems != 0u) {
		v->soft[3].kind = UI_SOFT_SELECT;
		uv_copy(v->soft[3].label, sizeof v->soft[3].label, "Select", 6);
	}
	for (unsigned i = 0; i < nact; i++) {
		struct ui_soft k = act[i];

		if (k.digit == 8u) {
			if (v->soft[0].kind == UI_SOFT_NONE) {
				v->soft[0] = k;
				v->soft[0].kind = UI_SOFT_BACK;
			}
			continue;
		}
		if (uv_hold_digit(v, k.digit))
			k.kind = UI_SOFT_HOLD;
		if (k.kind == UI_SOFT_HOLD && v->soft[3].kind == UI_SOFT_NONE) {
			v->soft[3] = k;
			continue;
		}
		while (at < 3u && v->soft[at].kind != UI_SOFT_NONE)
			at++;
		if (at < 3u)
			v->soft[at++] = k;
		else if (v->soft[3].kind == UI_SOFT_NONE)
			v->soft[3] = k;
	}
}

unsigned ui_view_selected(const struct ui_view *v)
{
	return v->sel < v->nitems ? v->row[v->item[v->sel]].digit : 0u;
}

enum ui_tab ui_view_tab(const struct ui_view *v)
{
	return v->tab;
}

unsigned ui_view_sheet(const struct ui_view *v)
{
	return v->sheet;
}

static void close_sheet(struct ui_view *v)
{
	if (v->sheet == 0u)
		return;
	v->sheet = 0;
	v->sheet_armed = false;
	uv_retarget(&v->t_sheet, 0, v->now, UV_SHEET_MS, v->motion);
	uv_touch(v);
}

/* The highlight glides to the new item from wherever it is, a glide under
 * way included. */
void uv_set_sel(struct ui_view *v, unsigned sel)
{
	if (sel >= v->nitems)
		return;
	if (sel != v->sel) {
		v->sel = sel;
		v->scroll_free = false;	/* the list follows the selection again */
		follow(&v->t_sel, (int32_t)sel * UV_FULL, v->now, SEL_EPS, v->motion);
		uv_touch(v);
	}
	v->sel_digit[v->page % UI_VIEW_SCREENS] = (uint8_t)ui_view_selected(v);
}

static void open_sheet(struct ui_view *v, const struct ui_row *r);
static bool hold_running(const struct ui_view *v, int i);
static bool sel_seen(const struct ui_view *v);

/* Device Info: the running slot and whether the drive is shared over USB,
 * after the menu's values (the console look's bars show them). */
static void slot_row(struct ui_view *v)
{
	struct s15_frame f;
	struct s15_buf b;
	unsigned at = 0;

	if (v->nrows >= UI_VIEW_ROWS)
		return;
	for (unsigned i = 0; i < v->nrows; i++)
		if (v->row[i].kind == UI_ROW_TEXT && v->row[i].style == S15_ST_KV)
			at = i + 1u;
	s15_menu_frame(v->menu, &f);
	s15_buf_init(&b);
	s15_buf_str(&b, "Running\t");
	if (f.slot == S15_SLOT_UNKNOWN) {
		s15_buf_str(&b, "Unknown");
	} else {
		s15_buf_str(&b, "Slot ");
		s15_buf_dec(&b, s15_slot_number(f.slot));
	}
	s15_buf_str(&b, (f.status & S15_STATUS_USB) != 0u ? "\tUSB\tDrive shared" : "\tUSB\tOff");
	for (unsigned i = v->nrows; i > at; i--)
		v->row[i] = v->row[i - 1u];
	v->nrows++;
	wb_fill((uint8_t *)&v->row[at], 0, sizeof v->row[at]);
	v->row[at].kind = UI_ROW_TEXT;
	v->row[at].style = S15_ST_KV;
	v->row[at].icon = UI_NO_ICON;
	uv_copy(v->row[at].text, sizeof v->row[at].text, b.s, b.n);
}

/* The main screen's OS files (S-15.203): read once a frame of the screen
 * went out, so that the read never holds back its first frame, and again
 * when the screen comes back from one below it. */
enum { OSF_WANT, OSF_SHOWN, OSF_READ };

static const char osf_section[] = "OS files";

static struct ui_row *osf_text(struct ui_view *v, enum s15_style st, const char *s, size_t n)
{
	struct ui_row *r = uv_new_row(v, UI_ROW_TEXT, st);

	if (r != NULL)
		uv_copy(r->text, sizeof r->text, s, n);
	return r;
}

/* The section at the bottom of the main screen: a row a file, as the OS
 * Files screen lists them, or what that screen says in their place. */
static void osf_rows(struct ui_view *v)
{
	const struct s15_menu *m = v->menu;
	const struct s15_os_files *l = &m->osf;
	const unsigned first = v->nrows;
	struct s15_buf b, name, size;

	if (m->env->os_files == NULL || m->env->os_file == NULL)
		return;
	if (!v->osf_known) {
		(void)osf_text(v, S15_ST_DIM, "Reading /os...", 14);
	} else if (!m->osf_read) {
		(void)osf_text(v, S15_ST_ERROR, s15_os_files_unread, wb_strlen(s15_os_files_unread));
	} else if (l->n == 0u) {
		const char *none = l->more != 0u ? s15_os_files_long : s15_os_files_none;

		(void)osf_text(v, S15_ST_TEXT, none, wb_strlen(none));
		(void)osf_text(v, S15_ST_DIM, s15_os_files_how, wb_strlen(s15_os_files_how));
	} else {
		for (unsigned i = 0; i < l->n; i++) {
			struct ui_row *r = uv_new_row(v, UI_ROW_ITEM, S15_ST_ITEM);

			if (r == NULL)
				break;
			s15_name_text(&name, l->name[i], 36u);
			s15_size_text(&size, l->size[i]);
			s15_buf_init(&b);
			s15_buf_str(&b, name.s);
			s15_buf_str(&b, "\t");
			s15_buf_str(&b, size.s);
			uv_copy(r->text, sizeof r->text, b.s, b.n);
			r->digit = (uint8_t)(UI_VIEW_FILE + i);
			r->icon = UI_ICON_FILE;
			r->value = UI_VAL_NEXT;
		}
		if (l->more != 0u) {
			s15_buf_init(&b);
			s15_buf_str(&b, "/os: the first ");
			s15_buf_dec(&b, l->n);
			s15_buf_str(&b, " of ");
			s15_buf_dec(&b, l->n + l->more);
			(void)osf_text(v, S15_ST_DIM, b.s, b.n);
		}
	}
	if (v->nrows > first)
		v->row[first].section = osf_section;
}

void uv_page_rows(struct ui_view *v, unsigned page, uint8_t holds, struct ui_soft act[4],
		  unsigned *nact)
{
	if (page == UV_PAGE_INSTALL)
		build_install(v);
	else if (page == UV_PAGE_SCHEMES || page == UV_PAGE_NAV)
		build_pick(v);
	else
		build_console(v, page, holds, act, nact);
	if (v->no_keys) {
		/* no key acts: the items are left out */
		unsigned w = 0;

		for (unsigned i = 0; i < v->nrows; i++)
			if (v->row[i].kind == UI_ROW_TEXT)
				v->row[w++] = v->row[i];
		v->nrows = w;
	}
	if (page == S15_SCR_MAIN && !v->no_keys)
		osf_rows(v);
	if (page == S15_SCR_INFO)
		slot_row(v);
}

void uv_no_sections(struct ui_view *v)
{
	for (unsigned i = 0; i < v->nrows; i++)
		v->row[i].section = NULL;
}

/* The content rows after the first item, before it. */
static void says_first(struct ui_view *v)
{
	unsigned w = 0;

	while (w < v->nrows && v->row[w].kind != UI_ROW_ITEM)
		w++;
	for (unsigned i = w; i < v->nrows; i++) {
		const struct ui_row t = v->row[i];

		if (t.kind != UI_ROW_TEXT)
			continue;
		for (unsigned j = i; j > w; j--)
			v->row[j] = v->row[j - 1u];
		v->row[w++] = t;
	}
}

void uv_act_rows(struct ui_view *v, unsigned page, uint8_t holds, const struct ui_soft act[4],
		 unsigned nact)
{
	for (unsigned i = 0; i < nact; i++) {
		const struct uv_entry *e = uv_lookup(page, act[i].digit);
		struct ui_row *r;
		bool there = false;

		if (act[i].digit == 8u) {
			if (v->soft[0].kind == UI_SOFT_NONE)
				v->soft[0] = act[i];
			continue;
		}
		for (unsigned k = 0; k < v->nrows; k++)
			if (v->row[k].kind == UI_ROW_ITEM && v->row[k].digit == act[i].digit)
				there = true;
		r = there ? NULL : uv_new_row(v, UI_ROW_ITEM, S15_ST_ITEM);
		if (r == NULL)
			continue;
		r->digit = act[i].digit;
		r->key = act[i].digit;
		uv_copy(r->text, sizeof r->text, act[i].label, wb_strlen(act[i].label));
		r->entry = e;
		if (e != NULL) {
			r->icon = e->icon;
			r->help = e->help;
		}
		if ((holds & (1u << r->digit)) != 0u)
			r->value = UI_VAL_HOLD;
	}
	if (page == S15_SCR_FACTORY || page == S15_SCR_OS_FILE)
		says_first(v);
	v->has_back = v->soft[0].kind != UI_SOFT_NONE;
	v->plain_back = v->has_back && same(v->soft[0].label, wb_strlen(v->soft[0].label), "Back");
}

void uv_back_row(struct ui_view *v, bool last)
{
	/* a section's page has no way back in the menu: it leads to the rail */
	const char *word = v->top ? "Back" : v->soft[0].label;
	unsigned at = 0;
	struct ui_row *r = uv_new_row(v, UI_ROW_ITEM, S15_ST_ITEM);

	if (r == NULL)
		return;
	while (!last && at < v->nrows - 1u && v->row[at].kind != UI_ROW_ITEM)
		at++;
	if (last)
		at = v->nrows - 1u;
	for (unsigned i = v->nrows - 1u; i > at; i--)
		v->row[i] = v->row[i - 1u];
	r = &v->row[at];
	wb_fill((uint8_t *)r, 0, sizeof *r);
	r->kind = UI_ROW_ITEM;
	r->style = S15_ST_ITEM;
	r->icon = UI_NO_ICON;
	r->back = true;
	r->digit = v->pick != UI_PICK_NONE ? 0u : 8u;
	r->key = 8;
	if (!last)
		uv_append(r->text, sizeof r->text, "< ", 2);
	uv_append(r->text, sizeof r->text, word, wb_strlen(word));
}

/* How far below its tab a screen is. */
static unsigned depth_of(unsigned page)
{
	switch (page) {
	case UV_PAGE_SCHEMES:
	case UV_PAGE_NAV:
	case S15_SCR_LOGO:
	case S15_SCR_INFO2:
	case S15_SCR_BATTERY:
	case S15_SCR_OS_FILE:
	case S15_SCR_KEY:
	case S15_SCR_RESULT:
		return 2;
	case S15_SCR_LOGO_VIEW:
	case S15_SCR_LOGO_DONE:
	case S15_SCR_KEY_DONE:
	case S15_SCR_OS_DONE:
		return 3;
	default:
		return uv_top_page(page) ? 0u : 1u;
	}
}

unsigned uv_first_item(const struct ui_view *v)
{
	for (unsigned i = 0; i < v->nitems; i++)
		if (!v->row[v->item[i]].back)
			return i;
	return 0;
}

/* The model again from the menu's rows, for page under tab. */
static void rebuild(struct ui_view *v, unsigned page, enum ui_tab tab)
{
	const struct s15_menu *m = v->menu;
	const struct uv_style *st = v->style;
	const bool new_page = !v->built_once || page != v->page;
	/* a style with rows for what the soft keys do opens a screen anew on
	 * its first item: from above, under another tab, or as it gets items;
	 * a picker always on the choice in force */
	const bool opened = st != NULL && v->built_once && v->pick == UI_PICK_NONE &&
			    (tab != v->tab || depth_of(page) > depth_of(v->page) ||
			     (!new_page &&
			      (v->nitems == 0u ||
			       (v->nitems == 1u && v->row[v->item[0]].back))));
	uint8_t holds = 0;
	struct ui_soft act[4];
	unsigned nact = 0;

	if (tab != v->tab) {
		uv_retarget(&v->t_tab, (int32_t)tab * 120, v->now, UV_MOVE_MS, v->motion);
		v->tab = tab;
	}
	/* while a hold runs the menu answers no hold: keep the items' chips */
	if (!new_page && uv_armed(v)) {
		for (unsigned i = 0; i < v->nitems; i++)
			if (v->row[v->item[i]].value == UI_VAL_HOLD &&
			    v->row[v->item[i]].digit <= 7u)
				holds = (uint8_t)(holds | 1u << v->row[v->item[i]].digit);
	} else {
		for (unsigned d = 1; d <= 7u; d++)
			if (uv_hold_digit(v, d))
				holds = (uint8_t)(holds | 1u << d);
	}

	v->nrows = 0;
	v->nitems = 0;
	wb_fill((uint8_t *)v->soft, 0, sizeof v->soft);
	wb_fill((uint8_t *)act, 0, sizeof act);
	v->no_keys = no_keys(m->screen);
	v->top = uv_top_page(page) && !v->no_keys;
	v->has_back = false;
	if (page == S15_SCR_MAIN && !v->no_keys && new_page && v->built_once &&
	    !uv_top_page(v->page))
		v->osf_scan = OSF_WANT;	/* back from a screen below it */
	if (new_page)
		v->lift = 0;
	if (st != NULL)
		st->rows(v, page, holds, act, &nact);
	else
		uv_page_rows(v, page, holds, act, &nact);
	sections(v);
	for (unsigned i = 0; i < v->nrows; i++)
		if (v->row[i].kind == UI_ROW_ITEM)
			v->item[v->nitems++] = i;
	if (st == NULL && !v->top && !v->no_keys)
		soft_keys(v, act, nact);
	else
		wb_fill((uint8_t *)v->soft, 0, sizeof v->soft);
	if (st == NULL)
		v->has_back = v->soft[0].kind == UI_SOFT_BACK;

	/* the selection: the same digit, else the place it had */
	{
		/* S-15.204: an OS file's screen opens on Boot once */
		const unsigned want = opened ? 0u : new_page && page == S15_SCR_OS_FILE ? 1u :
				      v->sel_digit[page % UI_VIEW_SCREENS];
		unsigned sel = new_page || opened ? uv_first_item(v) : v->sel;

		for (unsigned i = 0; i < v->nitems; i++)
			if (v->row[v->item[i]].digit == want && want != 0u)
				sel = i;
		if (sel >= v->nitems)
			sel = v->nitems != 0u ? v->nitems - 1u : 0u;
		if (new_page) {
			v->sel = sel;
			uv_tween(&v->t_sel, (int32_t)sel * UV_FULL, (int32_t)sel * UV_FULL, v->now, 0,
				 false);
		} else if (sel != v->sel) {
			v->page = page;
			uv_set_sel(v, sel);
		}
		v->sel = sel;
		if (v->nitems != 0u)
			v->sel_digit[page % UI_VIEW_SCREENS] = (uint8_t)ui_view_selected(v);
	}
	if (new_page) {
		v->scroll_to = -1;
		v->scroll_free = false;
		/* a screen of facts opens at its top, its items below them */
		v->at_top = st != NULL && !v->top && page != S15_SCR_UPGRADE;
		close_sheet(v);
	}
	v->page = page;
	v->built_once = true;
	uv_touch(v);
}

/* S-15.223: another style: what the last one had on the screen goes, both
 * buffers are drawn again, and a key the menu has down from the change is
 * let go there and does nothing more until it is released. */
static void style_change(struct ui_view *v)
{
	const uint32_t t = v->now;

	v->nav = v->menu->nav;
	v->style = style_of(v->nav);
	v->rail = false;
	for (unsigned k = 0; k < v->dev->keys.count && k < S15_NKEYS; k++)
		if ((m_of(v->dev, k) >= 0 || click_of(v->dev, k) >= 0) && bit(v->menu->down, k)) {
			set_bit(v->stale, k, true);
			uv_send(v, k, false);
		}
	for (unsigned i = 0; i < 4u; i++)
		v->pressed[i] = false;
	if (v->pick != UI_PICK_NONE)
		uv_end_pick(v);
	v->sheet = 0;
	v->sheet_armed = false;
	uv_tween(&v->t_sheet, 0, 0, t, 0, false);
	uv_tween(&v->t_tab, (int32_t)v->tab * 120, (int32_t)v->tab * 120, t, 0, false);
	v->built_once = false;
	v->lift = 0;
	wb_fill((uint8_t *)&v->fold, 0, sizeof v->fold);
	ui_view_repaint(v);
	uv_touch(v);
	if (v->style != NULL && v->style->enter != NULL)
		v->style->enter(v);
}

/* The model as the next frame shows it; the sheet closes as its hold ends
 * or its item goes. */
void ui_view_sync(struct ui_view *v)
{
	struct s15_menu *m = v->menu;
	enum ui_tab tab;
	uint32_t stamp;
	unsigned page;

	if (m->nav != v->nav)
		style_change(v);
	if (v->style != NULL && v->style->sync != NULL)
		v->style->sync(v);
	tab = tab_of(m->screen, v->tab);
	stamp = s15_menu_changes(m);
	/* the picker ends as the screen under it changes */
	if (v->pick != UI_PICK_NONE &&
	    (m->screen != S15_SCR_DISPLAY || m->scheme != v->look_scheme || passthrough(m) ||
	     s15_menu_held(m) || m->armed != S15_ARM_NONE))
		uv_end_pick(v);
	/* the look follows the settings as they change (S-15.173) */
	if (m->scheme != v->look_scheme)
		ui_view_set_look(v, (enum ui_scheme)m->scheme);
	v->passthrough = passthrough(m);
	if (v->passthrough) {
		close_sheet(v);
		return;
	}
	page = v->pick == UI_PICK_NAV ? UV_PAGE_NAV :
	       v->pick == UI_PICK_SCHEME ? UV_PAGE_SCHEMES :
	       m->screen == S15_SCR_MAIN && tab == UI_TAB_INSTALL ? UV_PAGE_INSTALL :
								    (unsigned)m->screen;
	if (v->style != NULL && v->style->page != NULL)
		page = v->style->page(v, page);
	if (!v->built_once || v->dirty || stamp != v->built || page != v->page || tab != v->tab) {
		rebuild(v, page, tab);
		v->built = stamp;
		v->dirty = false;
	}
	/* a hold the digit keys began shows its sheet as well */
	if (v->sheet == 0u && uv_armed(v)) {
		const unsigned k = m->armed != S15_ARM_NONE ? m->arm_key : v->select->held_key;
		const unsigned d = s15_digit(v->dev, k);

		/* its row: one of the menu's screen, not of a page around it */
		for (unsigned i = 0; i < v->nitems; i++)
			if ((v->row[v->item[i]].digit & ~UI_VIEW_KID) == d && d != 0u &&
			    v->row[v->item[i]].value == UI_VAL_HOLD) {
				open_sheet(v, &v->row[v->item[i]]);
				break;
			}
	}
	if (v->sheet != 0u) {
		bool there = false;

		for (unsigned i = 0; i < v->nitems; i++)
			if (v->row[v->item[i]].digit == v->sheet)
				there = true;
		if (v->fold.run != 0u)
			there = true;	/* an OS file's, over its row */
		if (uv_armed(v))
			v->sheet_armed = true;
		else if (v->sheet_armed || !there)
			close_sheet(v);
	}
}

/* ---- the pickers (S-15.218, S-15.223) ---- */

void uv_show_scheme(struct ui_view *v, unsigned scheme)
{
	if (v->scheme == (enum ui_scheme)scheme)
		return;
	v->scheme = (enum ui_scheme)scheme;
	ui_view_repaint(v);
	uv_touch(v);
}

/* The look of the scheme selected, on the whole screen; no preview of a
 * style. */
static void preview(struct ui_view *v)
{
	unsigned s = ui_view_selected(v);

	if (v->pick != UI_PICK_SCHEME)
		return;
	if (s == 0u)
		s = v->menu->scheme + 1u;	/* on the way back: the one kept */
	if (s >= 1u && s <= UI_SCHEME_COUNT)
		uv_show_scheme(v, s - 1u);
}

/* The picker opens on the choice in force. */
static void start_pick(struct ui_view *v, enum ui_pick pick)
{
	v->pick = (uint8_t)pick;
	v->sel_digit[pick == UI_PICK_NAV ? UV_PAGE_NAV : UV_PAGE_SCHEMES] =
		(uint8_t)(s15_menu_opt(v->menu, pick_opt(v)) + 1u);
	v->dirty = true;
	ui_view_sync(v);
}

/* The picker closes; the look is the menu's scheme again, kept or not. */
void uv_end_pick(struct ui_view *v)
{
	v->pick = UI_PICK_NONE;
	v->dirty = true;
	if (v->scheme != (enum ui_scheme)v->menu->scheme) {
		v->scheme = (enum ui_scheme)v->menu->scheme;
		ui_view_repaint(v);
	}
	uv_touch(v);
}

/* Select: the choice selected kept, through the menu's own save. */
void uv_keep_pick(struct ui_view *v)
{
	const enum s15_opt o = pick_opt(v);
	const unsigned s = ui_view_selected(v);

	if (s >= 1u && s <= s15_menu_opt_count(o) && !s15_menu_opt_set(v->menu, o, s - 1u))
		return;
	uv_end_pick(v);
	ui_view_sync(v);
}

/* ---- the view's calls ---- */

void ui_view_init(struct ui_view *v, struct s15_menu *menu, const struct wb_device *dev)
{
	wb_fill((uint8_t *)v, 0, sizeof *v);
	v->menu = menu;
	v->dev = dev;
	v->scheme = UI_SCHEME_AMBER;
	v->look_scheme = 0xFFu;		/* the first sync takes the menu's */
	v->nav = 0xFFu;			/* and its style */
	v->motion = true;
	v->held_key = WB_KEY_NONE;
	v->tab = UI_TAB_BOOT;
	v->scroll_to = -1;
}

void ui_view_set_look(struct ui_view *v, enum ui_scheme scheme)
{
	v->scheme = (unsigned)scheme < UI_SCHEME_COUNT ? scheme : UI_SCHEME_AMBER;
	v->look_scheme = v->menu->scheme;
	v->scroll_to = -1;
	uv_touch(v);
}

void ui_view_set_motion(struct ui_view *v, bool on)
{
	v->motion = on;
	uv_touch(v);
}

void ui_view_set_emit(struct ui_view *v, ui_view_emit_fn fn, void *ctx)
{
	v->emit = fn;
	v->emit_ctx = ctx;
}

void ui_view_set_select(struct ui_view *v, const struct s15_select *s)
{
	if (s != v->select)
		v->dirty = true;
	v->select = s;
	uv_touch(v);
}

bool ui_view_digits_key(const struct ui_view *v, unsigned key)
{
	const struct wb_dev_keys *k = &v->dev->keys;

	return key < S15_NKEYS && key != WB_KEY_NONE &&
	       (key == k->shift || key == k->tempo || key == k->project);
}

void ui_view_set_digits(struct ui_view *v, bool on)
{
	if (v->digits != on) {
		v->digits = on;
		uv_touch(v);
	}
}

bool ui_view_digits(const struct ui_view *v)
{
	return v->digits;
}

/* S-15.219: a digits key's event, before the menu has it. Its downs and ups
 * are tracked as the view's own keys are, so that a key down at the start
 * or before the first screen, or a repeated down, turns nothing. */
static void digits_event(struct ui_view *v, unsigned key, bool down)
{
	if (!down) {
		set_bit(v->stale, key, false);
		set_bit(v->taken, key, false);
		return;
	}
	if (bit(v->stale, key) || bit(v->taken, key))
		return;
	if (v->menu->screen == S15_SCR_NONE) {
		set_bit(v->stale, key, true);
		return;
	}
	set_bit(v->taken, key, true);
	/* a hold under way: the menu's rule ends it, and that is all */
	if (v->passthrough || v->no_keys || s15_menu_held(v->menu) || hold_running(v, -1) ||
	    (v->style != NULL && !v->style->digits))
		return;
	ui_view_set_digits(v, !v->digits);
}

bool ui_view_takes(const struct ui_view *v, unsigned key)
{
	return key < S15_NKEYS && (m_of(v->dev, key) >= 0 || click_of(v->dev, key) >= 0);
}

void ui_view_keys_down(struct ui_view *v, const uint8_t bitmap[(S15_NKEYS + 7u) / 8u])
{
	uint8_t rest[(S15_NKEYS + 7u) / 8u];

	for (unsigned i = 0; i < sizeof rest; i++)
		rest[i] = bitmap[i];
	for (unsigned k = 0; k < v->dev->keys.count && k < S15_NKEYS; k++)
		if (bit(bitmap, k) && (m_of(v->dev, k) >= 0 || click_of(v->dev, k) >= 0)) {
			set_bit(v->stale, k, true);
			set_bit(rest, k, false);
		} else if (bit(bitmap, k) && ui_view_digits_key(v, k)) {
			set_bit(v->stale, k, true);	/* the menu has it too */
		}
	s15_menu_keys_down(v->menu, rest);
}

/* The tab's screen, through the menu's own route. */
void uv_tab_to(struct ui_view *v, enum ui_tab t)
{
	const enum s15_screen s = t == UI_TAB_SETTINGS ? S15_SCR_SETTINGS :
				  t == UI_TAB_SYSTEM ? S15_SCR_SYSTEM : S15_SCR_MAIN;

	if (t == v->tab && (v->page == UV_PAGE_INSTALL) == (t == UI_TAB_INSTALL))
		return;
	if (!s15_menu_goto(v->menu, s))
		return;
	uv_retarget(&v->t_tab, (int32_t)t * 120, v->now, UV_MOVE_MS, v->motion);
	v->tab = t;
	uv_touch(v);
	ui_view_sync(v);
}

static void open_sheet(struct ui_view *v, const struct ui_row *r)
{
	const struct uv_entry *e = r->entry;
	const size_t ln = uv_part(r->text, wb_strlen(r->text), 0);
	const char *ask = e != NULL && e->ask != NULL ? e->ask : "%s?";
	const char *help;
	size_t o = 0;

	for (size_t i = 0; ask[i] != '\0' && o < sizeof v->sheet_title - 1u; i++) {
		if (ask[i] == '%' && ask[i + 1u] == 's') {
			uv_copy(v->sheet_title + o, sizeof v->sheet_title - o, r->text, ln);
			o = wb_strlen(v->sheet_title);
			i++;
			continue;
		}
		v->sheet_title[o++] = ask[i];
		v->sheet_title[o] = '\0';
	}
	/* a hint left over is the help when the table has none */
	help = r->help != NULL ? r->help : r->text + ln + (r->text[ln] != '\0' ? 1 : 0);
	uv_copy(v->sheet_help, sizeof v->sheet_help, help, wb_strlen(help));
	v->sheet = r->digit;
	v->sheet_armed = false;
	uv_retarget(&v->t_sheet, UV_FULL, v->now, UV_SHEET_MS, v->motion);
	uv_touch(v);
}

/* The hold of the selected item's digit d, held by the control `by` (an M
 * key 0 to 3, a knob's click UV_HELD_CLICK + 0 to 3) that chose it: its sheet,
 * and the digit's key down to the menu, which times the hold and decides
 * it (S-15.222). Its release before the time cancels; nothing starts where
 * the menu begins no hold. */
void uv_hold_start(struct ui_view *v, const struct ui_row *r, unsigned by)
{
	const unsigned d = r->digit & ~UI_VIEW_KID, k = key_of(v->dev, d);

	if (k == WB_KEY_NONE || !uv_hold_digit(v, d))
		return;
	open_sheet(v, r);
	v->held_key = k;
	v->held_m = by;
	uv_send(v, k, true);
	if (!uv_armed(v)) {
		/* the menu began no hold: nothing more, the sheet closes */
		v->held_key = WB_KEY_NONE;
		uv_send(v, k, false);
		close_sheet(v);
	}
}

/* An item, chosen by the control `by`: one a hold confirms opens its sheet
 * and starts the hold with that control held (S-15.222); any other is its
 * digit pressed (S-15.214, S-15.215). */
void uv_act(struct ui_view *v, const struct ui_row *r, unsigned by)
{
	const struct uv_entry *e = uv_lookup(v->page, r->digit);

	if (v->pick != UI_PICK_NONE) {
		uv_keep_pick(v);
		return;
	}
	if (v->page == S15_SCR_DISPLAY && e != NULL && (e->flags & UV_PICK) != 0u) {
		start_pick(v, r->digit == 1u ? UI_PICK_NAV : UI_PICK_SCHEME);
		return;
	}
	if (r->digit >= UI_VIEW_FILE) {
		/* an OS file: its screen, as the OS Files screen opens it */
		if (s15_menu_os_file(v->menu, r->digit - UI_VIEW_FILE))
			ui_view_sync(v);
		return;
	}
	if (r->value == UI_VAL_HOLD || uv_hold_digit(v, r->digit))
		uv_hold_start(v, r, by);
	else
		uv_press(v, r->digit);
}

bool uv_show_sel(struct ui_view *v)
{
	if (!v->scroll_free || sel_seen(v))
		return false;
	v->scroll_free = false;
	uv_touch(v);
	return true;
}

void uv_choose(struct ui_view *v, unsigned by)
{
	const struct ui_row *r;

	if (v->nitems == 0u || v->sel >= v->nitems)
		return;
	r = &v->row[v->item[v->sel]];
	if (uv_show_sel(v))
		return;
	if (r->back && v->style != NULL && v->style->back != NULL)
		v->style->back(v);
	else
		uv_act(v, r, by);
}

/* A hold under way ends: the holding control's, by its key's release; a
 * digit's held on the number keys, by another key down, which does nothing
 * else. The sheet closes. */
static void cancel_hold(struct ui_view *v)
{
	if (v->held_key != WB_KEY_NONE) {
		const unsigned k = v->held_key;

		v->held_key = WB_KEY_NONE;
		uv_send(v, k, false);
	} else if (uv_armed(v)) {
		uv_press(v, 8);
	}
	close_sheet(v);
}

/* Whether a hold is under way that a key other than i's would cancel. */
static bool hold_running(const struct ui_view *v, int i)
{
	if (v->held_key != WB_KEY_NONE)
		return i < 0 || v->held_m != (unsigned)i;
	return uv_armed(v);
}

static void m_down(struct ui_view *v, unsigned i)
{
	const struct ui_soft *k = &v->soft[i];

	v->pressed[i] = true;
	uv_touch(v);
	if (v->no_keys)
		return;
	/* any other key down cancels a hold under way, and does nothing else */
	if (hold_running(v, (int)i)) {
		cancel_hold(v);
		return;
	}
	if (v->sheet != 0u) {
		/* a sheet with no hold under way: any M key closes it */
		close_sheet(v);
		return;
	}
	if (v->style != NULL) {
		v->style->m_key(v, i);
		return;
	}
	if (v->top) {
		uv_tab_to(v, (enum ui_tab)i);
		return;
	}
	if (v->pick) {
		if (i == 0u) {
			uv_end_pick(v);
			ui_view_sync(v);
		} else if (i == 3u) {
			uv_keep_pick(v);
		}
		return;
	}
	switch (k->kind) {
	case UI_SOFT_BACK:
	case UI_SOFT_KEY:
		uv_press(v, k->digit);
		break;
	case UI_SOFT_SELECT:
		uv_choose(v, i);
		break;
	case UI_SOFT_HOLD:
		if (v->held_key == WB_KEY_NONE && uv_hold_digit(v, k->digit)) {
			v->held_key = key_of(v->dev, k->digit);
			v->held_m = i;
			uv_send(v, v->held_key, true);
		}
		break;
	default:
		break;
	}
}

/* The control `by` let go: the key it holds goes up, which cancels a hold
 * not yet at its time and does nothing after it. */
static void release(struct ui_view *v, unsigned by)
{
	if (v->held_key != WB_KEY_NONE && v->held_m == by) {
		const unsigned k = v->held_key;

		v->held_key = WB_KEY_NONE;
		uv_send(v, k, false);
	}
}

static void m_up(struct ui_view *v, unsigned i)
{
	v->pressed[i] = false;
	uv_touch(v);
	release(v, i);
}

/* S-15.214, S-15.215 */
void ui_view_key(struct ui_view *v, unsigned key, bool down)
{
	const int mi = key < S15_NKEYS ? m_of(v->dev, key) : -1;
	const int ci = key < S15_NKEYS ? click_of(v->dev, key) : -1;

	if (mi < 0 && ci < 0) {
		if (ui_view_digits_key(v, key)) {
			ui_view_sync(v);
			digits_event(v, key, down);
		}
		if (key < S15_NKEYS && !ui_view_digits_key(v, key) && bit(v->taken, key)) {
			if (!down)	/* a down a style took: its up, or it again */
				set_bit(v->taken, key, false);
			return;
		}
		if (v->style != NULL && v->style->key != NULL) {
			ui_view_sync(v);
			if (v->style != NULL && !v->passthrough && down &&
			    v->style->key(v, key)) {
				set_bit(v->taken, key, true);
				ui_view_sync(v);
				return;
			}
		}
		s15_menu_event(v->menu, key, down);
		ui_view_sync(v);
		return;
	}
	ui_view_sync(v);
	if (bit(v->stale, key)) {
		if (!down)
			set_bit(v->stale, key, false);
		return;
	}
	if (!down) {
		if (!bit(v->taken, key)) {
			uv_send(v, key, false);	/* a down the menu had */
			ui_view_sync(v);
			return;
		}
		set_bit(v->taken, key, false);
		if (mi >= 0)
			m_up(v, (unsigned)mi);
		else
			release(v, UV_HELD_CLICK + (unsigned)ci);
		ui_view_sync(v);
		return;
	}
	if (bit(v->taken, key))
		return;			/* a repeated down */
	if (v->menu->screen == S15_SCR_NONE) {
		set_bit(v->stale, key, true);	/* before the first screen: no act */
		return;
	}
	if (v->passthrough) {
		uv_send(v, key, true);
		ui_view_sync(v);
		return;
	}
	set_bit(v->taken, key, true);
	/* a key down while a long call holds the keys acts as no key */
	if (s15_menu_held(v->menu)) {
		if (mi >= 0)
			v->pressed[mi] = true;
		return;
	}
	if (mi >= 0)
		m_down(v, (unsigned)mi);
	else if (!v->no_keys && hold_running(v, -1))
		cancel_hold(v);	/* a knob's click cancels a hold under way */
	else if (v->sheet != 0u)
		close_sheet(v);	/* a sheet with no hold under way */
	else if (!v->no_keys && v->style != NULL)
		v->style->click(v, (unsigned)ci);
	else if (!v->no_keys)
		uv_choose(v, UV_HELD_CLICK + (unsigned)ci);	/* held, it holds a hold */
	ui_view_sync(v);
}

/* ---- the ways out in a style with no soft keys ---- */

bool uv_menu_back(struct ui_view *v)
{
	const uint32_t was = s15_menu_changes(v->menu);

	/* twice: with a key of digit 8 down already the first is no event */
	for (unsigned i = 0; i < 2u && s15_menu_changes(v->menu) == was; i++)
		uv_press(v, 8);
	return s15_menu_changes(v->menu) != was;
}

bool uv_up(struct ui_view *v)
{
	const bool up = uv_menu_back(v);

	ui_view_sync(v);
	return up;
}

void uv_go_tab(struct ui_view *v, unsigned i)
{
	if (v->pick != UI_PICK_NONE) {
		uv_end_pick(v);
		ui_view_sync(v);
	}
	if (!v->top && v->has_back && !v->plain_back) {
		if ((unsigned)v->tab == i)
			(void)uv_up(v);
		return;
	}
	for (unsigned n = 0; n < 4u && !v->top; n++)
		if (!v->plain_back || !uv_up(v))
			return;
	uv_tab_to(v, (enum ui_tab)i);
}

/* ---- a knob's steps over the list (S-15.216) ---- */

/* Whether the last frame's list is the model's. */
static bool laid_out(const struct ui_view *v)
{
	return v->lay_ok && v->lay_page == v->page && v->lay_n == v->nrows;
}

/* The scroll the list goes to. */
static int scroll_now(const struct ui_view *v)
{
	if (v->scroll_free)
		return v->scroll_req;
	return v->scroll_to > 0 ? v->scroll_to : 0;
}

/* Whether the selected item's row is whole in view at the scroll. */
static bool sel_seen(const struct ui_view *v)
{
	unsigned r;
	int s;

	if (!laid_out(v) || v->sel >= v->nitems)
		return true;
	r = v->item[v->sel];
	s = scroll_now(v);
	return v->lay_top[r] >= s && v->lay_top[r] + v->lay_h[r] <= s + v->lay_view;
}

/* The list a row's height further (down) or back, within its ends, the
 * selection kept; false at the end. */
bool uv_scroll_step(struct ui_view *v, bool down)
{
	const int end = v->lay_total > v->lay_view ? v->lay_total - v->lay_view : 0;
	const int s = scroll_now(v);
	int to = down ? s + v->lay_step : s - v->lay_step;

	if (to > end)
		to = end;
	if (to < 0)
		to = 0;
	if (to == s)
		return false;
	v->scroll_free = true;
	v->scroll_req = to;
	uv_touch(v);
	return true;
}

/* One step: the next item when it shows (in part) and the selected one is
 * not out of view the way the step goes; else the list scrolls a row. */
static void step(struct ui_view *v, bool down)
{
	const int s = scroll_now(v);
	const unsigned cur = v->item[v->sel];
	const bool past = down ? v->lay_top[cur] + v->lay_h[cur] > s + v->lay_view :
				 v->lay_top[cur] < s;

	if (!past && (down ? v->sel + 1u < v->nitems : v->sel > 0u)) {
		const unsigned n = down ? v->sel + 1u : v->sel - 1u;
		const unsigned r = v->item[n];

		if (down ? v->lay_top[r] < s + v->lay_view : v->lay_top[r] + v->lay_h[r] > s) {
			uv_set_sel(v, n);
			return;
		}
	}
	(void)uv_scroll_step(v, down);
}

void uv_move(struct ui_view *v, int steps)
{
	const int n = steps < 0 ? -steps : steps;

	if (v->nitems == 0u || laid_out(v)) {
		for (int i = 0; i < n; i++)
			if (v->nitems == 0u)
				(void)uv_scroll_step(v, steps > 0);
			else
				step(v, steps > 0);
		return;
	}
	{
		int s = (int)v->sel + steps;

		if (s < 0)
			s = 0;
		if (s >= (int)v->nitems)
			s = (int)v->nitems - 1;
		uv_set_sel(v, (unsigned)s);
	}
}

void uv_pick_turn(struct ui_view *v, int steps)
{
	const int s = (int)v->sel + steps;

	uv_set_sel(v, (unsigned)(s < 0 ? 0 : s >= (int)v->nitems ? (int)v->nitems - 1 : s));
	preview(v);
}

/* S-15.216 */
void ui_view_turn(struct ui_view *v, unsigned knob, int steps)
{
	const struct ui_row *r;

	ui_view_sync(v);
	if (steps == 0 || v->passthrough || v->no_keys || s15_menu_held(v->menu))
		return;
	/* S-15.222: a turn during a hold cancels it and does nothing else */
	if (hold_running(v, -1)) {
		cancel_hold(v);
		ui_view_sync(v);
		return;
	}
	if (v->sheet != 0u || (v->nitems == 0u && !laid_out(v)))
		return;
	if (v->style != NULL) {
		v->style->turn(v, knob, steps);
		ui_view_sync(v);
		return;
	}
	if (v->nitems == 0u) {
		if (knob != 2u)
			uv_move(v, steps);
		return;
	}
	r = &v->row[v->item[v->sel]];
	if (v->pick) {
		/* any knob: the next or the one before, shown at once */
		uv_pick_turn(v, steps);
		return;
	}
	if (knob == 2u) {
		/* toward the other state of an On/Off item, once */
		if (r->value == UI_VAL_SWITCH && r->turn && !uv_hold_digit(v, r->digit) &&
		    ((steps > 0 && !r->on) || (steps < 0 && r->on))) {
			uv_press(v, r->digit);
			ui_view_sync(v);
		}
		return;
	}
	uv_move(v, steps);
}

bool ui_view_animating(const struct ui_view *v)
{
	const uint32_t t = v->now;

	return !tween_done(&v->t_sel, t) || !tween_done(&v->t_scroll, t) ||
	       !tween_done(&v->t_tab, t) || !tween_done(&v->t_sheet, t);
}

void ui_view_tick(struct ui_view *v, uint32_t now_ms)
{
	const bool was = ui_view_animating(v);

	v->now = now_ms;
	ui_view_sync(v);
	if (v->style != NULL && v->style->tick != NULL) {
		v->style->tick(v);
		ui_view_sync(v);
	}
	/* the main screen's OS files, once a frame of it went out */
	if (v->osf_scan == OSF_SHOWN && v->page == S15_SCR_MAIN &&
	    v->menu->screen == S15_SCR_MAIN && !v->passthrough &&
	    v->sheet == 0u && !uv_armed(v) && !s15_menu_held(v->menu)) {
		if (s15_menu_os_files_scan(v->menu)) {
			v->osf_scan = OSF_READ;
			v->osf_known = true;
			v->dirty = true;
			ui_view_sync(v);
		}
	}
	/* a frame for each tick of a motion, and one as it ends */
	if (was || ui_view_animating(v))
		v->changes++;
	if (v->sheet != 0u && uv_armed(v))
		v->changes++;	/* the fill follows the time */
}

void ui_view_repaint(struct ui_view *v)
{
	v->epoch++;
	v->held[0].ok = false;
	v->held[1].ok = false;
}

void ui_view_set_target(struct ui_view *v, unsigned buf)
{
	v->target = buf & 1u;
}

uint32_t ui_view_changes(const struct ui_view *v)
{
	return v->changes + s15_menu_changes(v->menu);
}

/* ---- for view_draw.c ---- */

int32_t ui_view_scroll(struct ui_view *v, int target)
{
	int32_t at;

	if (target != v->scroll_to) {
		const int32_t to = (int32_t)target * SCROLL_SUB;

		if (v->scroll_to < 0)
			uv_tween(&v->t_scroll, to, to, v->now, 0, false);
		else
			follow(&v->t_scroll, to, v->now, SCROLL_EPS, v->motion);
		v->scroll_to = target;
	}
	at = ui_tween_at(&v->t_scroll, v->now);
	return at >= 0 ? (at + SCROLL_SUB / 2) / SCROLL_SUB : -((SCROLL_SUB / 2 - at) / SCROLL_SUB);
}

void ui_view_drawn(struct ui_view *v)
{
	struct ui_view_held *h = &v->held[v->target & 1u];

	h->ok = true;
	h->at = v->now;
	h->menu = s15_menu_changes(v->menu);
	h->epoch = v->epoch;
	if (v->osf_scan == OSF_WANT && v->page == S15_SCR_MAIN && v->built_once)
		v->osf_scan = OSF_SHOWN;
}
