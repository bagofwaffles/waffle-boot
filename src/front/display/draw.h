/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * What the front shows: the boot logo, with no text, the line under it,
 * and recovery's screens in the boot menu's look (wiki/Screen-Style-Guide.md):
 * a heading in small capitals with its rule, rows of text on black, the
 * soft keys over M1 to M4, and a hold's sheet. Painted into a frame buffer
 * in the panel's bus order (S-13c.015, S-13c.023) by fr_paint(), which
 * fr_panel_frame() then sends.
 */
#ifndef FRONT_DISPLAY_DRAW_H
#define FRONT_DISPLAY_DRAW_H

#include "front/front.h"
#include "front/display/font.h"

#define FR_SCREEN_W   480u	/* visible screen, x from the left */
#define FR_SCREEN_H   222u	/* y from the top */
#define FR_HEAD_H     23u	/* the heading's rows */
#define FR_BAR_Y      198u	/* the soft keys' first row */
#define FR_X_TEXT     22u	/* a row's text and the heading */
#define FR_X_END      472u	/* nothing of a row is drawn past it */
#define FR_X_RIGHT    462u	/* the end of a text at the right */
#define FR_X_BAR      200u	/* a step's bar */
#define FR_BAR_W      210u

#define FR_ROWS       9u	/* rows of text at most */
#define FR_ROW_MAX    76u	/* a row's bytes, its control bytes included */
#define FR_HEAD_MAX   27u
#define FR_SOFT_MAX   15u
#define FR_SHEET_ROWS 3u	/* a sheet's rows under its title */
#define FR_SHEET_MAX  63u

/*
 * A text's control bytes, below the fonts' first glyph; each takes effect
 * from where it stands.
 *   FR_C_INK a    the ink from here: a is FR_A_* (1 + enum fr_ink)
 *   FR_C_SMALL    the bold small face from here; FR_C_BODY the body
 *   FR_C_CHIP     a filled chip, its text the small face's, to FR_C_END
 *   FR_C_RING     an outlined chip in the ink set, the same way
 *   FR_C_ICON i   an icon (FR_I_*); the text goes on past it
 *   FR_C_TO n     on to x = 4 * n, a space's room at least
 *   FR_C_RIGHT    the rest ends at FR_X_RIGHT
 * Every other byte is a glyph ('?' for one the font does not have).
 */
#define FR_C_INK    "\x01"
#define FR_C_SMALL  "\x02"
#define FR_C_BODY   "\x03"
#define FR_C_CHIP   "\x04"
#define FR_C_RING   "\x05"
#define FR_C_END    "\x06"
#define FR_C_ICON   "\x07"
#define FR_C_TO     "\x0b"
#define FR_C_RIGHT  "\x0c"
#define FR_A_TEXT   "\x01"
#define FR_A_DIM    "\x02"
#define FR_A_ACC    "\x03"
#define FR_A_OK     "\x04"
#define FR_A_ERROR  "\x05"
#define FR_I_WARNING "\x01"
#define FR_I_CHECK   "\x02"
#define FR_I_DOT     "\x03"	/* a step under way */

enum fr_kind { FR_SCREEN_LOGO, FR_SCREEN_TEXT };
enum fr_ink { FR_INK_TEXT, FR_INK_DIM, FR_INK_ACC, FR_INK_OK, FR_INK_ERROR, FR_INK_COUNT };

struct fr_row {
	uint8_t y, h;			/* its band; the text is centered in it */
	uint8_t ink;			/* enum fr_ink, its first */
	char text[FR_ROW_MAX + 1u];
};

struct fr_screen {
	uint8_t kind;			/* enum fr_kind */
	uint8_t nrows;
	uint8_t bar_row;		/* 1 + the row with a step's bar, 0 none */
	uint8_t soft_ink[4];		/* enum fr_ink */
	uint8_t sheet;			/* 1 + the sheet's rows, 0 no sheet */
	uint8_t hold_cell;		/* the sheet's key: M1 to M4, 0 to 3 */
	uint8_t sheet_ink[FR_SHEET_ROWS];
	uint16_t bar_pm;		/* the bar's fill, 0..1000 */
	uint16_t hold_pm;		/* and the hold's */
	char head[FR_HEAD_MAX + 1u];
	struct fr_row row[FR_ROWS];
	char soft[4][FR_SOFT_MAX + 1u];	/* M1 to M4, "" for none */
	char sheet_title[FR_SHEET_MAX + 1u];
	char sheet_text[FR_SHEET_ROWS][FR_SHEET_MAX + 1u];
};

/* An empty screen with its heading; the logo screen, the logo alone, as the
 * hand-over frame draws it (S-15.132). */
void fr_screen_text(struct fr_screen *s, const char *head);
void fr_screen_logo(struct fr_screen *s);
/* A row more, cut to FR_ROW_MAX bytes; rows do not overlap. False when
 * there is no room for one. */
bool fr_screen_row(struct fr_screen *s, unsigned y, unsigned h, enum fr_ink ink, const char *text);
/* The last row carries a step's bar, filled pm of 1000. */
void fr_screen_bar(struct fr_screen *s, unsigned pm);
/* M1 to M4's cell k. */
void fr_screen_soft(struct fr_screen *s, unsigned k, enum fr_ink ink, const char *label);
/* A hold's sheet over the rows, which go dark, or are left out where it
 * would cut them: its title, then its rows
 * one by one; cell holds the key held, whose cell fills pm of 1000. */
void fr_screen_sheet(struct fr_screen *s, unsigned cell, unsigned pm, const char *title);
void fr_screen_sheet_row(struct fr_screen *s, enum fr_ink ink, const char *text);

/* A text's width in a face, without control bytes. */
unsigned fr_text_width(const struct fr_font *f, const char *t);

/* The frame buffer: FR_PANEL_ROWS window rows of FR_PANEL_COLS pixels,
 * high byte first; window row r is screen column 479 - r, top down. */
#define FR_FRAME_BYTES (480u * 224u * 2u)
/* The whole screen into buf. */
void fr_paint(uint8_t *buf, const struct fr_screen *s);
/* buf holds prev: only the rows, the cells and the hold's fill that differ
 * are painted again, or the whole screen when more than those does. prev
 * NULL: the whole screen. */
void fr_paint_rows(uint8_t *buf, const struct fr_screen *s, const struct fr_screen *prev);

/* The logo line (S-13c.025): screen y FR_LINE_Y to FR_LINE_Y + 17 of
 * every screen column, window row r (screen x 479 - r) by window row, text
 * in the body face, centered, in dim gray on black. */
#define FR_LINE_Y      140u
#define FR_LINE_H      18u
#define FR_LINE_BASE   14u	/* its baseline's row */
#define FR_LINE_BYTES  (480u * FR_LINE_H * 2u)
void fr_paint_line(uint8_t *band, const char *text);

/* Text helpers for the screens, no NUL written: a decimal, and a version
 * as S-10c.055 writes it after a "v": "v1.2.3", or "v1.2.3+4" when the
 * build is not 0 (at most FR_VERSION_TEXT_MAX characters). */
#define FR_VERSION_TEXT_MAX 24u	/* "v65535.65535.65535+65535" */
size_t fr_text_dec(char *out, uint32_t v);
size_t fr_text_version(char *out, const uint16_t v[4]);

#endif /* FRONT_DISPLAY_DRAW_H */
