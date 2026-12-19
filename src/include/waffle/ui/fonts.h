/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The smooth faces' glyph data (src/core/display/font_inter.c, written by
 * tools/gray2c.py), for the drawing layer (waffle/ui/gfx.h) and its tests.
 */
#ifndef WAFFLE_UI_FONTS_H
#define WAFFLE_UI_FONTS_H

#include <stdint.h>

#define UI_GLYPH_FIRST 0x20u
#define UI_GLYPH_COUNT 95u   /* 0x20..0x7E */

/* A glyph: its advance, and the tight box of its ink, x from the pen and
 * y of its top row from the baseline (negative above it). Its pixels are
 * w * h 4-bit coverages from bits[off], row by row, two to a byte, the
 * left one in the high nibble. */
struct ui_glyph {
	uint16_t off;
	uint8_t adv;
	uint8_t w, h;
	int8_t x, y;
};

/* A face: its glyphs, and its line box: height rows, the baseline base
 * rows below the box's top; cap is the height of H. */
struct ui_gray_font {
	const struct ui_glyph *glyph;
	const uint8_t *bits;
	uint8_t height, base, cap;
};

extern const struct ui_gray_font ui_inter_body;       /* Medium 16 px */
extern const struct ui_gray_font ui_inter_body_bold;  /* Bold 16 px */
extern const struct ui_gray_font ui_inter_small;      /* Regular 14 px */
extern const struct ui_gray_font ui_inter_small_bold; /* Bold 14 px */
extern const struct ui_gray_font ui_inter_title;      /* Bold 18 px */
/* The Small text size's faces, and the Large size's own (its bold body is
 * Bold 18, its bold small Bold 16) */
extern const struct ui_gray_font ui_inter_s_body;       /* Medium 15 px */
extern const struct ui_gray_font ui_inter_s_body_bold;  /* Bold 15 px */
extern const struct ui_gray_font ui_inter_s_small;      /* Regular 13 px */
extern const struct ui_gray_font ui_inter_s_small_bold; /* Bold 13 px */
extern const struct ui_gray_font ui_inter_s_title;      /* Bold 17 px */
extern const struct ui_gray_font ui_inter_l_body;       /* Medium 18 px */
extern const struct ui_gray_font ui_inter_l_small;      /* Regular 16 px */
extern const struct ui_gray_font ui_inter_l_title;      /* Bold 20 px */
/* Inter's copyright notice and license (OFL-1.1), a line each, NULL after
 * the last: every copy of the image carries them (S-12.017's notices). */
extern const char *const ui_inter_license[];

#endif /* WAFFLE_UI_FONTS_H */
