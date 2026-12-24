/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15 settings' defaults, grays and their record's fields.
 * Requirements: S-15.172 (the defaults), S-15.173 (the scheme and the
 * grays), S-15.210 and S-15.211 (the power settings' defaults), S-15.212
 * (the font), S-15.220 and S-02.118 (the text size), S-15.221 and S-02.119
 * (the row spacing), S-15.223 and S-02.120 (the navigation style), S-02.116
 * (the look in the record).
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "waffle/ui/console.h"
#include "waffle/ui/settings.h"
#include "s14_check.h"
#define S15V_GRAY
#include "vectors/s15_vectors.h"

/* S-15.172: the defaults a start without saved settings takes; S-15.173:
 * the scheme's by device, Amber for the OP-1F alone */
static void test_defaults(void)
{
	struct s15_settings s = { true, UI_SCHEME_NIGHT, false, true, false, true, true, 30u, 0u, true,
				  UI_NAV_UNFOLD };

	s15_settings_defaults(&s, &wb_device_opxy);
	CHECK(!s.dev_mode && s.scheme == UI_SCHEME_MONO && s.mtp_macos && !s.start_menu &&
	      s.host_link, "S-15.172 defaults");
	CHECK(!s.power_confirm && s.auto_off == 0u, "S-15.210, S-15.211 defaults: off");
	CHECK(s.text_size == UI_SIZE_LARGE, "S-15.220 default: Large");
	CHECK(s.compact, "S-15.221 default: the row spacing Compact");
	CHECK(s.nav == UI_NAV_TABS, "S-15.223 default: Tabs");
	s15_settings_defaults(&s, &wb_device_op1f);
	CHECK(!s.dev_mode && s.scheme == UI_SCHEME_AMBER && s.mtp_macos && !s.start_menu &&
	      s.host_link, "S-15.173 the OP-1F's default: Amber");
	s15_settings_defaults(&s, NULL);
	CHECK(s.scheme == UI_SCHEME_MONO, "S-15.173 no device: Mono");
	CHECK(!s15_color_default(&wb_device_opxy) && s15_color_default(&wb_device_op1f),
	      "S-15.173 by device");
	CHECK(s15_scheme_default(&wb_device_opxy) == UI_SCHEME_MONO &&
	      s15_scheme_default(&wb_device_op1f) == UI_SCHEME_AMBER, "S-15.173 scheme by device");
	for (unsigned k = 0; k < 256u; k++)
		CHECK(s15_scheme_gray(k) == (k == UI_SCHEME_MONO), "S-15.173 gray for Mono alone");
}

/* S-02.116: a record's color bit and scheme field give the scheme. An old
 * record (field 0) reads as Amber with the color bit, Mono without; every
 * scheme goes into a record and comes back; the color bit a record keeps
 * is off for Mono alone; out of range is Amber. */
static void test_store(void)
{
	struct s02_store st;
	struct s15_settings s, back;

	s02_store_defaults(&st);
	st.color = false;
	s15_settings_of_store(&s, &st);
	CHECK(s.scheme == UI_SCHEME_MONO, "old record, color off");
	st.color = true;
	s15_settings_of_store(&s, &st);
	CHECK(s.scheme == UI_SCHEME_AMBER, "old record, color on");
	for (unsigned c = 0; c < 2u; c++) {
		st.color = c != 0u;
		st.scheme = S02_STORE_SCHEME_PAPER;
		s15_settings_of_store(&s, &st);
		CHECK(s.scheme == UI_SCHEME_PAPER, "Paper, whatever the color bit");
		st.scheme = S02_STORE_SCHEME_NIGHT;
		s15_settings_of_store(&s, &st);
		CHECK(s.scheme == UI_SCHEME_NIGHT, "Night, whatever the color bit");
		st.scheme = 3u;
		s15_settings_of_store(&s, &st);
		CHECK(s.scheme == (c != 0u ? UI_SCHEME_AMBER : UI_SCHEME_MONO), "field 3: the bit's");
	}

	/* S-02.118: the text size, out of range as Normal */
	s15_settings_defaults(&s, &wb_device_opxy);
	for (unsigned k = 0; k < 4u; k++) {
		s02_store_defaults(&st);
		s.text_size = (uint8_t)k;
		s15_settings_to_store(&s, &st);
		s15_settings_of_store(&back, &st);
		CHECK(back.text_size == (k < UI_SIZE_COUNT ? k : UI_SIZE_NORMAL), "size %u", k);
	}
	st.size = S02_STORE_SIZE_LARGE;
	s15_settings_of_store(&back, &st);
	CHECK(back.text_size == UI_SIZE_LARGE, "a record's Large");
	st.size = 3u;
	s15_settings_of_store(&back, &st);
	CHECK(back.text_size == UI_SIZE_NORMAL, "a record's 3: Normal");

	/* S-02.119: the row spacing */
	for (unsigned k = 0; k < 2u; k++) {
		s02_store_defaults(&st);
		s.compact = k != 0u;
		s15_settings_to_store(&s, &st);
		CHECK(st.compact == (k != 0u), "compact %u to the record", k);
		s15_settings_of_store(&back, &st);
		CHECK(back.compact == (k != 0u), "compact %u back", k);
	}

	/* S-02.120: the navigation style, out of range as Tabs */
	for (unsigned k = 0; k <= UI_NAV_COUNT; k++) {
		s02_store_defaults(&st);
		s.nav = (uint8_t)k;
		s15_settings_to_store(&s, &st);
		s15_settings_of_store(&back, &st);
		CHECK(back.nav == (k < UI_NAV_COUNT ? k : UI_NAV_TABS), "navigation %u", k);
	}
	s.nav = UI_NAV_TABS;
	st.nav = 9u;
	s15_settings_of_store(&back, &st);
	CHECK(back.nav == UI_NAV_TABS, "a record's 9: Tabs");

	s15_settings_defaults(&s, &wb_device_opxy);
	s.dev_mode = true;
	s.auto_off = 15u;
	for (unsigned k = 0; k < UI_SCHEME_COUNT; k++) {
		s02_store_defaults(&st);
		s.scheme = (uint8_t)k;
		s15_settings_to_store(&s, &st);
		CHECK(st.color == (k != UI_SCHEME_MONO), "color bit %u", k);
		s15_settings_of_store(&back, &st);
		CHECK(back.scheme == k && back.dev_mode && back.auto_off == 15u, "round trip %u", k);
		/* the record's bytes as well */
		{
			uint8_t b[S02_PAGE_SIZE];
			struct s02_store out;
			const size_t n = s02_store_encode(&st, 5u, b, sizeof b);

			CHECK(n != 0u && s02_store_decode(b, n, 5u, &out), "encoded");
			s15_settings_of_store(&back, &out);
			CHECK(back.scheme == k, "through the bytes %u", k);
		}
	}
	s.scheme = 99u;
	s15_settings_to_store(&s, &st);
	s15_settings_of_store(&back, &st);
	CHECK(back.scheme == UI_SCHEME_AMBER, "out of range");
	/* S-15.220, S-15.221: no record gives Large and Compact, and a save of
	 * the defaults keeps them, through the record's bytes */
	s02_store_defaults(&st);
	s15_settings_of_store(&back, &st);
	CHECK(back.text_size == UI_SIZE_LARGE && back.compact, "no record: Large, Compact");
	s15_settings_defaults(&s, &wb_device_opxy);
	s02_store_defaults(&st);
	s15_settings_to_store(&s, &st);
	{
		uint8_t b[S02_PAGE_SIZE];
		struct s02_store out;
		const size_t n = s02_store_encode(&st, 5u, b, sizeof b);

		CHECK(n == S02_STORE_WRITTEN + 1u && s02_store_decode(b, n, 5u, &out), "defaults: byte 1");
		s15_settings_of_store(&back, &out);
		CHECK(back.text_size == UI_SIZE_LARGE && back.compact, "defaults saved: Large, Compact");
	}
}

static void test_gray(void)
{
	for (size_t i = 0; i < S15V_N(s15v_gray); i++)
		CHECK(s15_gray(s15v_gray[i].color) == s15v_gray[i].gray,
		      "S-15.173 gray of %s", s15v_gray[i].name);
	for (uint32_t c = 0; c <= 0xffffu; c++) {
		uint16_t g = s15_gray((uint16_t)c);

		if (g >> 11 != (g & 0x1fu) || g >> 11 != ((g >> 5) & 0x3fu) >> 1) {
			CHECK(false, "S-15.173 0x%04x not drawn gray", (unsigned)c);
			break;
		}
	}
}

int main(void)
{
	test_defaults();
	test_store();
	test_gray();
	return check_done("test_s15_settings");
}
