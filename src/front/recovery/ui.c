/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Recovery's keys (S-02.084, S-15.151): the main screen, the slot menu, a
 * hold's sheet and a host's countdown, driven by one key reading at a time
 * (fr_keys_one()). M1 to M4 are the soft keys: M1 goes back or cancels, as
 * key 8 does, and the slot menu's actions stand on M2, M3 and M4.
 *
 * No key acts until a reading has shown every key up, after entry (which
 * follows the front's line under the logo, S-13c.025, so the chord's own
 * keys choose nothing) and after each change of screen; a reading that did
 * not come, or shows more than one key, is no key and ends a hold. The key
 * that chooses an action is the one held: its press opens the sheet, and
 * the action starts only when that key was read down, alone, in every
 * reading for FR_HOLD_US. Anything else before that closes the sheet.
 */
#include "front/start/start.h"

/* S-02.084: a keep is offered for a slot that started, or runs: that
 * slot, or FR_NO_SLOT. */
static unsigned keep_slot(const struct fr_rec_status *st)
{
	const unsigned a = st->running.slot < 2u ? st->running.slot : 0u;
	struct fr_act_plan plan;

	fr_rec_act(st, FR_ACT_KEEP, true, &plan);
	if (plan.status != FR_WR_OK || !(plan.target == a || st->slot[1u - a].started))
		return FR_NO_SLOT;
	return plan.target;
}

bool fr_ui_offers(const struct fr_rec_status *st, uint8_t act)
{
	struct fr_act_plan plan;

	if (act == FR_ACT_KEEP)
		return keep_slot(st) != FR_NO_SLOT;
	fr_rec_act(st, act, true, &plan);
	if (plan.status != FR_WR_OK)
		return false;
	/* a slot that came up from its trial is made the boot slot by its
	 * keep: the menu leaves out the switch to it (the host's switch is
	 * unchanged) */
	return act != FR_ACT_SWITCH || keep_slot(st) != plan.target;
}

/* At most three are offered at once: a keep of the slot that is not running
 * takes the switch's place, and a record is put back only where that slot is
 * tried, which leaves the running slot no keep. */
uint8_t fr_ui_act(const struct fr_rec_status *st, unsigned cell)
{
	for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
		if (fr_ui_offers(st, act) && --cell == 0u)
			return act;
	return FR_ACT_NONE;
}

static void show(struct fr_ui *u, uint8_t screen)
{
	u->screen = screen;
	u->armed = false;
	u->hold_pm = 0;
}

void fr_ui_reset(struct fr_ui *u)
{
	show(u, FR_UI_MAIN);
	u->act = FR_ACT_NONE;
	u->refusal = FR_WR_OK;
}

void fr_ui_count(struct fr_ui *u)
{
	fr_ui_reset(u);
	show(u, FR_UI_COUNT);
}

/* The key's cell, M1 to M4 as 0 to 3, the device's key 8 as M1's; 4: none. */
static unsigned cell_of(const struct fr_ui *u, unsigned key)
{
	static const uint8_t keys[4] = { FR_KEY_1, FR_KEY_2, FR_KEY_3, FR_KEY_4 };

	if (key == fr_dev_or_default(u->dev)->key_back)
		return 0;
	for (unsigned i = 0; i < 4u; i++)
		if (key == keys[i])
			return i;
	return 4;
}

/* A key went down, armed. True when it stops the countdown. */
static bool press(struct fr_ui *u, const struct fr_rec_status *st, unsigned key, uint64_t now)
{
	const unsigned cell = cell_of(u, key);

	if (cell == 0u) {
		if (u->screen == FR_UI_COUNT)
			return true;
		if (u->screen == FR_UI_SLOTS)
			show(u, FR_UI_MAIN);
	} else if (u->screen == FR_UI_MAIN && cell == 3u) {
		u->refusal = FR_WR_OK;
		show(u, FR_UI_SLOTS);
	} else if (u->screen == FR_UI_SLOTS && cell < 4u) {
		const uint8_t act = fr_ui_act(st, cell);

		if (act != FR_ACT_NONE) {
			show(u, FR_UI_HOLD);
			u->act = act;
			u->key = (uint8_t)key;
			u->cell = (uint8_t)cell;
			u->hold_from = now;
		}
	}
	return false;
}

/* The actions the slot menu shows, a bit each. */
static uint8_t offered(const struct fr_rec_status *st)
{
	uint8_t m = 0;

	for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
		if (fr_ui_offers(st, act))
			m |= (uint8_t)(1u << act);
	return m;
}

bool fr_ui_key(struct fr_ui *u, const struct fr_rec_status *st, unsigned key, uint64_t now,
	       uint8_t *act)
{
	bool stop = false;

	*act = FR_ACT_NONE;
	if (u->screen == FR_UI_HOLD) {
		const uint64_t held = now - u->hold_from;

		if (key != u->key || fr_ui_act(st, u->cell) != u->act) {
			/* released, unread, another key with it, or an action
			 * that is no longer there: the slot menu as it was */
			show(u, FR_UI_SLOTS);
			return false;
		}
		if (held >= FR_HOLD_US) {
			*act = u->act;
			fr_ui_reset(u);
			return true;
		}
		u->hold_pm = (uint16_t)((uint32_t)held / (FR_HOLD_US / 1000u));
		return false;
	}
	if (u->screen == FR_UI_SLOTS) {
		const uint8_t now_offered = offered(st);

		/* the keys mean something else: not before a release */
		if (now_offered != u->offered)
			u->armed = false;
		u->offered = now_offered;
	}
	if (key == FR_KEYS_NONE) {
		u->armed = true;
		return false;
	}
	if (u->armed && key != FR_KEYS_UNREAD && key != FR_KEYS_MANY)
		stop = press(u, st, key, now);
	/* the next key acts only after every key was seen up again */
	u->armed = false;
	return stop;
}
