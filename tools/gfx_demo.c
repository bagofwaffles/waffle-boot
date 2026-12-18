/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Draws a sheet of the boot menu's drawing layer (waffle/ui/gfx.h) for
 * each color scheme and font, through the display's own draw ops, to check
 * the faces, icons, corners and the clip by eye. Host only; not part of
 * the image. tools/gfx-demo.sh builds and runs it.
 *
 *     gfx-demo <directory>
 *
 * Each <directory>/gfx-<scheme>-<font>.raw is a frame window as
 * tools/ui_shots.c writes one.
 */
#include <stdio.h>
#include <string.h>

#include "waffle/display/display.h"
#include "waffle/ui/gfx.h"

static uint8_t fb[S13C_FRAME_BYTES];
static struct wb_display disp;

static int text(struct ui_gfx *g, int x, int y, enum ui_face f, const char *s,
		uint16_t c)
{
	return ui_text(g, x, y, f, s, strlen(s), c);
}

static void right(struct ui_gfx *g, int r, int y, enum ui_face f, const char *s,
		  uint16_t c)
{
	text(g, r - ui_text_width(g, f, s, strlen(s)), y, f, s, c);
}

static void center(struct ui_gfx *g, int a, int b, int cy, enum ui_face f,
		   const char *s, uint16_t c)
{
	int w = ui_text_width(g, f, s, strlen(s));

	text(g, a + (b - a - w) / 2, cy - ui_face_base(g, f) + ui_face_cap(g, f) / 2,
	     f, s, c);
}

/* y of a line box whose capitals center on cy */
static int mid(const struct ui_gfx *g, enum ui_face f, int cy)
{
	return cy - ui_face_base(g, f) + ui_face_cap(g, f) / 2;
}

struct row {
	enum ui_icon icon;
	const char *label, *value, *sub;
};

static const struct row rows[] = {
	{ UI_ICON_PLAY, "Continue to OS", "", "Start the installed OS." },
	{ UI_ICON_FILE, "os-a.ldr", "6.1 MiB", "Boot it once, install it, or remove it." },
	{ UI_ICON_HALF, "Color scheme", "Night", "The colors of every screen." },
	{ UI_ICON_SUN, "Backlight", "50%", "Brightness of the boot menu." },
	{ UI_ICON_LOCK, "Protected writes", "Off", "Let an install write the protected parts." },
	{ UI_ICON_WARNING, "Factory reset", "Hold", "Erase settings, packs and the drive." },
	{ UI_ICON_LINK, "Host link", "On", "Let a computer ask for a session." },
};

/* A list scrolled by off pixels under a clip, row sel open with its line. */
static void list(struct ui_gfx *g, const struct ui_palette *p, int x0, int x1,
		 int y0, int y1, int off, unsigned sel)
{
	int y = y0 - off;

	ui_frame(g, x0 - 1, y0 - 1, x1 - x0 + 2, y1 - y0 + 2, 1, 0, p->line);
	ui_clip(g, x0, y0, x1 - x0, y1 - y0);
	for (unsigned i = 0; i < sizeof rows / sizeof rows[0]; i++) {
		const struct row *r = &rows[i];
		const bool open = i == sel;
		const int h = open ? 40 : 24, cy = y + 12;
		const uint16_t ic = r->icon == UI_ICON_WARNING ? p->danger : open ? p->acc : p->dim;

		if (open) {
			ui_box(g, x0 + 2, y + 1, x1 - x0 - 4, h - 2, 2, p->panel);
			ui_box(g, x0 + 2, y + 5, 3, h - 10, 1, p->acc);
		}
		ui_icon(g, r->icon, x0 + 10, cy - 6, ic);
		text(g, x0 + 28, mid(g, open ? UI_FACE_BODY_BOLD : UI_FACE_BODY, cy),
		     open ? UI_FACE_BODY_BOLD : UI_FACE_BODY, r->label, p->text);
		if (strcmp(r->value, "Hold") == 0) {
			ui_frame(g, x1 - 46, cy - 8, 40, 16, 1, 1, p->danger);
			center(g, x1 - 46, x1 - 6, cy, UI_FACE_SMALL_BOLD, "Hold", p->danger);
		} else if (r->value[0] != '\0') {
			right(g, x1 - 8, mid(g, UI_FACE_SMALL_BOLD, cy), UI_FACE_SMALL_BOLD,
			      r->value, open ? p->text : p->dim);
		} else {
			ui_icon(g, UI_ICON_NEXT, x1 - 18, cy - 6, p->dim);
		}
		if (open)
			text(g, x0 + 28, mid(g, UI_FACE_SMALL, y + 30), UI_FACE_SMALL, r->sub, p->dim);
		y += h;
	}
	ui_clip_clear(g);
}

static void sheet(struct ui_gfx *g, const struct ui_palette *p, enum ui_scheme s)
{
	static const enum ui_face faces[UI_FACE_COUNT] = {
		UI_FACE_TITLE, UI_FACE_BODY, UI_FACE_BODY_BOLD, UI_FACE_SMALL, UI_FACE_SMALL_BOLD,
	};
	static const char *const samples[UI_FACE_COUNT] = {
		"Title: Device Info", "Body: Continue to OS 0123",
		"Body bold: Install firmware", "Small: Start the installed OS.",
		"Small bold: SLOT 2  v0.9.59",
	};
	static const char *const tabs[4] = { "Boot", "Install", "Settings", "System" };
	int y = 28, x;
	char name[40];

	ui_fill(g, 0, 0, 480, 222, p->bg);

	/* the title bar */
	ui_fill(g, 0, 0, 480, 24, p->acc);
	snprintf(name, sizeof name, "%s, %s", ui_scheme_name(s), ui_font_name(g->font));
	text(g, 10, mid(g, UI_FACE_TITLE, 12), UI_FACE_TITLE, name, p->ink);
	for (int i = 0; i < 4; i++) {
		if (i == 0)
			ui_fill(g, 392 + 22 * i, 5, 14, 14, p->ink);
		else
			ui_frame(g, 392 + 22 * i, 5, 14, 14, 2, 0, p->ink);
	}

	/* the faces, each with a tick at its line box's top and baseline */
	for (unsigned f = 0; f < UI_FACE_COUNT; f++) {
		const int h = ui_face_height(g, faces[f]);

		ui_fill(g, 2, y, 3, 1, p->faint);
		ui_fill(g, 2, y + ui_face_base(g, faces[f]), 3, 1, p->acc);
		text(g, 8, y, faces[f], samples[f], f == 0 ? p->text : f == 4 ? p->dim : p->text);
		y += h + 2;
	}
	/* faces mixed on one baseline */
	x = 8;
	{
		const int base = y + 15;

		ui_fill(g, 2, base, 290, 1, p->line);
		x = text(g, x, base - ui_face_base(g, UI_FACE_TITLE), UI_FACE_TITLE, "Title", p->text) + 6;
		x = text(g, x, base - ui_face_base(g, UI_FACE_BODY), UI_FACE_BODY, "Body", p->text) + 6;
		x = text(g, x, base - ui_face_base(g, UI_FACE_BODY_BOLD), UI_FACE_BODY_BOLD, "Bold", p->acc) + 6;
		x = text(g, x, base - ui_face_base(g, UI_FACE_SMALL), UI_FACE_SMALL, "small", p->dim) + 6;
		text(g, x, base - ui_face_base(g, UI_FACE_SMALL_BOLD), UI_FACE_SMALL_BOLD, "BOLD gjpqy", p->danger);
		y = base + 7;
	}

	/* the icons, then a few in the accent and danger colors */
	for (unsigned k = 0; k < UI_ICON_COUNT; k++)
		ui_icon(g, (enum ui_icon)k, 8 + 16 * (int)k, y, k < 3u ? p->acc : k == UI_ICON_WARNING ? p->danger : p->text);
	y += 18;

	/* boxes and outlines with corners 0, 1 and 2 */
	for (unsigned r = 0; r < 3u; r++) {
		char lab[4];

		snprintf(lab, sizeof lab, "r%u", r);
		ui_box(g, 8 + 32 * (int)r, y, 28, 18, r, p->acc);
		center(g, 8 + 32 * (int)r, 36 + 32 * (int)r, y + 9, UI_FACE_SMALL_BOLD, lab, p->ink);
		ui_frame(g, 104 + 32 * (int)r, y, 28, 18, 1, r, p->text);
		ui_frame(g, 200 + 32 * (int)r, y, 28, 18, 2, r, p->danger);
	}
	y += 22;
	/* a progress bar and a toggle */
	ui_box(g, 8, y, 200, 8, 1, p->faint);
	ui_box(g, 8, y, 130, 8, 1, p->ok);
	ui_box(g, 220, y - 4, 30, 16, 2, p->acc);
	ui_box(g, 236, y - 1, 10, 10, 1, p->bg);
	ui_box(g, 256, y - 4, 30, 16, 2, p->faint);
	ui_box(g, 259, y - 1, 10, 10, 1, p->bg);

	/* a list scrolled under a clip */
	list(g, p, 300, 472, 30, 194, 9, 1);

	/* the tab bar */
	ui_fill(g, 0, 198, 480, 24, p->panel);
	for (int i = 0; i < 4; i++)
		center(g, 120 * i, 120 * i + 120, 210, UI_FACE_BODY_BOLD, tabs[i], i == 2 ? p->acc : p->dim);
	ui_fill(g, 240 + 28, 198, 64, 3, p->acc);
}

int main(int argc, char **argv)
{
	int bad = 0;

	if (argc != 2) {
		fprintf(stderr, "usage: gfx-demo <directory>\n");
		return 2;
	}
	wb_display_init(&disp, fb);
	for (unsigned s = 0; s < UI_SCHEME_COUNT; s++)
		for (unsigned f = 0; f < UI_FONT_COUNT; f++) {
			struct ui_gfx g;
			char path[512];
			FILE *out;

			ui_gfx_init(&g, wb_display_gfx(&disp), (enum ui_font)f, WB_DISPLAY_W,
				    WB_DISPLAY_H);
			sheet(&g, ui_palette((enum ui_scheme)s), (enum ui_scheme)s);
			snprintf(path, sizeof path, "%s/gfx-%s-%s.raw", argv[1],
				 ui_scheme_name((enum ui_scheme)s), ui_font_name((enum ui_font)f));
			out = fopen(path, "wb");
			if (out == NULL || fwrite(fb, 1, sizeof fb, out) != sizeof fb) {
				fprintf(stderr, "gfx-demo: cannot write %s\n", path);
				bad = 1;
			}
			if (out != NULL)
				fclose(out);
		}
	return bad;
}
