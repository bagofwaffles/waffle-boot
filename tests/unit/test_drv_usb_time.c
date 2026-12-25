/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Tests for the clock behind TinyUSB's timeouts (src/drivers/bf70x/usb_time.c):
 * the ms time of S-13a.031, cut to 32 bits, and 0 before a clock is given.
 */
#include "support/check.h"
#include "support/fake_core.h"
#include "support/fake_mmr.h"

#include "waffle/drivers/bf70x/timer.h"
#include "waffle/drivers/bf70x/usb.h"

#include "tusb.h"

static const struct wb_time cclk400 = { 400u };
static const struct wb_time cclk200 = { 200u };

int main(void)
{
	static const struct {
		uint64_t cycles;
		uint32_t ms;
	} v[] = {
		{ 0, 0 },
		{ 399999, 0 },
		{ 400000, 1 },
		{ 400000ull * 0xFFFFFFFFull, 0xFFFFFFFFu },
		{ 400000ull << 32, 0 },		/* it wraps */
		{ (400000ull << 32) + 800000u, 2 },
	};
	unsigned i;

	fake_mmr_reset();
	fake_core_reset();
	fake_core_set_cycle_step(0);
	fake_core_set_cycles(800000);
	CHECK(tusb_time_millis_api() == 0);

	wb_usb_set_clock(&cclk400);
	for (i = 0; i < ARRAY_LEN(v); i++) {
		fake_core_set_cycles(v[i].cycles);
		CHECK(tusb_time_millis_api() == v[i].ms);
	}
	fake_core_set_cycles(800000);
	wb_usb_set_clock(&cclk200);
	CHECK(tusb_time_millis_api() == 4);
	wb_usb_set_clock(NULL);
	CHECK(tusb_time_millis_api() == 0);
	CHECK(fake_mmr_count() == 0);		/* the core's counter alone */
	return check_summary("test_drv_usb_time");
}
