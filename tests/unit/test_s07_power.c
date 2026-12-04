/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-07.089, S-07.090: the power settings on the PSoC link. After every
 * greeting, once the store's values are known, an empty 0xA0 reads the
 * PSoC's; an answer that differs is set to the store's, one that matches
 * gets nothing. The first read unanswered within 100 ms, without blocking:
 * not supported, nothing more sent. A change is a 2-byte set once
 * supported; a long job's outermost begin and end send the pause and the
 * resume, nested pairs nothing more. 3- and 4-byte answers; a short one, or
 * one that differs from the last set, logged. Nothing on a raw link, inside
 * a greeting sequence or without power-settings.
 */
#include "s07_test.h"

#define ID_GREET 0x05u
#define ID_GREET_OK 0x06u
#define ID_POWER_QUERY 0x30u
#define ID_SUBSCRIBE 0x43u
#define ID_POWER_SET 0xA0u
#define ID_POWER_SETTINGS 0xA1u

/* The PSoC's answers to 0xA0: none, {c m r}, {c m p r}, or a short one */
enum { P_SILENT, P_THREE, P_FOUR, P_SHORT };

static bool answer_greet;
static int psoc_mode;
static uint8_t psoc_c, psoc_m, psoc_p;
static bool psoc_lie;			/* answer c 0 m 0 whatever was set */
static unsigned n_log, n_common;
static uint32_t log_a, log_b;

/* The PSoC application: 0x06 {40} to each 0x05 while answer_greet, and
 * 0xA1 to each 0xA0 as psoc_mode says, keeping what a set gives. */
static void psoc_answers(const struct t_rig *r, const struct t_item *it)
{
	static const uint8_t ok[1] = { 0x40 };
	uint8_t a[4];

	(void)r;
	if (it->raw)
		return;
	if (answer_greet && it->id == ID_GREET)
		t_rig_from_psoc(it->t + 1000u, s06_swap_route(it->route), ID_GREET_OK, ok, 1);
	if (it->id != ID_POWER_SET || psoc_mode == P_SILENT)
		return;
	if (it->len >= 2u) {
		psoc_c = it->d[0];
		psoc_m = it->d[1];
	}
	if (it->len >= 3u)
		psoc_p = it->d[2];
	a[0] = psoc_lie ? 0u : psoc_c;
	a[1] = psoc_lie ? 0u : psoc_m;
	if (psoc_mode == P_FOUR) {
		a[2] = psoc_p;
		a[3] = 0x01u;			/* a reset cause, ignored */
	} else {
		a[2] = 0x01u;
	}
	t_rig_from_psoc(it->t + 1000u, 0x41, ID_POWER_SETTINGS, a,
			psoc_mode == P_FOUR ? 4u : psoc_mode == P_THREE ? 3u : 1u);
}

static void t_log(void *ctx, int event, uint32_t a, uint32_t b)
{
	(void)ctx;
	if (event == S07_LOG_POWER_SETTINGS) {
		n_log++;
		log_a = a;
		log_b = b;
	}
}

static void t_common(void *ctx, const struct s06_frame *f)
{
	(void)ctx;
	(void)f;
	n_common++;
}

static void setup_dev(const struct wb_device *dev, int mode)
{
	t_rig_init_dev(S06_MS(60000), dev);
	rig.on_item = psoc_answers;
	rig.ops.log = t_log;
	rig.ops.common = t_common;
	answer_greet = true;
	psoc_mode = mode;
	psoc_c = psoc_m = psoc_p = 0u;
	psoc_lie = false;
	n_log = n_common = 0;
}

static void setup(int mode)
{
	setup_dev(&wb_device_opxy, mode);
}

/* The answers arrived and handled, and any they called for. */
static void settle(void)
{
	for (int i = 0; i < 3; i++) {
		s07_sleep(&rig.psoc, S06_MS(5));
		CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	}
}

/* The 0xA0s from `from`: their count, and the k-th's payload */
static size_t count_a0(size_t from)
{
	size_t n = 0;

	for (size_t i = from; i < rig.nitems; i++)
		n += !rig.item[i].raw && rig.item[i].id == ID_POWER_SET;
	return n;
}

static const struct t_item *nth_a0(size_t from, size_t k)
{
	for (size_t i = from; i < rig.nitems; i++)
		if (!rig.item[i].raw && rig.item[i].id == ID_POWER_SET && k-- == 0u)
			return &rig.item[i];
	return NULL;
}

static bool a0_is(size_t from, size_t k, size_t len, uint8_t c, uint8_t m, uint8_t p)
{
	const struct t_item *it = nth_a0(from, k);

	return it != NULL && it->len == len && (len < 1u || it->d[0] == c) &&
	       (len < 2u || it->d[1] == m) && (len < 3u || it->d[2] == p);
}

static size_t first_id(size_t from, uint8_t id)
{
	for (size_t i = from; i < rig.nitems; i++)
		if (!rig.item[i].raw && rig.item[i].id == id)
			return i;
	return rig.nitems;
}

/* A started link, supported, the store's values set on the PSoC. */
static void held(int mode, bool c, uint8_t m)
{
	setup(mode);
	s07_power_settings(&rig.psoc, c, m);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	s07_subscribe(&rig.psoc);
	settle();
	CHECK(s07_power_supported(&rig.psoc));
}

static void test_read(void)
{
	size_t at;
	uint32_t t0;

	t_case = "not known: nothing";
	setup(P_THREE);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	settle();
	CHECK_EQ(count_a0(0), 0u);

	t_case = "read after the greeting, then the store's values set";
	setup(P_THREE);
	s07_power_settings(&rig.psoc, true, 15u);
	CHECK_EQ(rig.nitems, 0u);
	t0 = rig.sim.now;
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	CHECK(rig.sim.now - t0 < S06_MS(100));		/* the answer is not waited for */
	CHECK(a0_is(0, 0, 0u, 0, 0, 0));
	CHECK(first_id(0, ID_GREET) < first_id(0, ID_POWER_SET));
	CHECK(first_id(0, ID_POWER_SET) < first_id(0, ID_POWER_QUERY));
	settle();
	CHECK_EQ(count_a0(0), 2u);
	CHECK(a0_is(0, 1, 2u, 1u, 15u, 0));
	CHECK(s07_power_supported(&rig.psoc));
	CHECK_EQ(n_log, 0u);
	CHECK_EQ(n_common, 0u);

	t_case = "a later change: a 2-byte set";
	at = rig.nitems;
	s07_power_settings(&rig.psoc, false, 60u);
	CHECK_EQ(count_a0(at), 1u);
	CHECK(a0_is(at, 0, 2u, 0u, 60u, 0));
	settle();
	CHECK_EQ(n_log, 0u);

	t_case = "a re-greeting in held mode: read once after its 0x06; the same: nothing more";
	s07_subscribe(&rig.psoc);
	at = rig.nitems;
	t_rig_from_psoc(rig.sim.now, 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	settle();
	CHECK_EQ(count_a0(at), 1u);
	CHECK(a0_is(at, 0, 0u, 0, 0, 0));
	CHECK(first_id(at, ID_SUBSCRIBE) < first_id(at, ID_POWER_SET));
	CHECK(first_id(at, ID_GREET_OK) < first_id(at, ID_POWER_SET));

	t_case = "a re-greeting after the PSoC lost them: set again";
	psoc_c = psoc_m = 0u;
	at = rig.nitems;
	t_rig_from_psoc(rig.sim.now, 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	settle();
	CHECK_EQ(count_a0(at), 2u);
	CHECK(a0_is(at, 1, 2u, 0u, 60u, 0));

	t_case = "the PSoC greets first, during the start-up";
	setup(P_FOUR);
	answer_greet = false;
	psoc_c = 1u;
	psoc_m = 10u;
	s07_power_settings(&rig.psoc, true, 10u);
	t_rig_from_psoc(S06_MS(5), 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	settle();
	CHECK_EQ(count_a0(0), 1u);			/* the same: no set */
	CHECK(first_id(0, ID_GREET_OK) < first_id(0, ID_POWER_SET));
	CHECK(s07_power_supported(&rig.psoc));
}

static void test_unsupported(void)
{
	size_t at;

	t_case = "no answer within 100 ms: not supported, nothing more";
	setup(P_SILENT);
	s07_power_settings(&rig.psoc, true, 5u);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	s07_subscribe(&rig.psoc);
	CHECK_EQ(count_a0(0), 1u);
	s07_sleep(&rig.psoc, S06_MS(50));
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK(!s07_power_supported(&rig.psoc));
	CHECK_EQ(n_log, 0u);
	s07_sleep(&rig.psoc, S06_MS(60));
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK_EQ(n_log, 1u);
	CHECK_EQ(log_a, 0x20000u);
	CHECK_EQ(rig.psoc.power_support, S07_POWER_NOT_SUPPORTED);
	at = rig.nitems;
	s07_power_settings(&rig.psoc, false, 30u);
	s07_power_pause(&rig.psoc, true);
	s07_power_pause(&rig.psoc, false);
	t_rig_from_psoc(rig.sim.now, 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	settle();
	CHECK_EQ(count_a0(at), 0u);
	CHECK(!s07_power_supported(&rig.psoc));

	t_case = "OP-1F: no power-settings, nothing";
	setup_dev(&wb_device_op1f, P_THREE);
	s07_power_settings(&rig.psoc, true, 15u);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	s07_power_settings(&rig.psoc, true, 30u);
	s07_power_pause(&rig.psoc, true);
	settle();
	CHECK_EQ(count_a0(0), 0u);
	CHECK(!s07_power_supported(&rig.psoc));
}

static void test_resume(void)
{
	size_t at;

	t_case = "the front's greeting: read once the values are given";
	setup(P_THREE);
	s07_resume(&rig.psoc, true, true, S07_POWER_ON, NULL, 0u);
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK_EQ(rig.nitems, 0u);
	s07_power_settings(&rig.psoc, false, 5u);
	CHECK(a0_is(0, 0, 0u, 0, 0, 0));
	settle();
	CHECK(a0_is(0, 1, 2u, 0u, 5u, 0));

	t_case = "the front left it ungreeted: on the next greeting";
	setup(P_THREE);
	answer_greet = false;
	s07_resume(&rig.psoc, false, false, 0u, NULL, 0u);
	s07_power_settings(&rig.psoc, false, 5u);
	CHECK_EQ(rig.nitems, 0u);
	t_rig_from_psoc(rig.sim.now, 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK(a0_is(0, 0, 0u, 0, 0, 0));

	t_case = "the bridge's leave: read after the subscription; nothing while raw";
	held(P_THREE, true, 10u);
	CHECK_EQ(s07_bridge_enter(&rig.psoc, true), S07_OK);
	at = rig.nitems;
	s07_power_settings(&rig.psoc, true, 15u);
	s07_power_pause(&rig.psoc, true);
	CHECK_EQ(rig.nitems, at);
	{
		bool greeted = false;

		CHECK_EQ(s07_bridge_leave(&rig.psoc, &greeted), S07_OK);
		CHECK(greeted);
	}
	CHECK(a0_is(at, 0, 0u, 0, 0, 0));
	CHECK(first_id(at, ID_SUBSCRIBE) < first_id(at, ID_POWER_SET));
	settle();
	CHECK(a0_is(at, 1, 3u, 1u, 15u, 1u));		/* the pause the raw link held back */
}

static void test_pause(void)
{
	size_t at;

	t_case = "a job: paused at its begin, resumed at its end; nested pairs nothing more";
	held(P_FOUR, true, 30u);
	at = rig.nitems;
	s07_power_pause(&rig.psoc, true);
	CHECK_EQ(count_a0(at), 1u);
	CHECK(a0_is(at, 0, 3u, 1u, 30u, 1u));
	s07_power_pause(&rig.psoc, true);		/* nested */
	s07_power_pause(&rig.psoc, false);
	CHECK_EQ(count_a0(at), 1u);
	settle();
	CHECK_EQ(psoc_p, 1u);
	CHECK_EQ(n_log, 0u);
	s07_power_pause(&rig.psoc, false);		/* the outermost end */
	CHECK_EQ(count_a0(at), 2u);
	CHECK(a0_is(at, 1, 3u, 1u, 30u, 0u));
	settle();
	CHECK_EQ(psoc_p, 0u);
	CHECK_EQ(n_log, 0u);
	at = rig.nitems;
	s07_power_pause(&rig.psoc, false);		/* an end too many: nothing */
	CHECK_EQ(count_a0(at), 0u);

	t_case = "a change during a job leaves p as is";
	s07_power_pause(&rig.psoc, true);
	at = rig.nitems;
	s07_power_settings(&rig.psoc, true, 60u);
	CHECK(a0_is(at, 0, 2u, 1u, 60u, 0));
	settle();
	CHECK_EQ(psoc_p, 1u);
	CHECK_EQ(n_log, 0u);

	t_case = "a re-greeting during a job: the pause again after the read";
	psoc_p = 0u;				/* a PSoC reset clears it */
	at = rig.nitems;
	t_rig_from_psoc(rig.sim.now, 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	settle();
	CHECK(a0_is(at, 0, 0u, 0, 0, 0));
	CHECK(a0_is(at, 1, 3u, 1u, 60u, 1u));
	CHECK_EQ(psoc_p, 1u);
	s07_power_pause(&rig.psoc, false);
	settle();
	CHECK_EQ(psoc_p, 0u);

	t_case = "a 4-byte read showing a pause no job holds: resumed";
	psoc_p = 1u;
	at = rig.nitems;
	t_rig_from_psoc(rig.sim.now, 0x41, ID_GREET, (const uint8_t[]){ 0x01, 0x04 }, 2);
	settle();
	CHECK(a0_is(at, 1, 3u, 1u, 60u, 0u));
	CHECK_EQ(psoc_p, 0u);

	t_case = "a job begun before support is known: the pause after the read";
	setup(P_THREE);
	psoc_c = 1u;
	psoc_m = 5u;
	s07_power_settings(&rig.psoc, true, 5u);
	s07_power_pause(&rig.psoc, true);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	CHECK_EQ(count_a0(0), 1u);			/* the read alone */
	settle();
	CHECK_EQ(count_a0(0), 2u);
	CHECK(a0_is(0, 1, 3u, 1u, 5u, 1u));
	s07_power_pause(&rig.psoc, false);
	CHECK(a0_is(0, 2, 3u, 1u, 5u, 0u));
	settle();
	CHECK_EQ(n_log, 0u);

	t_case = "a job before support is known on a silent PSoC: nothing";
	setup(P_SILENT);
	s07_power_settings(&rig.psoc, true, 5u);
	s07_power_pause(&rig.psoc, true);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	s07_sleep(&rig.psoc, S06_MS(150));
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	s07_power_pause(&rig.psoc, false);
	CHECK_EQ(count_a0(0), 1u);
}

static void test_answer(void)
{
	t_case = "0xA1 differing from the last set: logged";
	held(P_THREE, true, 15u);
	psoc_lie = true;
	s07_power_settings(&rig.psoc, true, 15u);
	settle();
	CHECK_EQ(n_log, 1u);
	CHECK_EQ(log_a, 0x0000u);
	CHECK_EQ(log_b, 0x010Fu);
	CHECK_EQ(n_common, 0u);

	t_case = "4 bytes: p checked against the last pause sent";
	held(P_FOUR, false, 10u);
	s07_power_pause(&rig.psoc, true);
	psoc_mode = P_SILENT;
	settle();
	t_rig_from_psoc(rig.sim.now, 0x41, ID_POWER_SETTINGS,
			(const uint8_t[]){ 0x00, 0x0A, 0x00, 0x00 }, 4);
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK_EQ(n_log, 1u);
	CHECK_EQ(log_a, 0x000Au);
	CHECK_EQ(log_b, 0x1000Au);

	t_case = "an answer under 3 bytes: logged, and support not taken from it";
	setup(P_SHORT);
	s07_power_settings(&rig.psoc, false, 10u);
	CHECK_EQ(s07_open(&rig.psoc), S07_OK);
	settle();
	CHECK_EQ(n_log, 1u);
	CHECK_EQ(log_a, 0x10000u);
	CHECK(!s07_power_supported(&rig.psoc));
	CHECK_EQ(count_a0(0), 1u);

	t_case = "an older set's answer while a newer waits: not checked";
	held(P_THREE, false, 5u);
	psoc_mode = P_SILENT;
	s07_power_settings(&rig.psoc, false, 10u);
	s07_power_settings(&rig.psoc, false, 15u);
	t_rig_from_psoc(rig.sim.now, 0x41, ID_POWER_SETTINGS, (const uint8_t[]){ 0x00, 0x0A, 0x01 }, 3);
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK_EQ(n_log, 0u);
	t_rig_from_psoc(rig.sim.now, 0x41, ID_POWER_SETTINGS, (const uint8_t[]){ 0x00, 0x0F, 0x01 }, 3);
	CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	CHECK_EQ(n_log, 0u);
}

int main(void)
{
	test_read();
	test_unsupported();
	test_resume();
	test_pause();
	test_answer();
	return t_finish("test_s07_power");
}
