/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Recovery's screens (S-15.151), in the boot menu's look
 * (wiki/Screen-Style-Guide.md) under a red heading. Every one has each
 * slot's state and version, which runs and which is the boot slot, and at
 * the bottom right USB, the running image's version and the front's. The
 * main one says how to write an image, then a transfer's progress and the
 * result, and at the bottom left why recovery runs when no key asked for
 * it; M4 opens the slot menu. There each action has its key, what it does
 * and its warning, and the sheet of a hold says it again (recovery/ui.c).
 * The countdown before a host's write says what it writes and how to stop
 * it. A device the first stage did not identify is named on the main
 * screen with its fingerprint (S-18.004). Wording and layout are free; the
 * texts carry display/draw.h's control bytes.
 */
#include "front/start/start.h"

/* The rows: the two slots, up to five of text, the bottom one. */
#define SLOT_Y  23u
#define SLOT_H  24u
#define TEXT_Y  76u
#define TEXT_H  21u
#define TEXT_ROWS 5u
#define NOTE_H  18u		/* a note under an action, and 2 clear after it */
#define FOOT_Y  181u
#define FOOT_H  17u

static void put(char *line, size_t *at, const char *t)
{
	while (*t != '\0' && *at < FR_ROW_MAX)
		line[(*at)++] = *t++;
	line[*at] = '\0';
}

/* a chip's: its text's, its two sides' and the space after it */
static unsigned chip_w(const char *t)
{
	return fr_text_width(&fr_font_small, t) + 16u;
}

/* Text, or the same in the small face where the body's does not fit. */
static void text_row(struct fr_screen *scr, unsigned y, unsigned h, enum fr_ink ink,
		     const char *icon, const char *t)
{
	const unsigned room = FR_X_END - FR_X_TEXT - (icon[0] != '\0' ? 18u : 0u);
	char line[FR_ROW_MAX + 1u];
	size_t at = 0;

	put(line, &at, icon);
	if (fr_text_width(&fr_font_body, t) > room)
		put(line, &at, FR_C_SMALL);
	put(line, &at, t);
	(void)fr_screen_row(scr, y, h, ink, line);
}

/* The next row of text; warnings, faults and results have their icon. */
static void next_row(struct fr_screen *scr, enum fr_ink ink, const char *t)
{
	const unsigned n = scr->nrows > 2u ? scr->nrows - 2u : 0u;

	if (n < TEXT_ROWS)
		text_row(scr, TEXT_Y + n * TEXT_H, TEXT_H, ink,
			 ink == FR_INK_ACC || ink == FR_INK_ERROR ? FR_C_ICON FR_I_WARNING :
			 ink == FR_INK_OK ? FR_C_ICON FR_I_CHECK : "", t);
}

/* The same for a sentence, which gets its full stop here. */
static void say(struct fr_screen *scr, enum fr_ink ink, const char *t)
{
	char line[FR_ROW_MAX + 1u];
	size_t at = 0;

	put(line, &at, t);
	put(line, &at, ".");
	next_row(scr, ink, line);
}

/* A row with a step's bar: what runs, and how far, at its right. */
static void step_row(struct fr_screen *scr, const char *what, unsigned pm, const char *right)
{
	char line[FR_ROW_MAX + 1u];
	size_t at = 0;

	put(line, &at, FR_C_INK FR_A_ACC FR_C_ICON FR_I_DOT FR_C_INK FR_A_TEXT);
	put(line, &at, what);
	put(line, &at, FR_C_INK FR_A_ACC FR_C_SMALL FR_C_RIGHT);
	put(line, &at, right);
	text_row(scr, TEXT_Y + (scr->nrows - 2u) * TEXT_H, TEXT_H, FR_INK_TEXT, "", line);
	fr_screen_bar(scr, pm);
}

static void percent_row(struct fr_screen *scr, const char *what, unsigned pm)
{
	char t[12];
	const size_t n = fr_text_dec(t, pm / 10u);

	t[n] = '%';
	t[n + 1u] = '\0';
	step_row(scr, what, pm, t);
}

/* A slot's version by its kind (S-02.106), or NULL. */
static const uint16_t *slot_version(const struct fr_slot_info *s)
{
	return s->kind == FR_KIND_WB ? s->desc.bl_version :
	       s->kind == FR_KIND_TE_BUILD ? s->te_version : NULL;
}

/*
 * "Slot 1 [WB] v0.9.36 [checked] [running] [boot slot]" (S-15's
 * numbering): the slot's name; the kind (S-02.106) in a filled chip and
 * the version; the state, running and the boot slot (the selected one) in
 * outlined chips. A slot under a write shows that in place of its kind,
 * version and state, which the write changes.
 */
static void slot_row(struct fr_screen *scr, const struct fr_rec_status *st, unsigned k,
		     bool writing)
{
	const struct fr_slot_info *in = &st->slot[k];
	const bool runs = st->running.established && st->running.slot == k;
	const bool boots = st->selector_ok && fr_selected_slot(st->sel.index) == k;
	const uint16_t *ver = writing ? NULL : slot_version(in);
	const char *kind = NULL, *state, *ink = FR_A_ACC;
	char line[FR_ROW_MAX + 1u];
	size_t at = 0;

	if (!writing) {
		switch (in->kind) {
		case FR_KIND_WB:
			kind = "WB";
			break;
		case FR_KIND_TE_BUILD:
		case FR_KIND_TE:
			kind = "TE";
			break;
		case FR_KIND_UNKNOWN:
			kind = "??";
			break;
		default:
			break;
		}
	}
	if (writing) {
		state = "being written";
	} else if (in->good) {
		state = "checked";
		ink = FR_A_OK;
	} else if (in->tried) {
		state = in->started ? "tried, started" : "tried";
	} else {
		state = "check failed";
		ink = FR_A_ERROR;
	}
	put(line, &at, k == 0u ? "Slot 1" FR_C_SMALL : "Slot 2" FR_C_SMALL);
	if (kind != NULL) {
		put(line, &at, FR_C_TO "\x13" FR_C_CHIP);	/* x 76 */
		put(line, &at, kind);
		put(line, &at, FR_C_END);
	}
	if (ver != NULL) {
		char v[FR_VERSION_TEXT_MAX + 1u];
		unsigned w = chip_w(state) + (runs ? chip_w("running") : 0u) +
			     (boots ? chip_w("boot slot") : 0u);

		v[fr_text_version(v, ver)] = '\0';
		w += fr_text_width(&fr_font_small, v);
		/* a long one right after the kind; left out before a chip is */
		if (120u + w < FR_X_END)
			put(line, &at, FR_C_TO "\x1e");	/* x 120 */
		else
			put(line, &at, " ");
		if (76u + chip_w(kind) + w < FR_X_END)
			put(line, &at, v);
	}
	put(line, &at, FR_C_TO "\x2f" FR_C_INK);	/* x 188 */
	put(line, &at, ink);
	put(line, &at, FR_C_RING);
	put(line, &at, state);
	put(line, &at, FR_C_END);
	if (runs)
		put(line, &at, " " FR_C_INK FR_A_ACC FR_C_RING "running" FR_C_END);
	if (boots)
		put(line, &at, " " FR_C_INK FR_A_TEXT FR_C_RING "boot slot" FR_C_END);
	(void)fr_screen_row(scr, SLOT_Y + k * SLOT_H, SLOT_H, FR_INK_TEXT, line);
}

/* S-18.004: "Device not identified: n 34304, c 49267EB8", where a row is
 * left for it. */
static void unknown_row(struct fr_screen *scr, const struct fr_rec_status *st)
{
	static const char hex[] = "0123456789ABCDEF";
	char line[FR_ROW_MAX + 1u], n[12], c[9];
	size_t at = 0;

	if (st->dev_how != FR_HO_HOW_UNKNOWN)
		return;
	n[fr_text_dec(n, st->fs_n)] = '\0';
	for (unsigned i = 0; i < 8u; i++)
		c[i] = hex[(st->fs_c >> (28u - 4u * i)) & 0xFu];
	c[8] = '\0';
	put(line, &at, "Device not identified: n ");
	put(line, &at, n);
	put(line, &at, ", c ");
	put(line, &at, c);
	next_row(scr, FR_INK_ACC, line);
}

/* A refusal, as what to do next. after: this recovery has made a write. */
static const char *refusal(unsigned rc, bool after)
{
	switch (rc) {
	case FR_WR_NOT_RUNNING:
		return "No write: running slot unknown";
	case FR_WR_NOT_SELECTED:
	case FR_WR_UNVERIFIED:
		return after ? "Restart before another write" :
			       "No write yet: restart once first";
	case FR_WR_SELECTED_BAD:
		return "No write: boot slot fails its check; change it first";
	case FR_WR_SIZE:
		return "Failed: image too large";
	case FR_WR_IMAGE:
		return "Failed: not a startable image";
	case FR_WR_HASH:
		return "Failed: image damaged; send it again";
	case FR_WR_FLASH:
		return "Failed: flash write; write again";
	case FR_WR_READBACK:
		return "Failed: read-back differs; write again";
	case FR_WR_SELECTOR:
		return "Failed: selector write; write again";
	case FR_WR_FRONT:
		return "Failed: another front; write it as a trial";
	case FR_WR_SELECT_FIRST:
		return "Failed: selector write; no slot written";
	case FR_WR_TRY_OTHER:
		return "No write: write the other slot first";
	case FR_WR_CHANGED:
		return "Failed: state changed; send it again";
	case FR_WR_READ:
		return "No write: flash unreadable; ask again";
	case FR_WR_ONLY_GOOD:
		return "No write: send the checked slot's image";
	case FR_WR_TRIAL_STATE:
		return "Failed: no trial or keep now; restart first";
	case FR_WR_NOT_TRIED:
		return "Failed: no tried slot to keep";
	case FR_WR_NOT_STARTED:
		return "Failed: tried slot not started; restart first";
	case FR_WR_ALREADY:
		return "Already the boot slot";
	case FR_WR_TARGET_BAD:
		return "Failed: slot fails its check; write it first";
	case FR_WR_STOPPED:
		return "Stopped: computer left; nothing written";
	case FR_WR_CANCELED:
		return "Canceled: nothing written";
	case FR_WR_BUSY:
		return "Busy: writing";
	default:
		return "No write";
	}
}

/* text, then the slot's shown number, then tail. */
static void slot_text(char *line, const char *text, unsigned k, const char *tail)
{
	size_t at = 0;

	put(line, &at, text);
	put(line, &at, k == 0u ? "1" : "2");
	put(line, &at, tail);
}

static void say_slot(struct fr_screen *scr, enum fr_ink ink, const char *text, unsigned k,
		     const char *tail)
{
	char line[FR_ROW_MAX + 1u];

	slot_text(line, text, k, tail);
	say(scr, ink, line);
}

/* This recovery began a write of the running slot, and the slot is bad. */
static bool damaged(const struct fr_rec_status *st)
{
	return st->home.spoiled && st->running.slot < 2u && !st->slot[st->running.slot].good;
}

/* S-02.093: a trial start that fails is left by a power cycle, which
 * boots slot run again; end is " boots", with a full stop where say() does
 * not put one. */
static const char *off_on(char *line, unsigned run, bool brief, const char *end)
{
	slot_text(line, brief ? "If it fails, switch off and on: Slot " :
				"If it does not start, switch off and on: Slot ", run, end);
	return line;
}

/* A version, or none where there is none or no row has room for it. */
static const char *version_text(char v[FR_VERSION_TEXT_MAX + 1u], const uint16_t *version)
{
	const size_t n = version != NULL ? fr_text_version(v, version) : 0u;

	v[n <= 18u ? n : 0u] = '\0';
	return v;
}

/* "v1.0.0" of an image that is written, or "an image". */
static void put_image(char *line, size_t *at, const uint16_t *version)
{
	char v[FR_VERSION_TEXT_MAX + 1u];

	put(line, at, version_text(v, version)[0] != '\0' ? v : "an image");
}

/* "Slot 2 (v1.0.0)" then what becomes of it, or without its version. */
static void slot_will(char *line, unsigned t, const uint16_t *version, const char *will)
{
	char v[FR_VERSION_TEXT_MAX + 1u];
	size_t at = 0;

	put(line, &at, t == 0u ? "Slot 1" : "Slot 2");
	if (version_text(v, version)[0] != '\0') {
		put(line, &at, " (");
		put(line, &at, v);
		put(line, &at, ")");
	}
	put(line, &at, will);
}

/* What a host's write or action will do, in plain words, with its warning:
 * before it starts. */
static void what_rows(struct fr_screen *scr, const struct fr_proto *p, unsigned run)
{
	const uint16_t *version = p->has_version ? p->version : NULL;
	const unsigned way = p->w.way, t = p->w.target;
	char line[FR_ROW_MAX + 1u];
	size_t at = 0;

	switch (way) {
	case FR_WAY_IN_PLACE:
		say_slot(scr, FR_INK_ACC, "Slot ", t, " (running) will be written in place");
		put(line, &at, "It is written with ");
		put_image(line, &at, version);
		put(line, &at, ": no fallback");
		say(scr, FR_INK_ERROR, line);
		break;
	case FR_WAY_PLAIN:
	case FR_WAY_SELECT_FIRST:
	case FR_WAY_TRIAL:
		put(line, &at, t == 0u ? "Slot 1" : "Slot 2");
		put(line, &at, ": erased, then written with ");
		put_image(line, &at, version);
		say(scr, FR_INK_ACC, line);
		if (way == FR_WAY_TRIAL) {
			say(scr, FR_INK_TEXT, "It is tried once at the next start");
			say(scr, FR_INK_ACC, off_on(line, run, false, " boots"));
			return;
		}
		if (t != run)
			say(scr, FR_INK_TEXT, "Then it becomes the boot slot");
		else if (way == FR_WAY_SELECT_FIRST)
			say_slot(scr, FR_INK_TEXT, "Running: Slot ", 1u - t,
				 " becomes the boot slot first");
		else
			say_slot(scr, FR_INK_TEXT, "Running: Slot ", 1u - t, " stays the boot slot");
		break;
	case FR_WAY_TRY:
	case FR_WAY_SWITCH:
		slot_will(line, t, version, way == FR_WAY_TRY ? " starts once, as a trial" :
								" will be the boot slot");
		say(scr, FR_INK_TEXT, line);
		if (p->tier == FR_TIER_FRONT)
			say(scr, FR_INK_ACC, "Another front: recovery may not open");
		else if (p->tier == FR_TIER_FOREIGN)
			say(scr, FR_INK_ERROR, "Not waffle-boot: no recovery from it");
		else if (p->tier == FR_TIER_BAD)
			say(scr, FR_INK_ERROR, "Its check failed: it may not start");
		if (way == FR_WAY_TRY)
			say(scr, FR_INK_ACC, off_on(line, run, false, " boots"));
		else if (p->tier == FR_TIER_BAD)
			say(scr, FR_INK_ERROR, "Maybe no way back without a flash programmer");
		else if (p->tier == FR_TIER_SAME)
			say(scr, FR_INK_DIM, "A trial first is safer");
		return;
	case FR_WAY_SELECT:
	case FR_WAY_KEEP:
		say_slot(scr, FR_INK_TEXT, "Slot ", t, " will be kept as the boot slot");
		break;
	case FR_WAY_PUT_BACK:
		say_slot(scr, FR_INK_TEXT, "Slot ", t, "'s record goes back: checked again");
		say(scr, FR_INK_TEXT, "Starts are unchanged");
		return;
	default:
		return;
	}
	if ((p->flags & FR_BEGIN_F_FORCE) != 0u)
		say(scr, FR_INK_ERROR, "Forced: refusals are off");
}

/* ---- the slot menu ---- */

static uint8_t tier_of(const struct fr_rec_status *st, uint8_t act)
{
	struct fr_act_plan plan;

	fr_rec_act(st, act, true, &plan);
	return plan.tier;
}

static unsigned target_of(const struct fr_rec_status *st, uint8_t act)
{
	struct fr_act_plan plan;

	fr_rec_act(st, act, true, &plan);
	return plan.target;
}

/* An action's own words: what it does, its soft key and its sheet's
 * question; k is the slot it acts on. */
struct words {
	const char *row, *row_end, *soft, *ask, *ask_end;
};

static const struct words *words_of(uint8_t act)
{
	static const struct words w[4] = {
		{ "Try Slot ", " once (suggested)", "Try once", "Try Slot ", " once?" },
		{ "Make Slot ", " the boot slot", "Set boot slot", "Make Slot ", " the boot slot?" },
		{ "Keep Slot ", "", "Keep", "Keep Slot ", "?" },
		{ "Put Slot ", "'s record back", "Put back", "Put Slot ", "'s record back?" },
	};

	return &w[((unsigned)act - FR_ACT_TRY) & 3u];
}

/* What a try or a switch of a slot of this tier leaves to go wrong, for
 * its sheet, where the row before says the slot's kind, or for the note
 * under its row, which has to say it before the hold; the ink says how bad. */
static const char *warning(uint8_t act, uint8_t tier, unsigned run, bool on_sheet, char *line,
			   enum fr_ink *ink)
{
	*ink = FR_INK_ACC;
	if (act == FR_ACT_TRY)
		return off_on(line, run, on_sheet, " boots.");
	switch (tier) {
	case FR_TIER_FRONT:
		return on_sheet ? "Try it once first." :
				  "Try it once first: recovery may not open from it.";
	case FR_TIER_FOREIGN:
		*ink = on_sheet ? FR_INK_ACC : FR_INK_ERROR;
		return on_sheet ? "Try it once first." : "Try it once first: no recovery from it.";
	case FR_TIER_BAD:
		*ink = FR_INK_ERROR;
		return "Maybe no way back without a flash programmer.";
	default:
		*ink = FR_INK_DIM;
		return "A trial first is safer.";
	}
}

static const char *tier_word(uint8_t tier)
{
	return tier == FR_TIER_FRONT ? "another front" :
	       tier == FR_TIER_FOREIGN ? "not waffle-boot" :
	       tier == FR_TIER_BAD ? "check failed" : "";
}

/* What can be done with the slot that is not running, or with the running
 * one in its trial start: a row an action, its key, its words, how far the
 * slot is from the running front, and its warning under it. What the
 * bottom row says of the slot goes to foot. */
static void menu_rows(struct fr_screen *scr, const struct fr_rec_status *st, unsigned run,
		      char *foot)
{
	const unsigned b = 1u - run;
	struct fr_act_plan sw;
	char line[FR_ROW_MAX + 1u], note[FR_ROW_MAX + 1u];
	unsigned y = TEXT_Y;
	size_t at;

	fr_screen_soft(scr, 0, FR_INK_TEXT, "Back");
	if (!st->running.established) {
		say(scr, FR_INK_ACC, refusal(FR_WR_NOT_RUNNING, false));
		return;
	}
	for (unsigned cell = 1; cell < 4u; cell++) {
		const uint8_t act = fr_ui_act(st, cell);
		const struct words *w = words_of(act);
		const uint8_t tier = act == FR_ACT_TRY || act == FR_ACT_SWITCH ? tier_of(st, act) :
										 (uint8_t)FR_TIER_NONE;
		const unsigned t = target_of(st, act);
		const char key[2] = { (char)('1' + cell), '\0' };
		enum fr_ink ink;

		if (act == FR_ACT_NONE)
			break;
		at = 0;
		put(line, &at, FR_C_INK FR_A_ACC FR_C_SMALL "M");
		put(line, &at, key);
		put(line, &at, FR_C_TO "\x0e" FR_C_INK FR_A_TEXT FR_C_BODY);	/* x 56 */
		put(line, &at, w->row);
		put(line, &at, t == 0u ? "1" : "2");
		put(line, &at, act == FR_ACT_KEEP && t == run ? ", the running slot" : w->row_end);
		put(line, &at, FR_C_SMALL FR_C_INK);
		put(line, &at, tier == FR_TIER_FRONT ? FR_A_ACC : FR_A_ERROR);
		put(line, &at, FR_C_RIGHT);
		put(line, &at, tier_word(tier));
		(void)fr_screen_row(scr, y, TEXT_H, FR_INK_TEXT, line);
		y += TEXT_H;
		fr_screen_soft(scr, cell, FR_INK_TEXT, w->soft);
		if (tier == FR_TIER_NONE)
			continue;
		at = 0;
		put(line, &at, FR_C_SMALL FR_C_TO "\x0e");
		put(line, &at, warning(act, tier, run, false, note, &ink));
		(void)fr_screen_row(scr, y, NOTE_H, ink, line);
		if (ink == FR_INK_ERROR)
			fr_screen_soft(scr, cell, FR_INK_ERROR, w->soft);
		y += NOTE_H + 2u;
	}
	fr_rec_act(st, FR_ACT_SWITCH, true, &sw);
	line[0] = '\0';
	if (sw.status == FR_WR_ALREADY)
		slot_text(line, "Slot ", b, " is the boot slot already.");
	else if (sw.status == FR_WR_IMAGE)
		slot_text(line, "Slot ", b, " holds nothing that starts.");
	else if (st->selector_ok && fr_selected_slot(st->sel.index) == b)
		slot_text(line, "Slot ", b, " starts once at the next start.");
	else if (y == TEXT_Y)
		slot_text(line, "Nothing to choose for Slot ", b, ".");
	at = 0;
	if (y != TEXT_Y)
		put(foot, &at, "Hold a key for 5 s to confirm.");
	if (line[0] == '\0')
		return;
	if (y + TEXT_H <= FOOT_Y) {
		text_row(scr, y, TEXT_H, FR_INK_DIM, FR_C_SMALL, line);
	} else {
		/* no room for both: the slot's state */
		at = 0;
		put(foot, &at, line);
	}
}

/* A hold's sheet: the action again, and its warnings. */
static void sheet(struct fr_screen *scr, const struct fr_rec_status *st, const struct fr_ui *ui,
		  unsigned run)
{
	const struct words *w = words_of(ui->act);
	const uint8_t tier = tier_of(st, ui->act);
	const unsigned t = target_of(st, ui->act);
	char line[FR_ROW_MAX + 1u];
	const char *warn;
	enum fr_ink ink;
	size_t at = 0;

	fr_screen_soft(scr, 1, FR_INK_TEXT, "");
	fr_screen_soft(scr, 2, FR_INK_TEXT, "");
	fr_screen_soft(scr, 3, FR_INK_TEXT, "");
	fr_screen_soft(scr, 0, FR_INK_TEXT, "Cancel");
	fr_screen_soft(scr, ui->cell, FR_INK_ERROR, "Keep holding");
	put(line, &at, w->ask);
	put(line, &at, t == 0u ? "1" : "2");
	put(line, &at, w->ask_end);
	fr_screen_sheet(scr, ui->cell, ui->hold_pm, line);
	if (ui->act == FR_ACT_KEEP) {
		slot_text(line, "Slot ", t, " will be kept as the boot slot.");
		fr_screen_sheet_row(scr, FR_INK_DIM, line);
		return;
	}
	if (ui->act == FR_ACT_PUT_BACK) {
		slot_text(line, "Slot ", t, "'s record goes back: checked again.");
		fr_screen_sheet_row(scr, FR_INK_DIM, line);
		fr_screen_sheet_row(scr, FR_INK_DIM, "Starts are unchanged.");
		return;
	}
	slot_will(line, t, t < 2u ? slot_version(&st->slot[t]) : NULL,
		  ui->act == FR_ACT_TRY ? " starts once, as a trial." : " will be the boot slot.");
	fr_screen_sheet_row(scr, FR_INK_DIM, line);
	if (tier == FR_TIER_FRONT)
		fr_screen_sheet_row(scr, FR_INK_ACC, "Another front: recovery may not open.");
	else if (tier == FR_TIER_FOREIGN)
		fr_screen_sheet_row(scr, FR_INK_ERROR, "Not waffle-boot: no recovery from it.");
	else if (tier == FR_TIER_BAD)
		fr_screen_sheet_row(scr, FR_INK_ERROR, ui->act == FR_ACT_TRY ?
				    "Its check failed: it may not start." :
				    "Its check failed: nothing will check it again.");
	warn = warning(ui->act, tier, run, true, line, &ink);
	fr_screen_sheet_row(scr, ink, warn);
}

/* ---- the main screen ---- */

/* The bottom row: a note at its left; at its right USB and the running
 * image's version with the front's, "v1.0.0 F11", or the front's alone. */
static void foot(struct fr_screen *scr, const struct fr_rec_status *st, bool usb,
		 const char *left)
{
	char line[FR_ROW_MAX + 1u], n[12], v[FR_VERSION_TEXT_MAX + 1u];
	size_t at = 0;

	put(line, &at, FR_C_SMALL);
	put(line, &at, left);
	put(line, &at, FR_C_RIGHT);
	if (usb)
		put(line, &at, "USB  ");
	if (st->own_desc && version_text(v, st->desc.bl_version)[0] != '\0') {
		put(line, &at, v);
		put(line, &at, " ");
	}
	n[fr_text_dec(n, FR_FRONT_VERSION)] = '\0';
	put(line, &at, "F");
	put(line, &at, n);
	(void)fr_screen_row(scr, FOOT_Y, FOOT_H, FR_INK_DIM, line);
}

static const char *why_text(const struct fr_rec_status *st)
{
	return st->why == FR_WHY_CHECK ? "This image failed its check." :
	       st->why == FR_WHY_COUNT ? "3 starts in a row did not finish." : "";
}

/* How to write an image, or why none can be written; with a write's result
 * shown, what a request since was refused for. True when the boot slot has
 * to be changed first. */
static bool ask_row(struct fr_screen *scr, const struct fr_rec_status *st,
		    const struct fr_proto *p, bool usb, const struct fr_ui *ui, unsigned run)
{
	const bool after = p != NULL && p->made;
	unsigned refused = FR_WR_OK;

	if (ui != NULL && ui->refusal != FR_WR_OK) {
		/* an action held to its end that did not start */
		say(scr, FR_INK_ERROR, refusal(ui->refusal, after));
		return ui->refusal == FR_WR_SELECTED_BAD;
	}
	if (p != NULL && p->phase == FR_PH_DONE) {
		refused = p->refused;
		if (refused != FR_WR_OK)
			say(scr, FR_INK_ACC, refusal(refused, true));
	} else if (damaged(st) && st->target < 2u && st->target != run &&
		   st->slot[st->target].good) {
		/* the only good slot is not replaced (S-02.084): the row of
		 * the damaged slot says what a start does */
	} else if (st->target == FR_NO_SLOT &&
		   !(st->select_target == run && st->select_refusal == FR_WR_OK)) {
		/* as a start's refusal: a good running slot with no front */
		refused = st->refusal;
		say(scr, FR_INK_ACC, refused == FR_WR_FRONT ?
		    "No write: running slot has no waffle-boot front" : refusal(refused, after));
	} else if (!usb) {
		say(scr, FR_INK_TEXT, "Connect a computer to write an image");
	} else if (st->target != FR_NO_SLOT) {
		say_slot(scr, FR_INK_TEXT, "Connected: the computer writes Slot ", st->target, "");
	} else {
		say(scr, FR_INK_TEXT, "Waiting for the computer");
	}
	return refused == FR_WR_SELECTED_BAD;
}

/* An image on its way: for a trial, or to be kept; how much came. */
static void receiving(struct fr_screen *scr, const struct fr_proto *p, unsigned run)
{
	/* the slot this transfer was begun for (S-02.093's flags) */
	const unsigned k = p->plan_target < 2u ? p->plan_target : run;
	char line[FR_ROW_MAX + 1u], n[12];
	size_t at = 0;

	if (p->plan_way == FR_WAY_TRIAL)
		say(scr, FR_INK_ACC, "Trial: the image starts once");
	else if (p->plan_way == FR_WAY_SELECT)
		say_slot(scr, FR_INK_TEXT, "Slot ", k, " (tried) will be kept");
	percent_row(scr, "Receiving",
		    p->len != 0u ? (unsigned)((uint64_t)p->got * 1000u / p->len) : 0u);
	n[fr_text_dec(n, p->got / 1024u)] = '\0';
	put(line, &at, n);
	put(line, &at, " of ");
	n[fr_text_dec(n, p->len / 1024u)] = '\0';
	put(line, &at, n);
	put(line, &at, k == 0u ? " KiB for Slot 1" : " KiB for Slot 2");
	next_row(scr, FR_INK_DIM, line);
}

static void writing(struct fr_screen *scr, const struct fr_proto *p)
{
	const unsigned t = p->w.target;
	char line[FR_ROW_MAX + 1u];

	if (p->w.way == FR_WAY_IN_PLACE) {
		/* drawn once, before the first erase: no bar */
		say_slot(scr, FR_INK_ACC, "Writing Slot ", t, " in place: keep the power on");
		say(scr, FR_INK_ERROR, "A power cut now leaves nothing that starts");
		return;
	}
	slot_text(line, p->w.act != FR_ACT_NONE ? "Changing Slot " :
			p->w.state == FR_WS_READBACK ? "Checking Slot " : "Writing Slot ", t, "");
	percent_row(scr, line, fr_writer_progress(&p->w));
	say(scr, FR_INK_ACC, "Keep the power on");
}

/* S-02.084: what is about to be written, and how to stop it. */
static void countdown(struct fr_screen *scr, const struct fr_proto *p, unsigned run)
{
	char t[12];
	const size_t n = fr_text_dec(t, p->count_left);

	t[n] = ' ';
	t[n + 1u] = 's';
	t[n + 2u] = '\0';
	what_rows(scr, p, run);
	step_row(scr, "Starts in", p->count_pm, t);
	say(scr, FR_INK_DIM, "Cancel, or switch the unit off, to stop it");
	fr_screen_soft(scr, 0, FR_INK_TEXT, "Cancel");
}

static void done(struct fr_screen *scr, const struct fr_rec_status *st, const struct fr_proto *p,
		 unsigned run)
{
	const unsigned t = p->w.target;
	const bool trial = p->w.way == FR_WAY_TRIAL || p->w.way == FR_WAY_TRY;
	const char *how;
	char line[FR_ROW_MAX + 1u];

	switch (p->w.way) {
	case FR_WAY_TRIAL:
		how = " written for one trial";	/* at the next start (S-02.023) */
		break;
	case FR_WAY_TRY:
		how = " starts once, as a trial";
		break;
	case FR_WAY_SWITCH:
		how = " is the boot slot";
		break;
	case FR_WAY_SELECT:
	case FR_WAY_KEEP:
		how = " kept as the boot slot";
		break;
	case FR_WAY_PUT_BACK:
		how = "'s record is back: checked";
		break;
	case FR_WAY_IN_PLACE:
		how = " written, still the boot slot";
		break;
	default:
		how = " written, now the boot slot";
		break;
	}
	say_slot(scr, FR_INK_OK, "Done: Slot ", t, how);
	/* with the running slot damaged, its row says what a start does */
	if (p->w.way != FR_WAY_PUT_BACK && !damaged(st))
		say(scr, FR_INK_DIM, trial ? "Restart to try it" : "Restart to start it");
	if (trial)
		say(scr, FR_INK_ACC, off_on(line, run, false, " boots"));
}

static void failed(struct fr_screen *scr, const struct fr_rec_status *st, const struct fr_proto *p)
{
	const bool nothing = p->result == FR_WR_STOPPED || p->result == FR_WR_CANCELED;

	say(scr, nothing ? FR_INK_ACC : FR_INK_ERROR,
	    p->result == FR_WR_TRIAL_STATE && (p->flags & FR_BEGIN_F_SELECT) ?
	    "Failed: no keep after a write; restart first" : refusal(p->result, p->made));
	if (fr_rec_rescue(st))
		return;			/* the slot's row says what a start does */
	if (p->result == FR_WR_SELECT_FIRST) {
		say(scr, FR_INK_DIM, "No slot was written");
	} else if (p->result != FR_WR_SELECTOR) {
		say(scr, FR_INK_DIM, "The unit starts as before");
	} else if (st->slot[0].good && st->slot[1].good) {
		say(scr, FR_INK_DIM, "Both slots checked: either boots");
	} else {
		/* the slot written read back checked, the other one failed its
		 * check: what the selector, as it reads now, leads to */
		switch (fr_rec_reach(st)) {
		case FR_REACH_NAMED:
			say_slot(scr, FR_INK_DIM, "A restart boots Slot ",
				 fr_selected_slot(st->sel.index), " (checked)");
			break;
		case FR_REACH_FALLBACK:
			/* the fallback is to slot 1, shown as slot 2 */
			say(scr, FR_INK_DIM, "The 2nd restart boots Slot 2 (checked)");
			break;
		default:
			say(scr, FR_INK_ERROR, "No checked slot: write again");
			break;
		}
	}
	if (p->result == FR_WR_FRONT)
		say(scr, FR_INK_DIM, "A new front needs a trial start");
}

/* A write of the running slot that did not end well: what a start reaches
 * now, whatever is asked next. */
static void state_rows(struct fr_screen *scr, const struct fr_rec_status *st, unsigned run)
{
	const unsigned reach = fr_rec_reach(st);
	const enum fr_ink ink = reach == FR_REACH_NAMED || reach == FR_REACH_FALLBACK ?
				FR_INK_ACC : FR_INK_ERROR;

	if (damaged(st))
		/* the first start of a fallback boots the damaged slot once */
		say_slot(scr, ink, "Slot ", run, reach == FR_REACH_NAMED ?
			 " is damaged: a restart boots the other slot" :
			 reach == FR_REACH_FALLBACK ?
			 " is damaged: the 2nd restart boots the other slot" :
			 " is damaged: write again before a power-off");
	else if (fr_rec_rescue(st))
		/* written and read back checked, the selector not settled, the
		 * other slot failed */
		say_slot(scr, ink, "Slot ", run, reach == FR_REACH_NAMED ?
			 " is written: a restart boots it" :
			 reach == FR_REACH_FALLBACK ?
			 " is written: the 2nd restart boots it" :
			 " is written, not yet the boot slot: write it again");
	/* S-02.084: no start would reach a good slot, and no host may be
	 * there to say so */
	if (fr_rec_held(st))
		say(scr, FR_INK_ERROR, "Keep the power on until a write has finished");
}

/* In the tried slot's own recovery: how it is kept. */
static void trial_row(struct fr_screen *scr, const struct fr_rec_status *st, unsigned run)
{
	unsigned cell = 1;
	char end[] = ": to keep it, M4 then M2";

	while (cell < 3u && fr_ui_act(st, cell) != FR_ACT_KEEP)
		cell++;
	end[sizeof end - 2u] = (char)('1' + cell);
	say_slot(scr, FR_INK_ACC, "Trial start of Slot ", run, end);
}

void fr_rec_screen(struct fr_screen *scr, const struct fr_rec_status *st,
		   const struct fr_proto *p, bool usb, const struct fr_ui *ui)
{
	const unsigned run = st->running.slot < 2u ? st->running.slot : 0u;
	const unsigned phase = p != NULL ? p->phase : FR_PH_IDLE;
	const bool quiet = phase == FR_PH_IDLE || phase == FR_PH_DONE || phase == FR_PH_FAILED;
	const bool menu = quiet && ui != NULL &&
			  (ui->screen == FR_UI_SLOTS || ui->screen == FR_UI_HOLD);
	/* the slot a write changes, while it runs */
	const unsigned under = phase == FR_PH_WRITING && p->w.act == FR_ACT_NONE ? p->w.target : 2u;

	fr_screen_text(scr, menu ? "RECOVERY: BOOT SLOT" : "RECOVERY");
	slot_row(scr, st, 0, under == 0u);
	slot_row(scr, st, 1, under == 1u);
	if (menu) {
		char left[FR_ROW_MAX + 1u];

		left[0] = '\0';
		menu_rows(scr, st, run, left);
		foot(scr, st, usb, left);
		if (ui->screen == FR_UI_HOLD)
			sheet(scr, st, ui, run);
		return;
	}
	if (quiet) {
		/* the way to the slot menu, brighter where the boot slot fails
		 * its check and so no write is taken */
		const bool first = ask_row(scr, st, p, usb, ui, run);

		fr_screen_soft(scr, 3, first ? FR_INK_ACC : FR_INK_TEXT, "Boot slot");
	}
	switch (phase) {
	case FR_PH_RECEIVING:
		receiving(scr, p, run);
		break;
	case FR_PH_WRITING:
		writing(scr, p);
		break;
	case FR_PH_COUNTDOWN:
		countdown(scr, p, run);
		break;
	case FR_PH_DONE:
		done(scr, st, p, run);
		break;
	case FR_PH_FAILED:
		failed(scr, st, p);
		break;
	default:
		if (st->select_target == run && st->select_refusal == FR_WR_OK)
			trial_row(scr, st, run);
		break;
	}
	if (quiet || phase == FR_PH_RECEIVING)
		state_rows(scr, st, run);
	if (phase != FR_PH_COUNTDOWN)
		unknown_row(scr, st);
	foot(scr, st, usb, why_text(st));
}
