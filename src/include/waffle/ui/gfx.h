/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The boot menu's drawing layer: color schemes, one font in five faces,
 * square boxes with small corners, and 12 x 12 icons, drawn through a
 * fill and an alpha blend (wiki/Screen-Style-Guide.md).
 *
 * Positions are screen positions, x from the left and y from the top, and
 * may lie off the screen: everything is clipped to the context's clip
 * rectangle, which never reaches past the screen.
 */
#ifndef WAFFLE_UI_GFX_H
#define WAFFLE_UI_GFX_H

#include <stddef.h>
#include <stdint.h>

#include "waffle/ui/console.h"

/*
 * What the layer draws through. base->fill fills rectangles; blend lays
 * color over w * h pixels from (x, y), each at its own alpha from alpha[],
 * row by row (0 leaves the pixel, 255 replaces it). The caller clips: the
 * rectangle is on the screen and w, h are not 0.
 */
struct ui_draw_ops {
	const struct s15_draw_ops *base;
	void (*blend)(void *ctx, uint16_t x, uint16_t y, uint16_t w,
		      uint16_t h, const uint8_t *alpha, uint16_t rgb565);
	void *ctx;	/* blend's */
};

/* color over dst at alpha a (0..255), each RGB565 channel rounded:
 * (color * a + dst * (255 - a) + 127) / 255. */
uint16_t ui_mix(uint16_t dst, uint16_t color, unsigned a);

/* ---- color schemes ---- */

enum ui_scheme {
	UI_SCHEME_AMBER,
	UI_SCHEME_MONO,
	UI_SCHEME_PAPER,
	UI_SCHEME_NIGHT,
	UI_SCHEME_EMBER,
	UI_SCHEME_MOSS,
	UI_SCHEME_GLACIER,
	UI_SCHEME_PHOSPHOR,
	UI_SCHEME_GRAPE,
	UI_SCHEME_COBALT,
	UI_SCHEME_COPPER,
	UI_SCHEME_NEON,
	UI_SCHEME_SLATE,
	UI_SCHEME_DUNE,
	UI_SCHEME_SAKURA,
	UI_SCHEME_MINT,
	UI_SCHEME_COUNT
};

/* RGB565. ink is the text on acc; danger and ok mark what erases and
 * what is done. */
struct ui_palette {
	uint16_t bg, panel, line, text, dim, faint, acc, ink, danger, ok;
};

/* A scheme's palette and its name ("Amber"); out of range: Amber's. */
const struct ui_palette *ui_palette(enum ui_scheme s);
const char *ui_scheme_name(enum ui_scheme s);

/* ---- faces ---- */

/* Inter, anti-aliased, in three text sizes (S-15.220): Normal Medium 16,
 * Bold 16, Regular 14, Bold 14 and Bold 18 px; Small 15, 15, 13, 13 and 17;
 * Large 18, 18, 16, 16 and 20. */
enum ui_face {
	UI_FACE_BODY,
	UI_FACE_BODY_BOLD,
	UI_FACE_SMALL,
	UI_FACE_SMALL_BOLD,
	UI_FACE_TITLE,
	UI_FACE_COUNT
};

/* The record's values (S-02.118), and one past them the console look's
 * faces (Spleen, waffle/display/display.h; Pages, S-15.225): 8 x 16 for the
 * body and both small faces, the same bold for the body's bold, and 10 x 17
 * for the title. */
enum ui_text_size {
	UI_SIZE_NORMAL,
	UI_SIZE_SMALL,
	UI_SIZE_LARGE,
	UI_SIZE_COUNT,
	UI_SIZE_CONSOLE = UI_SIZE_COUNT
};

/* ---- icons ---- */

#define UI_ICON_SIZE 12

enum ui_icon {
	UI_ICON_PLAY,		/* boot */
	UI_ICON_FILE,
	UI_ICON_LIST,		/* OS files */
	UI_ICON_INSTALL,	/* an arrow into a tray */
	UI_ICON_SLIDERS,	/* settings */
	UI_ICON_CHIP,		/* system */
	UI_ICON_INFO,
	UI_ICON_WARNING,
	UI_ICON_LOCK,
	UI_ICON_SUN,
	UI_ICON_POWER,
	UI_ICON_LINK,
	UI_ICON_HALF,		/* color */
	UI_ICON_NEXT,		/* chevron right */
	UI_ICON_BACK,		/* chevron left */
	UI_ICON_CHECK,
	UI_ICON_CROSS,
	UI_ICON_BATTERY,	/* an outline: inside, x + 1 to x + 8, y + 3 to y + 8 */
	UI_ICON_PANES,		/* navigation: a screen over its tabs */
	UI_ICON_COUNT
};

/* An icon's 12 rows, bit 11 the leftmost pixel; out of range: NULL. */
const uint16_t *ui_icon_rows(enum ui_icon id);

/* ---- the context ---- */

struct ui_rect {
	int x, y, w, h;
};

struct ui_gfx {
	const struct ui_draw_ops *ops;
	int width, height;	/* the screen */
	struct ui_rect clip;	/* on the screen; w or h 0: nothing drawn */
	uint8_t size;		/* enum ui_text_size of the faces, or UI_SIZE_CONSOLE */
};

/* A context for a screen of width x height, the clip the whole screen, the
 * faces at the Normal size. */
void ui_gfx_init(struct ui_gfx *g, const struct ui_draw_ops *ops, int width, int height);
/* The faces' size; out of range: Normal. */
void ui_gfx_set_size(struct ui_gfx *g, enum ui_text_size size);

/* The clip: the rectangle's part on the screen, or the whole screen. */
void ui_clip(struct ui_gfx *g, int x, int y, int w, int h);
void ui_clip_clear(struct ui_gfx *g);

void ui_fill(struct ui_gfx *g, int x, int y, int w, int h, uint16_t color);
/* A filled box whose corners leave out pixels: r 0 none, 1 the corner
 * pixel, 2 three (two on the edge row, one below); r over 2 is 2. */
void ui_box(struct ui_gfx *g, int x, int y, int w, int h, unsigned r,
	    uint16_t color);
/* The box's outline, t pixels thick, with the same corners. */
void ui_frame(struct ui_gfx *g, int x, int y, int w, int h, unsigned t,
	      unsigned r, uint16_t color);

/*
 * n characters of s in a face, from x, with y the top of the line box;
 * only the glyphs' ink is drawn. A character outside 0x20..0x7E draws as
 * '?'. Returns x past the last advance, for the next
 * run of text on the same line.
 */
int ui_text(struct ui_gfx *g, int x, int y, enum ui_face face,
	    const char *s, size_t n, uint16_t color);
/* The sum of the advances: right-align at r with x = r - width, center
 * in [a, b) with x = a + (b - a - width) / 2. */
int ui_text_width(const struct ui_gfx *g, enum ui_face face, const char *s,
		  size_t n);

/* A face's line box: its height, the baseline's row from its top, and the
 * height of a capital. A glyph may reach past the box (|). To
 * center capitals on a row's middle cy:
 * y = cy - ui_face_base() + ui_face_cap() / 2. */
int ui_face_height(const struct ui_gfx *g, enum ui_face face);
int ui_face_base(const struct ui_gfx *g, enum ui_face face);
int ui_face_cap(const struct ui_gfx *g, enum ui_face face);

/* An icon with its top left at (x, y). */
void ui_icon(struct ui_gfx *g, enum ui_icon id, int x, int y,
	     uint16_t color);

#endif /* WAFFLE_UI_GFX_H */
