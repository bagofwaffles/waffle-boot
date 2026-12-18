/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-07.091 knob turns (knobs.json) through the link: 0x45 {e hi lo} counted
 * per knob, the device's sign and counts per step applied at the take, the
 * rest kept, the totals held within the limit; any other 0x45 ignored
 * (S-07.075); nothing sent in answer.
 */
#include "s07_test.h"
#include "vectors/s07_vectors.h"

static struct wb_device knob_dev;

/* The case's device, or the OP-XY with the case's knob profile. */
static const struct wb_device *case_device(const struct s07v_knob_case *c)
{
	if (c->device == 1)
		return &wb_device_op1f;
	if (c->device == 0)
		return &wb_device_opxy;
	knob_dev = wb_device_opxy;
	knob_dev.knobs.count = (uint8_t)c->count;
	knob_dev.knobs.sign = (int8_t)c->sign;
	knob_dev.knobs.counts_per_step = (uint8_t)c->per_step;
	return &knob_dev;
}

static void test_vectors(void)
{
	for (size_t i = 0; i < s07v_knob_cases_count; i++) {
		const struct s07v_knob_case *c = &s07v_knob_cases[i];
		const struct wb_device *dev = case_device(c);

		t_case = c->name;
		CHECK_EQ(dev->knobs.count, c->count);
		CHECK_EQ(dev->knobs.sign, c->sign);
		CHECK_EQ(dev->knobs.counts_per_step, c->per_step);
		t_rig_init_dev(S06_MS(10000), dev);
		for (int j = 0; j < c->n; j++) {
			const struct s07v_knob_op *o = &s07v_knob_ops[c->first + j];

			if (o->take) {
				CHECK_EQ(s07_knob_take(&rig.psoc, o->knob), o->steps);
				continue;
			}
			t_rig_from_psoc(rig.sim.now, 0x41, 0x45, o->p, o->len);
			CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
		}
		CHECK_EQ(rig.nitems, 0);	/* nothing sent in answer */
		CHECK_EQ(rig.nkev, 0);		/* no key event */
	}
}

/* The totals stay within the limit however many reports arrive. */
static void test_limit(void)
{
	static const uint8_t up[3] = { 0x01, 0x7F, 0xFF }, down[3] = { 0x01, 0x80, 0x00 };

	t_case = "limit";
	CHECK_EQ(S07_KNOB_LIMIT, S07V_KNOB_LIMIT);
	t_rig_init(S06_MS(10000));
	for (int i = 0; i < 100; i++) {
		t_rig_from_psoc(rig.sim.now, 0x41, 0x45, up, sizeof up);
		CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	}
	CHECK_EQ(rig.psoc.knob[0], S07_KNOB_LIMIT);
	for (int i = 0; i < 100; i++) {
		t_rig_from_psoc(rig.sim.now, 0x41, 0x45, down, sizeof down);
		CHECK_EQ(s07_poll(&rig.psoc), S07_OK);
	}
	/* whole steps of the device's counts, the rest kept */
	CHECK_EQ(s07_knob_take(&rig.psoc, 1),
		 -S07_KNOB_LIMIT / (int)rig.psoc.dev->knobs.counts_per_step);
	CHECK_EQ(s07_knob_take(&rig.psoc, 1), 0);
	CHECK_EQ(rig.psoc.knob[0], -S07_KNOB_LIMIT % (int)rig.psoc.dev->knobs.counts_per_step);
}

int main(void)
{
	test_vectors();
	test_limit();
	return t_finish("test_s07_knobs");
}
