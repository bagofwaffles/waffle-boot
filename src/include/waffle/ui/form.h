/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * A screen of console lines outside the boot menu (the installer's and the
 * boot prompt's), drawn with the menu's own parts (src/core/ui/view_draw.c):
 * a heading, the lines, the soft keys over M1 to M4, and a hold's sheet.
 */
#ifndef WAFFLE_UI_FORM_H
#define WAFFLE_UI_FORM_H

#include "waffle/ui/gfx.h"
#include "waffle/ui/view.h"

struct ui_form {
	const char *title;
	const char *note;		/* small, at the heading's right; NULL none */
	/* its lines: a blank one is a gap, an item is not shown (a soft key
	 * stands for it) */
	const struct s15_console *con;
	const struct ui_soft *soft;	/* four, M1 to M4; NULL: no bar */
	const char *hint;		/* small, right over them; NULL none */
	/* a hold under way: its sheet, the soft key it runs on (0 to 3) and
	 * how far it is, 0 to 100; ask NULL: none */
	const char *ask, *help;
	unsigned held, fill;
	uint8_t scheme;			/* enum ui_scheme */
};

/* The whole screen, in the Large text and Compact rows. Lines over the room
 * there is push the first ones out. */
void ui_form_render(const struct ui_form *f, const struct ui_draw_ops *ops,
		    const struct s15_geometry *g15);

#endif /* WAFFLE_UI_FORM_H */
