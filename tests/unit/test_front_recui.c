/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Recovery's keys (src/front/recovery/ui.c, S-02.084): one reading at a time,
 * as fr_keys_one() gives it. No key acts until a reading shows every key
 * up, after entry and after every change of screen; a reading that did not
 * come, or shows two keys, arms nothing and disarms. M4 opens the slot
 * menu; there M2 to M4 stand for the actions offered, at most three, and
 * M1 and key 8 go back. An action's key opens its sheet and starts its hold
 * at once: that key read down alone in every reading for 5 s starts the
 * action, and anything else before that closes the sheet. During a host's
 * countdown M1 or key 8 stops it. On the OP-1F the same keys M1 to M4 and
 * its own Back (S-18.030).
 */
#include <string.h>

#include "support/check.h"

#include "front/recovery/proto.h"
#include "front/psoc/psoc.h"
#include "front/start/start.h"

#define MS 1000u
#define GAP (50u * MS)		/* FR_KEYS_GAP_US */
#define M1 FR_KEY_1
#define M2 FR_KEY_2
#define M3 FR_KEY_3
#define M4 FR_KEY_4
#define HOLD_N 100u		/* the readings from the first to FR_HOLD_US */

static struct fr_rec_status rst;
static struct fr_ui ui;
static uint64_t now;

/* Slot 0 runs and is selected {00 01}; slot 1 holds a waffle-boot image
 * with the same front, tried, and its trial start marked: every action but
 * the switch is offered, the keep making slot 1 the boot slot. */
static void base(void)
{
	memset(&rst, 0, sizeof rst);
	rst.why = FR_WHY_KEYS;
	rst.running.established = true;
	rst.running.slot = 0;
	rst.selector_ok = true;
	rst.sel.index = 0x00;
	rst.sel.verified = 0x01;
	for (unsigned k = 0; k < 2u; k++) {
		rst.slot[k].good = true;
		rst.slot[k].has_desc = rst.slot[k].has_front = rst.slot[k].bootable = true;
		rst.slot[k].rec.tag = FR_TAG;
		rst.slot[k].rec.length = 0x4000u;
		rst.slot[k].has_log = true;
		rst.slot[k].log0 = 0xFFu;
	}
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rst.slot[1].started = true;
	rst.slot[1].log0 = FR_LOG0_MARKED;
	rst.own_desc = true;
	fr_rec_target(&rst);
	fr_ui_reset(&ui);
	now = 1000000u;
}

/* base(), then for a switch slot 1's trial start not marked, so that no
 * keep is offered and the switch is: every action offered. */
static void base_for(uint8_t act)
{
	base();
	if (act == FR_ACT_SWITCH) {
		rst.slot[1].started = false;
		fr_rec_target(&rst);
	}
}

/* One reading, GAP after the last; true when an action was held to its end. */
static bool rd(unsigned key, uint8_t *act)
{
	uint8_t a = 0xEEu;
	bool go;

	now += GAP;
	go = fr_ui_key(&ui, &rst, key, now, &a);
	if (act != NULL)
		*act = a;
	CHECK(go == (a != FR_ACT_NONE));
	return go;
}

/* n readings of one key; true when any started an action. */
static bool rd_n(unsigned key, unsigned n, uint8_t *act)
{
	bool any = false;

	while (n--)
		any |= rd(key, act);
	return any;
}

/* The slot menu from the main screen, every key up again. */
static void to_menu(void)
{
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(!rd(M4, NULL));
	CHECK(ui.screen == FR_UI_SLOTS && !ui.armed);
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(ui.armed);
}

/* The key that stands for an offered action. */
static unsigned key_of(uint8_t act)
{
	static const uint8_t keys[4] = { 0, M2, M3, M4 };

	for (unsigned cell = 1; cell < 4u; cell++)
		if (fr_ui_act(&rst, cell) == act)
			return keys[cell];
	CHECK(false);
	return 0;
}

/* The first reading of act's key on the menu: its sheet, the hold begun. */
static unsigned to_hold(uint8_t act)
{
	const unsigned key = key_of(act);

	to_menu();
	CHECK(!rd(key, NULL));
	CHECK(ui.screen == FR_UI_HOLD && ui.act == act && ui.key == key && ui.hold_pm == 0u);
	CHECK(fr_ui_act(&rst, ui.cell) == act);
	return key;
}

/* Recovery entered with M4 still held: nothing acts until a reading shows
 * no key; unread and two-key readings never arm. S-15.151's "Before the
 * first screen": the entry is after the front's line, and no reading is
 * taken while it shows, so the chord's own keys, or any key pressed or held
 * under the line, choose nothing until every key has read up. */
static void test_gate_entry(void)
{
	static const unsigned noarm[] = { M4, FR_KEYS_UNREAD, FR_KEYS_MANY, M1,
					  FR_KEY_8, 0x00u, 0x3Fu };

	base();
	CHECK(ui.screen == FR_UI_MAIN && !ui.armed);
	CHECK(!rd_n(M4, 200, NULL));
	CHECK(ui.screen == FR_UI_MAIN && !ui.armed);
	/* readings that are not "no key", in every order: never armed */
	for (unsigned i = 0; i < ARRAY_LEN(noarm); i++)
		for (unsigned j = 0; j < ARRAY_LEN(noarm); j++) {
			CHECK(!rd(noarm[i], NULL));
			CHECK(!rd(noarm[j], NULL));
			CHECK(!rd(M4, NULL));
			CHECK(ui.screen == FR_UI_MAIN && !ui.armed);
		}
	/* a release arms; an unread or two-key reading after it disarms */
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(ui.armed);
	CHECK(!rd(FR_KEYS_UNREAD, NULL));
	CHECK(!ui.armed);
	CHECK(!rd(M4, NULL));
	CHECK(ui.screen == FR_UI_MAIN);
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(!rd(FR_KEYS_MANY, NULL));
	CHECK(!rd(M4, NULL));
	CHECK(ui.screen == FR_UI_MAIN);
	to_menu();
	/* on the main screen no other key does anything */
	for (unsigned k = 0; k < 64u; k++) {
		if (k == M4)
			continue;
		fr_ui_reset(&ui);
		CHECK(!rd(FR_KEYS_NONE, NULL));
		CHECK(!rd(k, NULL));
		CHECK(ui.screen == FR_UI_MAIN);
	}
}

/* After each change of screen a release is needed again: M4, which opened
 * the menu, held on starts no hold of the action it stands for there. */
static void test_gate_screens(void)
{
	uint8_t act;

	base();
	CHECK(fr_ui_act(&rst, 3) == FR_ACT_PUT_BACK);
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(!rd(M4, NULL));
	CHECK(ui.screen == FR_UI_SLOTS);
	CHECK(!rd_n(M4, 200, NULL));
	CHECK(ui.screen == FR_UI_SLOTS && !ui.armed);
	/* another key without a release between: nothing either */
	CHECK(!rd_n(M2, 200, NULL));
	CHECK(ui.screen == FR_UI_SLOTS && !ui.armed);
	/* M1 and key 8 go back, each after a release */
	for (unsigned i = 0; i < 2u; i++) {
		CHECK(!rd(FR_KEYS_NONE, NULL));
		CHECK(!rd(i != 0u ? FR_KEY_8 : M1, NULL));
		CHECK(ui.screen == FR_UI_MAIN && !ui.armed);
		CHECK(!rd(M4, NULL));
		CHECK(ui.screen == FR_UI_MAIN);
		to_menu();
	}
	/* no other key does anything on the menu, but the actions' three */
	for (unsigned k = 0; k < 64u; k++) {
		if (k == M1 || k == FR_KEY_8 || k == M2 || k == M3 || k == M4)
			continue;
		CHECK(!rd(FR_KEYS_NONE, NULL));
		CHECK(!rd_n(k, 200, NULL));
		CHECK(ui.screen == FR_UI_SLOTS);
	}
	/* after an action started the main screen comes, and the key still
	 * held does nothing */
	base();
	to_hold(FR_ACT_PUT_BACK);
	CHECK(rd_n(M4, HOLD_N, &act) && act == FR_ACT_PUT_BACK);
	CHECK(ui.screen == FR_UI_MAIN && !ui.armed);
	CHECK(!rd_n(M4, 200, NULL));
	CHECK(ui.screen == FR_UI_MAIN);
}

/* Each action's key held alone for 5 s from its first reading starts that
 * action and no other, no reading earlier. */
static void test_hold(void)
{
	for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++) {
		uint8_t got = FR_ACT_NONE;
		uint64_t from;
		unsigned key, n = 0;

		base_for(act);
		key = to_hold(act);
		from = now;
		while (!rd(key, &got)) {
			n++;
			CHECK(now - from < FR_HOLD_US);
			CHECK(ui.screen == FR_UI_HOLD);
			CHECK(ui.hold_pm == n * 1000u / HOLD_N);
			if (n > 2u * HOLD_N)
				break;
		}
		CHECK(got == act && now - from == FR_HOLD_US && n == HOLD_N - 1u);
		CHECK(ui.screen == FR_UI_MAIN && !ui.armed);
	}
}

/* A hold broken at any reading, by a release, a reading that did not come,
 * two keys or any other key, starts nothing: the sheet closes, the slot
 * menu is there, and the key still held or pressed again without a
 * release does nothing. */
static void test_hold_broken(void)
{
	static const unsigned breaks[] = { FR_KEYS_NONE, FR_KEYS_UNREAD, FR_KEYS_MANY,
					   M1, FR_KEY_8, 0x00u, 0x3Fu };

	for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
		for (unsigned i = 0; i < ARRAY_LEN(breaks); i++)
			for (unsigned at = 0; at < HOLD_N; at += 11u) {
				unsigned key;

				base_for(act);
				key = to_hold(act);
				CHECK(!rd_n(key, at, NULL));
				CHECK(ui.screen == FR_UI_HOLD);
				CHECK(!rd(breaks[i], NULL));
				CHECK(ui.screen == FR_UI_SLOTS && !ui.armed && ui.hold_pm == 0u);
				CHECK(!rd_n(key, 2u * HOLD_N, NULL));
				CHECK(ui.screen == FR_UI_SLOTS);
				/* released and pressed: from zero again */
				CHECK(!rd(FR_KEYS_NONE, NULL));
				CHECK(!rd_n(key, HOLD_N, NULL));
				CHECK(ui.screen == FR_UI_HOLD && ui.hold_pm == 990u);
				CHECK(rd(key, NULL));
			}
	/* every other key breaks it as well */
	for (unsigned k = 0; k < 64u; k++) {
		unsigned key;

		base();
		key = to_hold(FR_ACT_TRY);
		if (k == key)
			continue;
		CHECK(!rd_n(key, HOLD_N - 1u, NULL));
		CHECK(!rd(k, NULL));
		CHECK(ui.screen == FR_UI_SLOTS);
	}
}

/* What a key stands for changing while the menu shows: a key pressed at
 * that reading does nothing, and a hold whose action went ends. */
static void test_offers_change(void)
{
	base();
	to_menu();
	rst.slot[1].started = false;	/* M3 was the keep, and is the switch */
	fr_rec_target(&rst);
	CHECK(fr_ui_act(&rst, 2) == FR_ACT_SWITCH);
	CHECK(!rd_n(M3, 2u * HOLD_N, NULL));
	CHECK(ui.screen == FR_UI_SLOTS);
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(!rd(M3, NULL));
	CHECK(ui.screen == FR_UI_HOLD && ui.act == FR_ACT_SWITCH);
	CHECK(!rd_n(M3, HOLD_N - 1u, NULL));
	rst.slot[1].started = true;
	fr_rec_target(&rst);
	CHECK(!rd_n(M3, 2u * HOLD_N, NULL));
	CHECK(ui.screen == FR_UI_SLOTS);
}

/* The countdown before a host's write: M1 or key 8 stops it, once every
 * key was read up while it shows; no other key does anything. */
static void test_countdown(void)
{
	for (unsigned k = 0; k < 64u; k++) {
		uint8_t act = 0xEEu;
		bool stop;

		base();
		to_menu();		/* the menu was open: it is gone */
		fr_ui_count(&ui);
		CHECK(ui.screen == FR_UI_COUNT && !ui.armed);
		now += GAP;
		CHECK(!fr_ui_key(&ui, &rst, k, now, &act));	/* held from before */
		CHECK(!fr_ui_key(&ui, &rst, FR_KEYS_MANY, now, &act));
		CHECK(!fr_ui_key(&ui, &rst, FR_KEYS_UNREAD, now, &act));
		CHECK(!fr_ui_key(&ui, &rst, k, now, &act));
		CHECK(!fr_ui_key(&ui, &rst, FR_KEYS_NONE, now, &act));
		stop = fr_ui_key(&ui, &rst, k, now, &act);
		CHECK(stop == (k == M1 || k == FR_KEY_8));
		CHECK(act == FR_ACT_NONE && ui.screen == FR_UI_COUNT && !ui.armed);
		CHECK(!fr_ui_key(&ui, &rst, k, now, &act));
	}
}

/* The menu offers an action where its forced plan would start, a keep
 * only of a slot that started or of the running slot, and no switch to the
 * slot a keep is offered for. */
static void test_offers(void)
{
	struct fr_act_plan p;

	base();
	for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
		CHECK(fr_ui_offers(&rst, act) == (act != FR_ACT_SWITCH));
	fr_rec_act(&rst, FR_ACT_SWITCH, true, &p);
	CHECK(p.status == FR_WR_OK);
	rst.slot[1].started = false;
	fr_rec_act(&rst, FR_ACT_KEEP, true, &p);
	CHECK(p.status == FR_WR_OK && !fr_ui_offers(&rst, FR_ACT_KEEP));
	CHECK(fr_ui_offers(&rst, FR_ACT_SWITCH));
	/* a trial start: slot 1 tried and runs, slot 0 trusted */
	base();
	rst.running.slot = 1;
	rst.slot[1].started = false;
	rst.slot[1].log0 = FR_LOG0_PENDING;
	fr_rec_target(&rst);
	CHECK(fr_ui_offers(&rst, FR_ACT_KEEP));
	CHECK(!fr_ui_offers(&rst, FR_ACT_TRY) && !fr_ui_offers(&rst, FR_ACT_SWITCH));
	CHECK(!fr_ui_offers(&rst, FR_ACT_PUT_BACK));
	/* the running slot not known: nothing */
	base();
	rst.running.established = false;
	for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
		CHECK(!fr_ui_offers(&rst, act));
	/* every offer is the forced plan's */
	base();
	for (unsigned v = 0; v < 64u; v++) {
		rst.slot[1].good = (v & 1u) != 0u;
		rst.slot[1].tried = !rst.slot[1].good && (v & 2u) != 0u;
		rst.slot[1].started = rst.slot[1].tried && (v & 4u) != 0u;
		rst.slot[1].bootable = (v & 8u) != 0u;
		rst.sel.index = (v & 16u) ? 0x01u : 0x00u;
		rst.home.moved = (v & 32u) != 0u;
		fr_rec_target(&rst);
		for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++) {
			struct fr_act_plan k;
			bool keep;

			fr_rec_act(&rst, FR_ACT_KEEP, true, &k);
			keep = k.status == FR_WR_OK && (k.target == 0u || rst.slot[1].started);
			fr_rec_act(&rst, act, true, &p);
			CHECK(fr_ui_offers(&rst, act) ==
			      (p.status == FR_WR_OK &&
			       (act != FR_ACT_KEEP || p.target == 0u || rst.slot[1].started) &&
			       (act != FR_ACT_SWITCH || !keep || k.target != p.target)));
		}
	}
}

/* At most three actions are offered at once, whatever the flash and this
 * recovery's writes left: M2 to M4 hold every one, in enum fr_act's order. */
static void test_at_most_three(void)
{
	static const uint8_t index[4] = { 0x00u, 0x01u, 0x02u, 0xFFu };
	static const uint8_t verified[3] = { 0x00u, 0x01u, 0xFFu };
	unsigned most = 0, sets = 0;

	base();
	for (unsigned v = 0; v < 1u << 16; v++) {
		for (unsigned k = 0; k < 2u; k++) {
			struct fr_slot_info *s = &rst.slot[k];
			const unsigned f = v >> (5u * k);

			s->good = (f & 1u) != 0u;
			s->tried = (f & 2u) != 0u;
			s->started = (f & 4u) != 0u;
			s->bootable = (f & 8u) != 0u;
			s->has_front = (f & 16u) != 0u;
		}
		rst.home.moved = (v >> 10 & 1u) != 0u;
		rst.home.spoiled = (v >> 11 & 1u) != 0u;
		rst.home.other_failed = (v >> 12 & 1u) != 0u;
		rst.home.unsettled = (v >> 13 & 1u) != 0u;
		rst.home.trial = (v >> 14 & 1u) != 0u;
		rst.running.slot = (uint8_t)(v >> 15 & 1u);
		for (unsigned i = 0; i < 12u; i++) {
			unsigned n = 0, set = 0;

			rst.sel.index = index[i / 3u];
			rst.sel.verified = verified[i % 3u];
			for (uint8_t act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
				if (fr_ui_offers(&rst, act)) {
					set |= 1u << act;
					n++;
					if (n < 4u && fr_ui_act(&rst, n) != act)
						n = 99;
				}
			if (n > most)
				most = n;
			if (n < 3u && fr_ui_act(&rst, n + 1u) != FR_ACT_NONE)
				most = 99;
			sets |= 1u << (set >> 1);
		}
	}
	CHECK(most == 3u);
	/* each action is in some set: the loop reached them all */
	for (unsigned act = 0; act < 4u; act++) {
		bool seen = false;

		for (unsigned set = 0; set < 16u; set++)
			seen |= (sets >> set & 1u) != 0u && (set >> act & 1u) != 0u;
		CHECK(seen);
	}
	base();
}

/* After a trial start that came up, the keep is the way to make that slot
 * the boot slot: no key stands for the switch, and one does where no keep
 * is offered. */
static void test_no_switch_with_keep(void)
{
	base();
	CHECK(fr_ui_act(&rst, 1) == FR_ACT_TRY && fr_ui_act(&rst, 2) == FR_ACT_KEEP &&
	      fr_ui_act(&rst, 3) == FR_ACT_PUT_BACK);
	CHECK(to_hold(FR_ACT_KEEP) == M3);
	base_for(FR_ACT_SWITCH);
	CHECK(fr_ui_act(&rst, 1) == FR_ACT_TRY && fr_ui_act(&rst, 2) == FR_ACT_SWITCH &&
	      fr_ui_act(&rst, 3) == FR_ACT_PUT_BACK);
	CHECK(to_hold(FR_ACT_SWITCH) == M3);
}

/* The OP-1F (S-18.030): M1 to M4 are the same keys; 8 (Back) is 0x14, and
 * the OP-XY's 0x15 is no key of the menu there. fr_ui_reset() keeps the
 * device. */
static void test_op1f_keys(void)
{
	base();
	ui.dev = &fr_dev_op1f;
	fr_ui_reset(&ui);
	CHECK(ui.dev == &fr_dev_op1f);
	to_menu();
	CHECK(!rd(0x15u, NULL));		/* the OP-XY's Back: nothing here */
	CHECK(ui.screen == FR_UI_SLOTS);
	CHECK(!rd(FR_KEYS_NONE, NULL));
	CHECK(!rd(0x14u, NULL));
	CHECK(ui.screen == FR_UI_MAIN);
	/* 0x14 ends a hold and stops a countdown */
	to_hold(FR_ACT_KEEP);
	CHECK(!rd(0x14u, NULL));
	CHECK(ui.screen == FR_UI_SLOTS);
	for (unsigned i = 0; i < 2u; i++) {
		uint8_t act;

		fr_ui_count(&ui);
		CHECK(ui.dev == &fr_dev_op1f);
		CHECK(!fr_ui_key(&ui, &rst, FR_KEYS_NONE, now, &act));
		CHECK(fr_ui_key(&ui, &rst, i != 0u ? 0x15u : 0x14u, now, &act) == (i == 0u));
	}
	/* and on the OP-XY 0x14 is no Back */
	base();
	ui.dev = &fr_dev_opxy;
	to_menu();
	CHECK(!rd(0x14u, NULL));
	CHECK(ui.screen == FR_UI_SLOTS);
	CHECK(fr_dev_opxy.key_back == FR_KEY_8);
	ui.dev = NULL;
}

int main(void)
{
	RUN(test_gate_entry);
	RUN(test_gate_screens);
	RUN(test_hold);
	RUN(test_hold_broken);
	RUN(test_offers_change);
	RUN(test_countdown);
	RUN(test_offers);
	RUN(test_at_most_three);
	RUN(test_no_switch_with_keep);
	RUN(test_op1f_keys);
	return check_summary("test_front_recui");
}
