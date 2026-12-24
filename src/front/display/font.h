/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The front's own copies of two of the boot menu's smooth faces, generated
 * into display/font.c by tools/gray2c.py --front: the Large text's body and
 * bold small (waffle/ui/fonts.h, whose tables they equal).
 */
#ifndef FRONT_DISPLAY_FONT_H
#define FRONT_DISPLAY_FONT_H

#include <stdint.h>

#define FR_GLYPH_FIRST 0x20u	/* printable ASCII, 0x20..0x7E */
#define FR_GLYPH_COUNT 95u

/* A glyph: its advance, and the tight box of its ink, x from the pen and
 * y of its top row from the baseline. Its pixels are w * h 4-bit coverages
 * from bits[off], row by row, two to a byte, the left one high. */
struct fr_glyph {
	uint16_t off;
	uint8_t adv;
	uint8_t w, h;
	int8_t x, y;
};

/* A face: its line box is height rows, the baseline base rows below its
 * top; cap is the height of H. */
struct fr_font {
	const struct fr_glyph *glyph;
	const uint8_t *bits;
	uint8_t height, base, cap;
};

extern const struct fr_font fr_font_body;	/* Medium 18 px */
extern const struct fr_font fr_font_small;	/* Bold 16 px */

#endif /* FRONT_DISPLAY_FONT_H */
