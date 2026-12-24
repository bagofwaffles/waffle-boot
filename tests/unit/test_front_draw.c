/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The front's screens (src/front/display/draw.c): the logo screen, the logo
 * alone, against S-15.132's frame and digest; the text screens in the boot
 * menu's look: the front's faces against the boot menu's glyph by glyph,
 * and every recovery screen built here against the same screen drawn by
 * the boot menu's own drawing layer (src/core/ui/gfx.c), pixel by pixel;
 * nothing cut, nothing over anything else; a repaint of what changed
 * against a whole paint; the window rows' order and black columns
 * (S-13c.023, S-13c.014); the logo line (S-13c.025); the text helpers;
 * recovery's screen in each state against S-15.151's required information
 * (the tokens of S-15's info_tokens.json, where it names one).
 */
#include <stdio.h>
#include <string.h>

#include "support/check.h"

#define S15V_TOKENS
#define S15V_HANDOVER
#include "vectors/s15_vectors.h"
#include "s15_tokens.h"

#include "../../src/core/ui/view_priv.h"
#include "front/display/draw.h"
#include "front/display/font.h"
#include "front/display/panel.h"
#include "front/recovery/proto.h"
#include "front/start/start.h"
#include "waffle/display/display.h"
#include "waffle/util/version.h"
#include "waffle/ui/console.h"
#include "waffle/ui/fonts.h"
#include "waffle/ui/gfx.h"
#include "waffle/ui/lines.h"

static uint8_t fb[S13C_FRAME_BYTES], frame[S13C_FRAME_BYTES], inc[S13C_FRAME_BYTES];

/* The pixel at screen (x, y) in a frame buffer. */
static uint16_t at(const uint8_t *f, unsigned x, unsigned y)
{
	const uint8_t *p = f + 2u * ((size_t)(479u - x) * S13C_FRAME_W + y);

	return (uint16_t)(p[0] << 8 | p[1]);
}

static void rows_of(const struct fr_screen *s, uint8_t *out)
{
	CHECK(FR_FRAME_BYTES == S13C_FRAME_BYTES && FR_PANEL_FRAME_BYTES == S13C_FRAME_BYTES);
	memset(out, 0xA5, S13C_FRAME_BYTES);	/* nothing left of what was there */
	fr_paint(out, s);
}

/* The front's faces are the boot menu's at the Large size: the same glyphs,
 * the same coverage. */
static void test_font_copy(void)
{
	static const struct {
		const struct fr_font *f;
		const struct ui_gray_font *w;
	} faces[] = {
		{ &fr_font_body, &ui_inter_l_body }, { &fr_font_small, &ui_inter_body_bold },
	};

	for (unsigned i = 0; i < ARRAY_LEN(faces); i++) {
		const struct fr_font *f = faces[i].f;
		const struct ui_gray_font *w = faces[i].w;

		CHECK(f->cap == w->cap && f->base == w->base && f->height == w->height);
		for (unsigned k = 0; k < FR_GLYPH_COUNT; k++) {
			const struct fr_glyph *a = &f->glyph[k];
			const struct ui_glyph *b = &w->glyph[k];

			CHECK(a->w == b->w && a->h == b->h && a->x == b->x && a->y == b->y &&
			      a->adv == b->adv);
			CHECK(memcmp(f->bits + a->off, w->bits + b->off,
				     ((size_t)a->w * a->h + 1u) / 2u) == 0);
		}
	}
}

static void test_text_helpers(void)
{
	static const uint16_t v[][4] = {
		{ 1, 0, 0, 0 }, { 0, 9, 10, 0 }, { 1, 2, 3, 4 },
		{ 65535, 65535, 65535, 65535 },
	};
	char a[FR_VERSION_TEXT_MAX + 1u], b[S11_VERSION_TEXT_MAX + 1u];

	for (unsigned i = 0; i < ARRAY_LEN(v); i++) {
		struct s11_version sv = { v[i][0], v[i][1], v[i][2], v[i][3] };
		size_t n = fr_text_version(a, v[i]);
		size_t m = s11_version_text(&sv, b, S11_VERSION_TEXT_MAX);

		CHECK(n <= FR_VERSION_TEXT_MAX);
		CHECK(n == m + 1u && a[0] == 'v' && memcmp(a + 1, b, m) == 0);
	}
	CHECK(fr_text_dec(a, 0) == 1u && a[0] == '0');
	CHECK(fr_text_dec(a, 4294967295u) == 10u && memcmp(a, "4294967295", 10) == 0);
}

/* S-15.132: the early logo is the step row alone, with no name and no
 * version: every pixel s15_logo_pixel()'s, the frame's digest the one
 * handover_frame.json gives, and no text kept. */
static void test_logo(void)
{
	struct fr_screen s;
	struct fr_sha256 sha;
	uint8_t d[FR_SHA256_LEN];
	char hex[2u * FR_SHA256_LEN + 1u];
	unsigned bad = 0, white = 0, faint = 0;

	memset(&s, 0x5A, sizeof s);
	fr_screen_logo(&s);
	CHECK(s.kind == FR_SCREEN_LOGO && s.nrows == 0u && s.sheet == 0u);
	CHECK(s.head[0] == '\0' && s.bar_row == 0u && s.soft[0][0] == '\0');
	rows_of(&s, frame);
	fr_sha256_init(&sha);
	fr_sha256_add(&sha, frame, sizeof frame);
	fr_sha256_end(&sha, d);
	for (unsigned i = 0; i < FR_SHA256_LEN; i++) {
		hex[2u * i] = "0123456789abcdef"[d[i] >> 4];
		hex[2u * i + 1u] = "0123456789abcdef"[d[i] & 15u];
	}
	hex[2u * FR_SHA256_LEN] = '\0';
	CHECK(strcmp(hex, s15v_handover_sha256) == 0);
	CHECK(sizeof frame == S15V_HANDOVER_BYTES);
	for (unsigned x = 0; x < FR_SCREEN_W; x++)
		for (unsigned y = 0; y < FR_SCREEN_H; y++) {
			const uint16_t p = at(frame, x, y);

			bad += p != s15_logo_pixel(x, y) ? 1u : 0u;
			white += p == 0xFFFFu ? 1u : 0u;
			faint += p != 0u && p != 0xFFFFu ? 1u : 0u;
		}
	CHECK(bad == 0u);
	CHECK(white == S15V_HANDOVER_WHITE && faint == S15V_HANDOVER_FAINT);
	/* a text screen before it leaves nothing behind */
	fr_screen_text(&s, "RECOVERY");
	(void)fr_screen_row(&s, 100, 21, FR_INK_TEXT, "waffle-boot v1.0.0");
	fr_screen_soft(&s, 0, FR_INK_TEXT, "Back");
	fr_screen_logo(&s);
	rows_of(&s, fb);
	CHECK(memcmp(fb, frame, sizeof fb) == 0);
}

/* ---- the same screen drawn by the boot menu's drawing layer ---- */

static uint16_t px[FR_SCREEN_H][FR_SCREEN_W];

static void m_fill(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c)
{
	(void)ctx;
	CHECK(x + w <= (int)FR_SCREEN_W && y + h <= (int)FR_SCREEN_H);
	for (unsigned j = y; j < y + (unsigned)h && j < FR_SCREEN_H; j++)
		for (unsigned i = x; i < x + (unsigned)w && i < FR_SCREEN_W; i++)
			px[j][i] = c;
}

static void m_blend(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		    const uint8_t *alpha, uint16_t c)
{
	(void)ctx;
	for (unsigned j = 0; j < h; j++)
		for (unsigned i = 0; i < w; i++)
			px[y + j][x + i] = ui_mix(px[y + j][x + i], c, alpha[j * w + i]);
}

static const struct s15_draw_ops m_base = { m_fill, NULL, NULL, NULL, NULL };
static const struct ui_draw_ops m_ops = { &m_base, m_blend, NULL };

#define M_FULL 119		/* a cell's width that a hold fills */

static uint16_t ink_of(const struct ui_palette *p, unsigned ink)
{
	const uint16_t c[FR_INK_COUNT] = { p->text, p->dim, p->acc, p->ok, p->danger };

	return c[ink < FR_INK_COUNT ? ink : 0u];
}

/* A row's text and where its parts end up, read by draw.h's rules. */
struct laid {
	int left;		/* the end of what runs from the left */
	int right;		/* the start of what ends at the right, or clear of it */
	char plain[FR_ROW_MAX + 2u];
};

static size_t run_len(const char *t)
{
	size_t n = 0;

	while ((unsigned char)t[n] >= FR_GLYPH_FIRST)
		n++;
	return n;
}

static void add_plain(struct laid *l, const char *t, size_t n)
{
	size_t k = strlen(l->plain);

	for (size_t i = 0; i < n && k + 1u < sizeof l->plain; i++)
		if (t[i] != ' ' || (k != 0u && l->plain[k - 1u] != ' '))
			l->plain[k++] = t[i];
	l->plain[k] = '\0';
}

/* g NULL: laid out only. */
static void m_rich(struct ui_gfx *g, const struct ui_gfx *m, const struct ui_palette *p, int x,
		   int cy, enum ui_face f, uint16_t c, const char *t, struct laid *l)
{
	bool right = false;

	l->right = (int)FR_X_END + 6;
	l->plain[0] = '\0';
	while (*t != '\0') {
		const char op[2] = { *t, '\0' };
		const size_t n = run_len(t);

		if (n != 0u) {
			if (g != NULL)
				(void)uv_text_at(g, x, cy, f, t, n, c);
			x += ui_text_width(m, f, t, n);
			add_plain(l, t, n);
			t += n;
			continue;
		}
		t++;
		if (strcmp(op, FR_C_INK) == 0) {
			c = ink_of(p, (unsigned)*t++ - 1u);
		} else if (strcmp(op, FR_C_SMALL) == 0) {
			f = UI_FACE_SMALL_BOLD;
		} else if (strcmp(op, FR_C_BODY) == 0) {
			f = UI_FACE_BODY;
		} else if (strcmp(op, FR_C_CHIP) == 0 || strcmp(op, FR_C_RING) == 0) {
			const size_t k = run_len(t);
			const int w = ui_text_width(m, UI_FACE_SMALL_BOLD, t, k) + 10;

			if (g != NULL && strcmp(op, FR_C_CHIP) == 0)
				ui_box(g, x, cy - 9, w, 18, 2, p->panel);
			else if (g != NULL)
				ui_frame(g, x, cy - 9, w, 18, 1, 2, c);
			if (g != NULL)
				(void)uv_text_at(g, x + 5, cy, UI_FACE_SMALL_BOLD, t, k, c);
			add_plain(l, t, k);
			t += k;
			x += w;
		} else if (strcmp(op, FR_C_ICON) == 0) {
			const char i[2] = { *t++, '\0' };

			if (g != NULL && strcmp(i, FR_I_DOT) == 0)
				ui_box(g, x + 3, cy - 3, 6, 6, 1, c);
			else if (g != NULL)
				ui_icon(g, strcmp(i, FR_I_CHECK) == 0 ? UI_ICON_CHECK : UI_ICON_WARNING,
					x, cy - 6, c);
			x += 18;
		} else if (strcmp(op, FR_C_TO) == 0) {
			const int to = 4 * (unsigned char)*t++;

			x += ui_text_width(m, f, " ", 1);
			x = x > to ? x : to;
			add_plain(l, " ", 1);
		} else if (strcmp(op, FR_C_RIGHT) == 0) {
			l->left = x;
			right = true;
			x = (int)FR_X_RIGHT - ui_text_width(m, f, t, run_len(t));
			l->right = x;
			add_plain(l, " ", 1);
		}
	}
	if (!right)
		l->left = x;
	if (l->plain[0] != '\0' && l->plain[strlen(l->plain) - 1u] == ' ')
		l->plain[strlen(l->plain) - 1u] = '\0';
}

static struct laid laid[FR_ROWS], laid_sheet[1u + FR_SHEET_ROWS];

static int sheet_top(const struct fr_screen *s)
{
	return 198 - 6 - (s->sheet > 3u ? 149 : 128);
}

/* The screen into px, its texts laid out into laid and laid_sheet. */
static void model(const struct fr_screen *s, bool draw)
{
	const struct ui_palette lit = *ui_palette(UI_SCHEME_AMBER);
	struct ui_palette p = lit;
	struct ui_gfx gg, *g = draw ? &gg : NULL;

	ui_gfx_init(&gg, &m_ops, (int)FR_SCREEN_W, (int)FR_SCREEN_H);
	ui_gfx_set_size(&gg, UI_SIZE_LARGE);
	if (s->sheet != 0u) {
		uv_fade(&p, 0x0000u, 150u);
		p.bg = lit.bg;
	}
	if (draw) {
		struct ui_palette h = p;

		ui_fill(g, 0, 0, (int)FR_SCREEN_W, (int)FR_SCREEN_H, lit.bg);
		h.dim = p.danger;	/* recovery's heading is in red */
		uv_heading(g, &h, s->head, 0, (int)FR_HEAD_H);
	}
	for (unsigned i = 0; i < s->nrows; i++) {
		const struct fr_row *r = &s->row[i];
		const int cy = r->y + r->h / 2;
		const bool shown = s->sheet == 0u || r->y + r->h <= sheet_top(s);

		if (draw)
			ui_clip(g, 0, r->y, (int)FR_X_END, r->h);
		m_rich(shown ? g : NULL, &gg, &p, (int)FR_X_TEXT, cy, UI_FACE_BODY,
		       ink_of(&p, r->ink), r->text, &laid[i]);
		if (draw && shown && s->bar_row == i + 1u) {
			ui_box(g, 200, cy - 4, 210, 8, 1, p.faint);
			ui_box(g, 200, cy - 4, 210 * s->bar_pm / 1000, 8, 1, p.acc);
		}
	}
	if (draw) {
		ui_clip_clear(g);
		ui_fill(g, 0, 198, 480, 24, lit.panel);
	}
	for (int k = 0; k < 4 && draw; k++) {
		const int full = s->sheet != 0u && s->hold_cell == k ? M_FULL * s->hold_pm / 1000 : 0;
		const char *t = s->soft[k];

		if (k != 0)
			ui_fill(g, 120 * k, 203, 1, 14, lit.line);
		ui_clip(g, 120 * k + 2, 198, 116, 24);
		uv_text_center(g, 120 * k, 120 * k + 120, 211, UI_FACE_SMALL_BOLD, t, strlen(t),
			       ink_of(&lit, s->soft_ink[k]));
		if (full != 0) {
			ui_clip(g, 120 * k + 1, 198, full, 24);
			ui_fill(g, 120 * k + 1, 198, full, 24, lit.danger);
			uv_text_center(g, 120 * k, 120 * k + 120, 211, UI_FACE_SMALL_BOLD, t, strlen(t),
				       uv_ink_on(lit.danger));
		}
		ui_clip_clear(g);
	}
	if (s->sheet != 0u) {
		const int y = sheet_top(s), h = 192 - y;
		const char keep[] = "Keep holding to confirm.";

		if (draw) {
			ui_box(g, 20, y, 440, h, 2, lit.bg);
			ui_frame(g, 20, y, 440, h, 2, 2, lit.danger);
			ui_icon(g, UI_ICON_WARNING, 40, y + 18, lit.danger);
			ui_box(g, 40, 150, 400, 10, 2, lit.faint);
			ui_box(g, 40, 150, 400 * s->hold_pm / 1000, 10, 2, lit.danger);
			uv_text_center(g, 20, 460, 174, UI_FACE_SMALL_BOLD, keep, strlen(keep), lit.dim);
		}
		m_rich(g, &gg, &lit, 62, y + 24, UI_FACE_BODY, lit.text, s->sheet_title,
		       &laid_sheet[0]);
		for (unsigned i = 0; i + 1u < s->sheet; i++)
			m_rich(g, &gg, &lit, 62, y + 47 + 21 * (int)i, UI_FACE_SMALL_BOLD,
			       ink_of(&lit, s->sheet_ink[i]), s->sheet_text[i], &laid_sheet[1u + i]);
	}
}

/* A whole painted frame, left in frame, against the model's: how many
 * pixels differ, and any past the visible columns that is not black. */
static unsigned misses(const struct fr_screen *s)
{
	unsigned bad = 0;

	rows_of(s, frame);
	model(s, true);
	for (unsigned x = 0; x < FR_SCREEN_W; x++)
		for (unsigned y = 0; y < FR_PANEL_COLS; y++)
			bad += at(frame, x, y) != (y < FR_SCREEN_H ? px[y][x] : 0u);
	return bad;
}

/* Rows with every kind of part, at the edges and past them, a sheet with
 * up to three rows, and the bars at their ends. */
static void test_parts(void)
{
	static const char *const texts[] = {
		"Slot 1" FR_C_SMALL FR_C_TO "\x13" FR_C_CHIP "WB" FR_C_END FR_C_TO "\x1e" "v0.9.36"
		FR_C_TO "\x2f" FR_C_INK FR_A_OK FR_C_RING "checked" FR_C_END " " FR_C_INK FR_A_ACC
		FR_C_RING "running" FR_C_END,
		FR_C_ICON FR_I_WARNING "Ig {Wq}~ fi (\x7f) 0123456789",
		FR_C_ICON FR_I_CHECK "Done" FR_C_SMALL FR_C_RIGHT "at the right",
		FR_C_ICON FR_I_DOT "Writing Slot 2" FR_C_SMALL FR_C_RIGHT "42%",
		"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
		FR_C_SMALL "gjpqy|_ gjpqy|_ gjpqy|_",
		"", " ",
		FR_C_CHIP "no end",
	};
	static const uint16_t pms[] = { 0, 1, 5, 14, 333, 500, 987, 999, 1000 };
	struct fr_screen s, t;

	fr_screen_logo(&s);
	rows_of(&s, frame);
	for (unsigned i = 0; i < ARRAY_LEN(pms); i++) {
		fr_screen_text(&s, i % 2u != 0u ? "RECOVERY" : "RECOVERY: BOOT SLOT");
		for (unsigned k = 0; k < FR_ROWS; k++) {
			CHECK(fr_screen_row(&s, 24u + 18u * k, 18u + (k & 1u), (enum fr_ink)(k % 5u),
					    texts[(k + i) % ARRAY_LEN(texts)]) == true);
			if ((k + i) % ARRAY_LEN(texts) == 3u)
				fr_screen_bar(&s, pms[i]);
		}
		CHECK(!fr_screen_row(&s, 200, 10, FR_INK_TEXT, "one too many"));
		for (unsigned k = 0; k < 4u; k++)
			fr_screen_soft(&s, k, (enum fr_ink)((k + i) % 5u),
				       k == i % 5u ? "" : k == 0u ? "Set boot slot" : "WWWWWWWWWWWWWWW");
		/* rows one pixel over the next one's band: painted in order, cut
		 * to their own */
		for (unsigned k = 0; k < FR_ROWS; k++)
			s.row[k].h = 18;
		CHECK(misses(&s) == 0u);
		fr_screen_sheet(&s, i, pms[i], "Try Slot 2 once?");
		CHECK(misses(&s) == 0u);
		for (unsigned k = 0; k < FR_SHEET_ROWS + 1u; k++) {
			fr_screen_sheet_row(&s, (enum fr_ink)((k + i) % 5u),
					    "If it fails, switch off and on: Slot 1 boots.");
			CHECK(s.sheet == (k < FR_SHEET_ROWS ? k + 2u : FR_SHEET_ROWS + 1u));
			CHECK(misses(&s) == 0u);
		}
	}
	/* a repaint over another screen gives the same frame, whatever
	 * changed: nothing, a bar, a row, a label, a hold, the sheet */
	fr_screen_text(&s, "RECOVERY");
	(void)fr_screen_row(&s, 76, 21, FR_INK_TEXT, texts[3]);
	fr_screen_bar(&s, 500);
	(void)fr_screen_row(&s, 97, 21, FR_INK_DIM, "one");
	fr_screen_soft(&s, 0, FR_INK_TEXT, "Back");
	rows_of(&s, inc);
	for (unsigned i = 0; i < 14u; i++) {
		t = s;
		switch (i) {
		case 1: fr_screen_text(&s, "RECOVERY: BOOT SLOT"); break;
		case 2: s.bar_pm = 504; break;
		case 3: s.bar_row = 0; break;
		case 4: memcpy(s.row[0].text, "two", 4); s.nrows = 1; break;
		case 5: s.row[0].ink = FR_INK_ERROR; break;
		case 6: fr_screen_soft(&s, 0, FR_INK_ACC, "Back"); break;
		case 7: fr_screen_soft(&s, 3, FR_INK_TEXT, "Boot slot"); break;
		case 8: fr_screen_sheet(&s, 1, 10, "Try Slot 2 once?"); break;
		case 9: s.hold_pm = 520; break;
		case 10: s.hold_pm = 500; break;
		case 11: fr_screen_sheet_row(&s, FR_INK_ACC, "more"); break;
		case 12: s.hold_cell = 2; break;
		case 13: s.sheet = 0; break;
		default: break;
		}
		fr_paint_rows(inc, &s, &t);
		rows_of(&s, frame);
		CHECK(memcmp(inc, frame, sizeof frame) == 0);
	}
	fr_screen_logo(&t);
	rows_of(&t, inc);
	fr_paint_rows(inc, &s, &t);
	CHECK(memcmp(inc, frame, sizeof frame) == 0);
	memset(inc, 0x5A, sizeof inc);
	fr_paint_rows(inc, &s, NULL);
	CHECK(memcmp(inc, frame, sizeof frame) == 0);
}

/* A text longer than its field is cut to it, with its NUL. */
static void test_fields(void)
{
	struct fr_screen s;
	char w[200];

	memset(w, 'W', sizeof w - 1u);
	w[sizeof w - 1u] = '\0';
	fr_screen_text(&s, w);
	(void)fr_screen_row(&s, 30, 20, FR_INK_TEXT, w);
	fr_screen_soft(&s, 2, FR_INK_TEXT, w);
	fr_screen_sheet(&s, 2, 5000, w);
	fr_screen_sheet_row(&s, FR_INK_TEXT, w);
	CHECK(strlen(s.head) == FR_HEAD_MAX && strlen(s.row[0].text) == FR_ROW_MAX);
	CHECK(strlen(s.soft[2]) == FR_SOFT_MAX && strlen(s.sheet_title) == FR_SHEET_MAX);
	CHECK(strlen(s.sheet_text[0]) == FR_SHEET_MAX && s.hold_pm == 1000u);
	/* drawn and cut at the edges */
	rows_of(&s, frame);
	for (unsigned y = 30; y < 50u; y++)
		for (unsigned x = FR_X_END; x < FR_SCREEN_W; x++)
			CHECK(at(frame, x, y) == 0u);
}

/* ---- Recovery's screen (src/front/recovery/screen.c, S-15.151) ---- */

static struct fr_rec_status rst;
static struct fr_proto rp;
static struct fr_screen rs;
static const struct fr_ui *rui;		/* the screen with keys; NULL: the main one */

/* The screen as it reads: its heading, its rows, its sheet's, and each soft
 * key as "M2 Try once"; a sheet covers the rows it leaves out. */
#define MAX_ROWS (1u + FR_ROWS + 2u + FR_SHEET_ROWS + 4u)
static const char *rows[MAX_ROWS];
static unsigned nrows;
static char soft_text[4][3u + FR_SOFT_MAX + 1u];

static const uint16_t v_a[4] = { 1, 2, 3, 0 }, v_b[4] = { 1, 3, 0, 0 };
static const char *want_foot = "v1.2.3 F25";	/* the running image's, v_a */
static bool paint_check = true;		/* rec_draw() checks the painter */
static struct fr_screen rs_prev;	/* the screen inc holds */
static bool prev_ok;
static unsigned sampled;

/* Slot 0 runs and is selected, both slots good and waffle-boot images;
 * Power + M4; nothing received. */
static void rec_base(void)
{
	memset(&rst, 0, sizeof rst);
	memset(&rp, 0, sizeof rp);
	rst.why = FR_WHY_KEYS;
	rst.running.established = true;
	rst.running.slot = 0;
	rst.selector_ok = true;
	rst.sel.index = 0x00;
	rst.sel.verified = 0x01;
	for (unsigned k = 0; k < 2u; k++) {
		rst.slot[k].good = true;
		rst.slot[k].has_desc = true;
		rst.slot[k].has_front = true;
		rst.slot[k].kind = FR_KIND_WB;
		memcpy(rst.slot[k].desc.bl_version, k == 0u ? v_a : v_b, sizeof v_a);
	}
	rst.own_desc = true;
	rst.desc = rst.slot[0].desc;
	fr_rec_target(&rst);
	rp.st = &rst;
	rp.phase = FR_PH_IDLE;
	rp.w.target = FR_NO_SLOT;
	want_foot = "v1.2.3 F25";
}

/* The screen drawn, and what holds of every one: each text whole, no row
 * over another or over the soft keys, a text at the right clear of what is
 * left of it, no tool or command of the host named, and the running
 * image's version and the front's at the bottom right. */
static void rec_draw(bool usb)
{
	static const char *const never[] = { "wbrecover", "tool", "command", "python", ".py",
					     "--", "run ", "type ", "enter " };
	unsigned under = FR_HEAD_H;

	fr_rec_screen(&rs, &rst, &rp, usb, rui);
	CHECK(rs.kind == FR_SCREEN_TEXT);
	if (paint_check || ++sampled % 31u == 0u) {
		CHECK(misses(&rs) == 0u);
		if (prev_ok) {
			fr_paint_rows(inc, &rs, &rs_prev);
			CHECK(memcmp(inc, frame, sizeof inc) == 0);
		} else {
			memcpy(inc, frame, sizeof inc);
		}
		rs_prev = rs;
		prev_ok = true;
	} else {
		model(&rs, false);
	}
	nrows = 0;
	rows[nrows++] = rs.head;
	CHECK(FR_X_TEXT + fr_text_width(&fr_font_small, rs.head) + 40u < FR_X_RIGHT);
	CHECK(rs.nrows >= 3u && rs.nrows <= FR_ROWS);
	for (unsigned i = 0; i < rs.nrows; i++) {
		const struct fr_row *r = &rs.row[i];

		CHECK(strlen(r->text) < FR_ROW_MAX);
		CHECK(r->y >= under && r->y + r->h <= FR_BAR_Y);
		under = r->y + r->h;
		CHECK(laid[i].left <= (int)FR_X_END && laid[i].left + 6 <= laid[i].right);
		if (rs.bar_row == i + 1u)
			CHECK(laid[i].left + 6 <= (int)FR_X_BAR &&
			      laid[i].right >= (int)(FR_X_BAR + FR_BAR_W) + 4);
		/* what a sheet leaves out reads on it, or is read before */
		if (rs.sheet == 0u || r->y + r->h <= sheet_top(&rs))
			rows[nrows++] = laid[i].plain;
	}
	if (rs.sheet != 0u) {
		for (unsigned i = 0; i < rs.sheet; i++) {
			CHECK(laid_sheet[i].left <= 452);
			rows[nrows++] = laid_sheet[i].plain;
		}
		CHECK(strlen(rs.sheet_title) < FR_SHEET_MAX);
		for (unsigned i = 0; i + 1u < rs.sheet; i++)
			CHECK(strlen(rs.sheet_text[i]) < FR_SHEET_MAX);
		rows[nrows++] = "Keep holding to confirm.";
	}
	for (unsigned k = 0; k < 4u; k++) {
		CHECK(strlen(rs.soft[k]) < FR_SOFT_MAX);
		CHECK(fr_text_width(&fr_font_small, rs.soft[k]) <= 104u);
		if (rs.soft[k][0] == '\0')
			continue;
		strcpy(soft_text[k], "M1 ");
		soft_text[k][1] = (char)('1' + k);
		strcat(soft_text[k], rs.soft[k]);
		rows[nrows++] = soft_text[k];
	}
	for (unsigned i = 0; i < nrows; i++)
		for (unsigned w = 0; w < ARRAY_LEN(never); w++)
			CHECK(!s15t_word_in(rows[i], never[w], NULL));
	{
		const char *f = laid[rs.nrows - 1u].plain;
		const char *want = rst.own_desc ? want_foot : "F25";

		CHECK(rs.row[rs.nrows - 1u].y == 181u);
		CHECK(strlen(f) >= strlen(want) && strcmp(f + strlen(f) - strlen(want), want) == 0);
		CHECK((strstr(f, "USB ") != NULL) == usb);
	}
}

static bool has(const char *token, const char *const *values)
{
	return s15t_match_named(token, rows, nrows, values);
}

/* A row with every one of the words (alternatives split by '|'). */
static bool row_with(const char *const *words)
{
	for (unsigned i = 0; i < nrows; i++) {
		bool all = true;

		for (unsigned w = 0; words[w] != NULL && all; w++) {
			char alt[64];
			const char *p = words[w];
			bool one = false;

			while (*p != '\0' && !one) {
				size_t n = strcspn(p, "|");

				memcpy(alt, p, n < sizeof alt ? n : sizeof alt - 1u);
				alt[n < sizeof alt ? n : sizeof alt - 1u] = '\0';
				one = s15t_word_in(rows[i], alt, NULL);
				p += n + (p[n] == '|' ? 1u : 0u);
			}
			all = one;
		}
		if (all)
			return true;
	}
	return false;
}

static bool anywhere(const char *word)
{
	for (unsigned i = 0; i < nrows; i++)
		if (s15t_word_in(rows[i], word, NULL))
			return true;
	return false;
}

/* A row holding this text as it stands. */
static bool shows(const char *text)
{
	for (unsigned i = 0; i < nrows; i++)
		if (strstr(rows[i], text) != NULL)
			return true;
	return false;
}

/* A row that is this text and nothing more. */
static bool line_is(const char *text)
{
	for (unsigned i = 0; i < nrows; i++)
		if (strcmp(rows[i], text) == 0)
			return true;
	return false;
}

/* The soft keys, M1 to M4, as "Back|Try once||". */
static bool soft_is(const char *want)
{
	char t[4u * (FR_SOFT_MAX + 1u) + 1u] = "";

	for (unsigned k = 0; k < 4u; k++) {
		strcat(t, rs.soft[k]);
		if (k < 3u)
			strcat(t, "|");
	}
	return strcmp(t, want) == 0;
}

/* The rows between the slots' and the bottom one, with '|' between. */
static const char *body(void)
{
	static char t[512];

	t[0] = '\0';
	for (unsigned i = 2; i + 1u < rs.nrows; i++) {
		if (t[0] != '\0')
			strcat(t, "|");
		strcat(t, laid[i].plain);
	}
	return t;
}

/* A failure, and that the unit starts as before. S-15.151's
 * recovery:failed asks for "as before" or "unchanged" in so many words;
 * the line says "as before". */
static bool failed_shown(void)
{
	return row_with((const char *const[]){ "fail*|no write", NULL }) &&
	       shows("The unit starts as before");
}

static const char *const s1[] = { "slot", "1", NULL }, *const s2[] = { "slot", "2", NULL };
static const char *const n1[] = { "next", "1", NULL }, *const n2[] = { "next", "2", NULL };

static void test_rec_idle(void)
{
	static const char *const ver1[] = { "slot", "1", "version", "1.2.3", NULL };
	static const char *const ver2[] = { "slot", "2", "version", "1.3.0", NULL };

	rec_base();
	rec_draw(false);
	CHECK(strcmp(rs.head, "RECOVERY") == 0);
	CHECK(has("chord:recovery", NULL));
	/* with no computer: how to write an image, and the way to the slot
	 * menu; no target yet, as no write can come */
	CHECK(strcmp(body(), "Connect a computer to write an image.") == 0);
	CHECK(soft_is("|||Boot slot") && rs.soft_ink[3] == FR_INK_TEXT);
	CHECK(has("recovery:menu", NULL) && has("recovery:computer", NULL));
	CHECK(has("recovery:slot:good", s1) && has("recovery:slot:good", s2));
	CHECK(!has("recovery:slot:bad", s1) && !has("recovery:slot:bad", s2));
	CHECK(has("recovery:version", ver1) && has("recovery:version", ver2));
	CHECK(has("recovery:running", s1) && !has("recovery:running", s2));
	CHECK(has("recovery:selected", s1) && !has("recovery:selected", s2));
	/* no key asked: none of the reasons */
	CHECK(!has("recovery:check", NULL));
	CHECK(!anywhere("three") && !anywhere("finish*"));
	/* connected: the slot a write replaces */
	rec_draw(true);
	CHECK(has("recovery:target", n2) && !has("recovery:target", n1));
	CHECK(strcmp(body(), "Connected: the computer writes Slot 2.") == 0);
	CHECK(soft_is("|||Boot slot"));

	/* slot 2 selected and running */
	rec_base();
	rst.running.slot = 1;
	rst.sel.index = 0x01;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(has("recovery:running", s2) && has("recovery:selected", s2));
	CHECK(has("recovery:target", n1));

	/* a slot that failed its check: no kind, no version */
	rec_base();
	rst.slot[1].has_desc = rst.slot[1].has_front = false;
	rst.slot[1].good = false;
	rst.slot[1].kind = FR_KIND_NONE;
	fr_rec_target(&rst);
	rec_draw(false);
	CHECK(has("recovery:slot:bad", s2) && !has("recovery:slot:good", s2));
	CHECK(!has("recovery:version", ver2));
}

/* The longest version of a real build, with every chip, fits whole; one no
 * build has, the longest S-10c.055 writes, is left out where it would push
 * a chip off the row, and never cut. */
static void test_rec_long_version(void)
{
	static const uint16_t vmax[4] = { 65535, 65535, 65535, 65535 };
	static const uint16_t vte[4] = { 1000, 0, 20, 3 };
	static const char *const ver2[] = { "slot", "2", "version", "1000.0.20+3", NULL };

	rec_base();
	memcpy(rst.slot[0].desc.bl_version, vmax, sizeof vmax);
	memcpy(rst.slot[1].desc.bl_version, vmax, sizeof vmax);
	memcpy(rst.desc.bl_version, vmax, sizeof vmax);
	want_foot = "F25";
	rec_draw(true);
	CHECK(has("recovery:slot:good", s1) && has("recovery:slot:good", s2));
	CHECK(line_is("Slot 1 WB checked running boot slot"));
	CHECK(line_is("Slot 2 WB v65535.65535.65535+65535 checked"));
	/* a TE build's longest, running and the boot slot */
	rec_base();
	rst.running.slot = 1;
	rst.sel.index = 0x01;
	rst.slot[1].kind = FR_KIND_TE_BUILD;
	memcpy(rst.slot[1].te_version, vte, sizeof vte);
	fr_rec_target(&rst);
	rec_draw(false);
	CHECK(line_is("Slot 2 TE v1000.0.20+3 checked running boot slot"));
	CHECK(has("recovery:version", ver2) && has("recovery:foreign", s2));
	CHECK(has("recovery:running", s2) && has("recovery:selected", s2));
}

/* The rows below the slot lines that name a slot as a write's target:
 * "Slot N" with a word of writing, receiving or replacing. Their count, and
 * the last one's slot (1 or 2) in *slot. */
static unsigned target_rows(unsigned *slot)
{
	static const char *const verbs[] = { "writ*", "kib", "replac*" };
	unsigned n = 0;

	for (unsigned i = 3; i < nrows; i++)
		for (unsigned k = 1; k <= 2u; k++) {
			const char *const vals[] = { "n", k == 1u ? "1" : "2", NULL };
			bool verb = false;

			for (unsigned v = 0; v < ARRAY_LEN(verbs); v++)
				verb |= s15t_word_in(rows[i], verbs[v], NULL);
			if (verb && s15t_word_in(rows[i], "slot $n", vals)) {
				n++;
				*slot = k;
			}
		}
	return n;
}

/* S-15.151: while an image arrives or is written, the screen names one
 * target: the transfer's own, and no "A write replaces" line. */
static void test_rec_one_target(void)
{
	unsigned slot = 0;

	/* in place: the running slot, slot 1 */
	rec_base();
	rst.slot[1].good = false;
	rst.home.other_failed = true;
	fr_rec_target(&rst);
	rp.phase = FR_PH_WRITING;
	rp.flags = FR_BEGIN_F_RUNNING;
	rp.w.way = FR_WAY_IN_PLACE;
	rp.w.target = 0;
	rp.w.state = FR_WS_SLOT;
	rp.w.n = 0x4000u;
	rec_draw(false);
	CHECK(target_rows(&slot) == 1u && slot == 1u);
	CHECK(!anywhere("replaces"));
	CHECK(has("recovery:in_place", NULL));
	/* receiving for it */
	rp.phase = FR_PH_RECEIVING;
	rp.plan_way = FR_WAY_IN_PLACE;
	rp.plan_target = 0;
	rp.len = 0x4000u;
	rp.got = 0x1000u;
	rec_draw(false);
	CHECK(target_rows(&slot) == 1u && slot == 1u);
	CHECK(!anywhere("replaces"));
	/* a plain write of slot 2, and receiving for it */
	rec_base();
	rp.phase = FR_PH_WRITING;
	rp.w.way = FR_WAY_PLAIN;
	rp.w.target = 1;
	rp.w.state = FR_WS_SLOT;
	rp.w.n = 0x4000u;
	rec_draw(false);
	CHECK(target_rows(&slot) == 1u && slot == 2u);
	CHECK(!anywhere("replaces"));
	rp.phase = FR_PH_RECEIVING;
	rp.plan_way = FR_WAY_PLAIN;
	rp.plan_target = 1;
	rp.len = 0x4000u;
	rec_draw(true);
	CHECK(target_rows(&slot) == 1u && slot == 2u);
	CHECK(!anywhere("replaces"));
	/* idle: the target line again */
	rp.phase = FR_PH_IDLE;
	rec_draw(true);
	CHECK(has("recovery:target", n2));
	CHECK(target_rows(&slot) == 1u && slot == 2u);
}

/*
 * S-15.151 in the rescue state (a write of the running slot left it bad):
 * a row says what a start reaches (S-02.084): the other slot at the next
 * restart (named), at the second (fallback), or that the slot must be
 * written again before a power-off (none, also with the selector
 * unreadable). No other row tells the user to restart.
 */
static void test_rec_rescue_rows(void)
{
	static const uint8_t phases[] = { FR_PH_IDLE, FR_PH_FAILED, FR_PH_RECEIVING, FR_PH_DONE };

	for (unsigned reach = 0; reach < 4u; reach++)
		for (unsigned ph = 0; ph < ARRAY_LEN(phases); ph++) {
			rec_base();
			rst.home.spoiled = true;
			rst.slot[0].good = false;
			rst.slot[0].has_front = rst.slot[0].has_desc = false;
			switch (reach) {
			case 0:		/* named: {01 01}, slot 2 good */
				rst.sel.index = 0x01;
				break;
			case 1:		/* fallback: {00 3F}, slot 2 good, slot 1 sure to fail */
				rst.sel.verified = 0x3F;
				break;
			case 2:		/* none: {00 01}, slot 2 bad */
				rst.slot[1].good = false;
				break;
			default:	/* none: the selector unreadable */
				rst.selector_ok = false;
				break;
			}
			fr_rec_target(&rst);
			CHECK(fr_rec_reach(&rst) == (reach == 0u ? FR_REACH_NAMED :
						     reach == 1u ? FR_REACH_FALLBACK : FR_REACH_NONE));
			rp.phase = phases[ph];
			rp.result = FR_WR_FLASH;
			rp.len = 0x4000u;
			rp.w.way = FR_WAY_PLAIN;
			rp.w.target = 1;
			rec_draw(false);
			if (reach < 2u) {
				CHECK(has("recovery:damaged:other", s1));
				CHECK(!has("recovery:damaged:rewrite", s1));
				CHECK(row_with((const char *const[]){ "slot 1", "damaged",
					       reach == 0u ? "a restart" : "2nd restart", NULL }));
			} else {
				CHECK(has("recovery:damaged:rewrite", s1));
				CHECK(!has("recovery:damaged:other", s1));
			}
			/* "restart" nowhere but in the line of what a restart boots */
			for (unsigned i = 0; i < nrows; i++)
				if (!s15t_word_in(rows[i], "damaged", NULL) || reach >= 2u)
					CHECK(!s15t_word_in(rows[i], "restart*", NULL));
			CHECK(!anywhere("as before"));
		}
}

/*
 * S-15.151 while the power-off is held (S-02.084): a row says the unit must
 * stay powered until a write has finished (recovery:held), and only then;
 * where the running slot was written and read back good but the selector
 * is not settled on it, a row says it must be written again
 * (recovery:unsettled). Checked by words until the vectors carry the
 * tokens. Not while a write runs.
 */
static const char *const held_words[] = { "keep|stay", "power*", "write", "finish*", NULL };
static const char *const unsettled_words[] = { "slot", "written", "not", "boot slot",
					       "again", NULL };

static void test_rec_held_rows(void)
{
	static const uint8_t phases[] = { FR_PH_IDLE, FR_PH_FAILED, FR_PH_RECEIVING, FR_PH_DONE,
					  FR_PH_WRITING };

	for (unsigned c = 0; c < 5u; c++)
		for (unsigned ph = 0; ph < ARRAY_LEN(phases); ph++) {
			bool held, unsettled;

			rec_base();
			rst.home.spoiled = true;
			rst.slot[1].good = false;	/* slot 2 bad */
			rst.slot[1].has_front = rst.slot[1].has_desc = false;
			switch (c) {
			case 0:		/* slot 1 damaged, {00 01}: held */
				rst.slot[0].good = false;
				break;
			case 1:		/* slot 1 good, unsettled, FF FF: held */
				rst.home.unsettled = true;
				rst.sel.index = 0xFF;
				rst.sel.verified = 0xFF;
				break;
			case 2:		/* slot 1 good, unsettled, {00 FF}: held */
				rst.home.unsettled = true;
				rst.sel.verified = 0xFF;
				break;
			case 3:		/* slot 1 good, unsettled, {00 01}: reached */
				rst.home.unsettled = true;
				break;
			default:	/* slot 1 good, settled: no state */
				rst.sel.verified = 0xFF;
				break;
			}
			fr_rec_target(&rst);
			held = c < 3u;
			unsettled = c >= 1u && c <= 3u;
			CHECK(fr_rec_held(&rst) == held);
			CHECK(fr_rec_rescue(&rst) == (c < 4u));
			rp.phase = phases[ph];
			rp.result = FR_WR_SELECTOR;
			rp.len = 0x4000u;
			rp.w.way = FR_WAY_IN_PLACE;
			rp.w.target = 0;
			rec_draw(false);
			if (phases[ph] == FR_PH_WRITING) {
				CHECK(!anywhere("finish*"));
				continue;
			}
			CHECK(has("recovery:held", NULL) == held);
			CHECK(row_with(held_words) == held);
			/* written but not the boot slot, while held */
			if (held && unsettled) {
				CHECK(has("recovery:unsettled", s1));
				CHECK(!has("recovery:damaged:rewrite", s1));
			} else {
				CHECK(!row_with(unsettled_words));
			}
			if (c == 0u)
				CHECK(has("recovery:damaged:rewrite", s1));
		}
}

/* Results 15 and 16 (S-02.093) on the screen */
static void test_rec_new_results(void)
{
	/* 15 as a start's refusal for the running slot's request: the default
	 * target still stands; and as a refused BEGIN's result */
	rec_base();
	rst.slot[1].good = false;
	fr_rec_target(&rst);
	CHECK(rst.run_refusal == FR_WR_TRY_OTHER && rst.target == 1u);
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_TRY_OTHER;
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "no write|refus*|cannot write|not written", "other",
					       NULL }));
	CHECK(!has("recovery:failed:selector", NULL));
	/* 17 and 18 as a refused write's result: a reason, not "as before" */
	rec_base();
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_READ;
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "no write|fail*", "unreadable", NULL }));
	rp.result = FR_WR_ONLY_GOOD;
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "no write", "image", "checked slot", NULL }));
	/* 16: a failure, the unit as before */
	rec_base();
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_CHANGED;
	rec_draw(false);
	CHECK(failed_shown());
	CHECK(!has("recovery:done", n2));
}

/* After a selector write that failed (S-02.093 status 11 and 14), where
 * "as before" may not hold: the failure and what holds. Results 12 and 13
 * are failures of the image; a start refused for 12 says why no write. */
/*
 * S-15.151: after a selector write that failed, the screen says of the
 * slots only what the survey found. "Both slots read good" shows only
 * when they do.
 */
static void test_rec_selector_survey(void)
{
	/* The running slot 2 written and read back good, slot 1 bad with a
	 * record sure to fail, the settling left {00 02}: the first stage
	 * falls back to slot 2. Not held; a row says so. */
	rec_base();
	rst.running.slot = 1;
	rst.home.spoiled = true;
	rst.home.unsettled = true;
	rst.slot[0].good = false;
	rst.slot[0].has_front = rst.slot[0].has_desc = false;
	rst.slot[0].rec.tag = FR_TAG;
	rst.slot[0].rec.length = 0x1000u;
	rst.sel.index = 0x00;
	rst.sel.verified = 0x02;
	fr_rec_target(&rst);
	CHECK(fr_rec_rescue(&rst) && !fr_rec_held(&rst));
	CHECK(fr_rec_reach(&rst) == FR_REACH_FALLBACK);
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_SELECTOR;
	rec_draw(false);
	CHECK(!anywhere("both slots"));
	CHECK(!has("recovery:held", NULL));
	CHECK(row_with((const char *const[]){ "slot 2", "written", "2nd restart", NULL }));
	CHECK(!anywhere("as before"));

	/* The same with the selector naming slot 2 unverified: a restart
	 * boots it. */
	rst.sel.index = 0x01;
	rst.sel.verified = 0xFF;
	fr_rec_target(&rst);
	CHECK(fr_rec_reach(&rst) == FR_REACH_NAMED && !fr_rec_held(&rst));
	rec_draw(false);
	CHECK(!anywhere("both slots"));
	CHECK(row_with((const char *const[]){ "slot 2", "written", "restart boots it", NULL }));

	/* Outside that state: the running slot 1 bad with its front intact,
	 * slot 2 written and read back good, its selector write failed and
	 * the selector reads {01 FF}: a restart boots slot 2. */
	rec_base();
	rst.slot[0].good = false;
	rst.sel.index = 0x01;
	rst.sel.verified = 0xFF;
	fr_rec_target(&rst);
	CHECK(!fr_rec_rescue(&rst));
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_SELECTOR;
	rec_draw(false);
	CHECK(!anywhere("both slots"));
	CHECK(has("recovery:failed:selector", NULL));
	CHECK(row_with((const char *const[]){ "restart boots", "slot 2", "checked", NULL }));

	/* ... and with the selector still naming the bad slot 1 as trusted:
	 * no good slot is named. */
	rst.sel.index = 0x00;
	rst.sel.verified = 0x01;
	fr_rec_target(&rst);
	rec_draw(false);
	CHECK(!anywhere("both slots"));
	CHECK(has("recovery:failed:selector", NULL));
	CHECK(row_with((const char *const[]){ "no checked slot", "write again", NULL }));

	/* Both good: the line it had. */
	rec_base();
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_SELECTOR;
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "both slots", "checked", NULL }));
}

static void test_rec_failed_selector(void)
{
	static const uint8_t sel_results[] = { FR_WR_SELECTOR, FR_WR_SELECT_FIRST };
	static const uint8_t image_results[] = { FR_WR_FRONT };

	for (unsigned i = 0; i < ARRAY_LEN(sel_results); i++) {
		rec_base();
		rp.phase = FR_PH_FAILED;
		rp.result = sel_results[i];
		rec_draw(false);
		CHECK(has("recovery:failed:selector", NULL));
		CHECK(!anywhere("as before"));
	}
	for (unsigned i = 0; i < ARRAY_LEN(image_results); i++) {
		rec_base();
		rp.phase = FR_PH_FAILED;
		rp.result = image_results[i];
		rec_draw(true);
		CHECK(failed_shown());
		CHECK(!has("recovery:failed:selector", NULL));
		CHECK(anywhere("failed"));
		CHECK(has("recovery:target", n2));
	}
	/* a start refused because the running slot, good, holds no front */
	rec_base();
	rst.slot[0].has_front = false;
	fr_rec_target(&rst);
	CHECK(rst.target == FR_NO_SLOT);
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "no write", "running slot", "front", NULL }));
	CHECK(!has("recovery:target", n1) && !has("recovery:target", n2));
	CHECK(!anywhere("image's"));
}

static void test_rec_refusals(void)
{
	/* the running slot not known */
	rec_base();
	rst.running.established = false;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(row_with((const char *const[]){ "no write", "running", "unknown", NULL }));
	CHECK(!has("recovery:target", n1) && !has("recovery:target", n2));
	/* not the selected one */
	rec_base();
	rst.sel.index = 0x01;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(row_with((const char *const[]){ "no write", "restart", "once", NULL }));
	CHECK(has("recovery:running", s1) && has("recovery:selected", s2));
	CHECK(!anywhere("cannot tell"));
	CHECK(!has("recovery:target", n1) && !has("recovery:target", n2));
	/* verified 00: a restart settles it */
	rec_base();
	rst.sel.verified = 0x00;
	fr_rec_target(&rst);
	rec_draw(false);
	CHECK(has("recovery:refused:unverified", NULL));
	/* the selected slot bad, its front not intact (status 5) */
	rec_base();
	rst.slot[0].good = false;
	rst.slot[0].has_front = false;
	fr_rec_target(&rst);
	CHECK(rst.refusal == FR_WR_SELECTED_BAD);
	rec_draw(true);
	CHECK(row_with((const char *const[]){ "no write", "boot slot", "fails", "change", NULL }));
	CHECK(has("recovery:refused:selected_bad", NULL));
	CHECK(soft_is("|||Boot slot") && rs.soft_ink[3] == FR_INK_ACC);
	CHECK(has("recovery:slot:bad", s1));
	CHECK(!has("recovery:target", n2));
	/* bad with its front intact: a write goes (S-02.084) */
	rec_base();
	rst.slot[0].good = false;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(has("recovery:target", n2));
	CHECK(has("recovery:slot:bad", s1));
}

static void test_rec_transfer(void)
{
	static const char *const got[] = { "72", NULL };

	/* receiving: how much has come, for the slot it goes to */
	rec_base();
	rp.phase = FR_PH_RECEIVING;
	rp.len = 0x23456u;
	rp.got = 0x12000u;		/* 72 KiB of 141 */
	rp.plan_way = FR_WAY_PLAIN;
	rp.plan_target = 1;
	rec_draw(true);
	CHECK(row_with((const char *const[]){ "72", "slot 2", NULL }));
	CHECK(strcmp(body(), "Receiving 51%|72 of 141 KiB for Slot 2") == 0);
	/* its bar, filled got of len */
	CHECK(rs.bar_row == 3u && rs.bar_pm == (unsigned)(0x12000u * 1000u / 0x23456u));
	CHECK(has("recovery:slot:good", s2));
	(void)got;
	rp.flags = FR_BEGIN_F_RUNNING;
	rp.plan_way = FR_WAY_SELECT_FIRST;
	rp.plan_target = 0;
	rec_draw(true);
	CHECK(row_with((const char *const[]){ "72", "slot 1", NULL }));

	/* writing, plain: the slot, the progress, the power */
	rec_base();
	rp.phase = FR_PH_WRITING;
	rp.w.way = FR_WAY_PLAIN;
	rp.w.target = 1;
	rp.w.state = FR_WS_SLOT;
	rp.w.n = 0x4000u;
	rp.w.pos = 0x2000u;
	rec_draw(true);
	CHECK(has("recovery:writing", s2));
	CHECK(row_with((const char *const[]){ "writing", "slot 2", NULL }));
	CHECK(rs.bar_row != 0u);
	CHECK(rs.bar_pm == fr_writer_progress(&rp.w) && rs.bar_pm > 0u);
	CHECK(shows("Slot 2 being written") && !has("recovery:slot:good", s2));
	/* select first: the same */
	rp.w.way = FR_WAY_SELECT_FIRST;
	rp.w.target = 0;
	rec_draw(true);
	CHECK(has("recovery:writing", s1));
	CHECK(row_with((const char *const[]){ "writing", "slot 1", NULL }));

	/* in place: the slot, the power, that a cut leaves nothing that starts,
	 * and no progress */
	rec_base();
	rst.slot[1].good = false;
	fr_rec_target(&rst);
	rp.phase = FR_PH_WRITING;
	rp.w.way = FR_WAY_IN_PLACE;
	rp.w.target = 0;
	rp.w.state = FR_WS_SLOT;
	rp.w.n = 0x4000u;
	rp.w.pos = 0;
	rec_draw(true);
	CHECK(has("recovery:writing", s1));
	CHECK(row_with((const char *const[]){ "writing", "slot 1", NULL }));
	CHECK(row_with((const char *const[]){ "cut|power cut|power-off", "start*", NULL }));
	CHECK(rs.bar_row == 0u);
	CHECK(!anywhere("%") && !anywhere("0%"));

	/* done: the slot written and that a restart boots it */
	rec_base();
	rp.phase = FR_PH_DONE;
	rp.w.way = FR_WAY_PLAIN;
	rp.w.target = 1;
	rp.w.state = FR_WS_DONE;
	rp.w.result = FR_WR_OK;
	rec_draw(true);
	CHECK(has("recovery:done", n2));
	rp.w.way = FR_WAY_SELECT_FIRST;
	rp.w.target = 0;
	rec_draw(true);
	CHECK(has("recovery:done", n1));
	rp.w.way = FR_WAY_IN_PLACE;
	rec_draw(true);
	CHECK(has("recovery:done", n1));
	CHECK(!has("recovery:failed", NULL));

	/* failed writes: the failure and that the unit boots as before */
	{
		static const uint8_t results[] = { FR_WR_FLASH, FR_WR_READBACK, FR_WR_HASH };

		for (unsigned i = 0; i < ARRAY_LEN(results); i++) {
			rec_base();
			rp.phase = FR_PH_FAILED;
			rp.result = results[i];
			rec_draw(true);
			CHECK(failed_shown());
			CHECK(!has("recovery:done", n2));
		}
	}
}

/* A write of the running slot that did not end well, the slot bad: for as
 * long as recovery runs, in place of "as before", that it must be written
 * again before a power-off, or that a restart boots the other slot. */
static void test_rec_damaged(void)
{
	static const uint8_t phases[] = { FR_PH_FAILED, FR_PH_IDLE, FR_PH_RECEIVING };

	for (unsigned moved = 0; moved < 2u; moved++)
		for (unsigned i = 0; i < ARRAY_LEN(phases); i++) {
			rec_base();
			rst.home.spoiled = true;
			rst.home.moved = moved != 0u;
			rst.slot[0].good = false;
			rst.slot[0].has_front = false;
			rst.slot[0].has_desc = false;
			if (moved)
				rst.sel.index = 0x01;
			else
				rst.slot[1].good = false;
			fr_rec_target(&rst);
			CHECK(rst.refusal == FR_WR_OK);
			rp.phase = phases[i];
			rp.result = FR_WR_FLASH;
			rp.len = 0x4000u;
			rec_draw(false);
			CHECK(!anywhere("as before") && !anywhere("unchanged"));
			if (moved)
				CHECK(row_with((const char *const[]){ "restart*", "other|slot 2", NULL }));
			else
				CHECK(row_with((const char *const[]){ "again", "power-off|power", NULL }));
			if (phases[i] == FR_PH_FAILED)
				CHECK(anywhere("fail*"));
		}
}

static void test_rec_why(void)
{
	rec_base();
	rst.why = FR_WHY_CHECK;
	rec_draw(false);
	CHECK(has("recovery:check", NULL));
	CHECK(has("chord:recovery", NULL));
	rec_base();
	rst.why = FR_WHY_COUNT;
	rec_draw(false);
	CHECK(!has("recovery:check", NULL));
	CHECK(row_with((const char *const[]){ "three|3", "start*", "finish*", NULL }));
	CHECK(has("chord:recovery", NULL));
}

/*
 * S-15.151 for a trial and a select (S-02.093): the trial asked for while
 * the image arrives; the slot written for one trial start, and how to get
 * back, once it is written; the trial start's line in the tried slot's own
 * recovery, with the keys that keep it; the select's line; one target line
 * throughout.
 */
static void test_rec_trial(void)
{
	static const char *const off_on[] = { "if", "off and on", "slot 1", "boots", NULL };
	unsigned slot = 0;

	/* announced: receiving for slot 2, slot 1 runs */
	rec_base();
	rp.phase = FR_PH_RECEIVING;
	rp.flags = FR_BEGIN_F_TRIAL;
	rp.plan_way = FR_WAY_TRIAL;
	rp.plan_target = 1;
	rp.len = 0x4000u;
	rp.got = 0x1000u;
	rec_draw(true);
	CHECK(row_with((const char *const[]){ "trial", "starts once", NULL }));
	CHECK(target_rows(&slot) == 1u && slot == 2u);
	CHECK(!anywhere("replaces"));
	CHECK(!anywhere("change"));
	/* written: the slot, the progress, the power */
	rp.phase = FR_PH_WRITING;
	rp.w.way = FR_WAY_TRIAL;
	rp.w.target = 1;
	rp.w.state = FR_WS_SLOT;
	rp.w.n = 0x4000u;
	rp.w.pos = 0x1000u;
	rec_draw(true);
	CHECK(has("recovery:writing", s2));
	CHECK(target_rows(&slot) == 1u && slot == 2u);
	CHECK(rs.bar_row != 0u);
	/* done: the selector {FF FF}, slot 2 tried */
	rst.sel.index = 0xFF;
	rst.sel.verified = 0xFF;
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	fr_rec_target(&rst);
	rp.phase = FR_PH_DONE;
	rp.w.state = FR_WS_DONE;
	rp.w.result = FR_WR_OK;
	rec_draw(true);
	CHECK(has("recovery:trial:written", n2) && !has("recovery:trial:written", n1));
	CHECK(shows("Restart to try it"));
	CHECK(row_with(off_on));
	CHECK(shows("Slot 2 WB v1.3.0 tried boot slot"));
	/* the other order: slot 2 runs, slot 1 is tried */
	rec_base();
	rst.running.slot = 1;
	rst.sel.index = 0x01;
	fr_rec_target(&rst);
	rp.phase = FR_PH_RECEIVING;
	rp.flags = FR_BEGIN_F_TRIAL;
	rp.plan_way = FR_WAY_TRIAL;
	rp.plan_target = 0;
	rp.len = 0x4000u;
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "trial", "starts once", NULL }));
	CHECK(target_rows(&slot) == 1u && slot == 1u);

	/* a trial start: slot 2 tried and running, slot 1 good and selected
	 * with verified 01; the line in place of the refusal, with the keys */
	rec_base();
	rst.running.slot = 1;
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	fr_rec_target(&rst);
	CHECK(rst.refusal == FR_WR_NOT_SELECTED && rst.select_target == 1u);
	rec_draw(true);
	CHECK(line_is("Trial start of Slot 2: to keep it, M4 then M2."));
	CHECK(!anywhere("no write"));
	CHECK(shows("Slot 2 WB v1.3.0 tried running"));
	CHECK(has("recovery:running", s2) && has("recovery:selected", s1));
	CHECK(!has("recovery:target", n1) && !has("recovery:target", n2));

	/* from the old front, slot 2 tried and started: the target line, no
	 * trial start; not started: 21 */
	rec_base();
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	fr_rec_target(&rst);
	CHECK(rst.select_target == FR_NO_SLOT && rst.select_refusal == FR_WR_NOT_STARTED);
	rec_draw(true);
	CHECK(shows("Slot 2 WB v1.3.0 tried") && !anywhere("started"));
	rst.slot[1].started = true;
	fr_rec_target(&rst);
	CHECK(rst.select_target == 1u && rst.target == 1u);
	rec_draw(true);
	CHECK(shows("Slot 2 WB v1.3.0 tried, started"));
	CHECK(!anywhere("trial start"));
	CHECK(has("recovery:target", n2));
	/* the select announced, then written, then done */
	rp.phase = FR_PH_RECEIVING;
	rp.flags = FR_BEGIN_F_SELECT;
	rp.plan_way = FR_WAY_SELECT;
	rp.plan_target = 1;
	rp.len = 0x4000u;
	rp.got = 0x2000u;
	rec_draw(false);
	CHECK(shows("Slot 2 (tried) will be kept") && !shows("Slot 1 (tried)"));
	CHECK(!has("recovery:selected", s2));
	CHECK(target_rows(&slot) == 1u && slot == 2u);
	rp.phase = FR_PH_WRITING;
	rp.w.way = FR_WAY_SELECT;
	rp.w.target = 1;
	rp.w.state = FR_WS_RECORD_ERASE;
	rp.w.n = 0x4000u;
	rec_draw(false);
	CHECK(has("recovery:writing", s2));
	CHECK(target_rows(&slot) == 1u && slot == 2u);
	rp.phase = FR_PH_DONE;
	rp.w.state = FR_WS_DONE;
	rp.w.result = FR_WR_OK;
	rec_draw(false);
	CHECK(shows("Done: Slot 2 kept as the boot slot"));
	CHECK(shows("Restart to start it"));
	CHECK(!shows("which was tried"));

	/* the refusals of S-02.093: 19 for a trial and a select, 20, 21, and
	 * 12 naming the trial as the way for a new front */
	rec_base();
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_TRIAL_STATE;
	rp.flags = FR_BEGIN_F_TRIAL;
	rec_draw(false);
	CHECK(failed_shown());
	CHECK(row_with((const char *const[]){ "fail*", "trial", "restart", NULL }));
	rp.flags = FR_BEGIN_F_SELECT;
	rec_draw(false);
	CHECK(failed_shown());
	CHECK(row_with((const char *const[]){ "fail*", "keep", "write", NULL }));
	rp.result = FR_WR_NOT_TRIED;
	rec_draw(false);
	CHECK(failed_shown());
	CHECK(row_with((const char *const[]){ "fail*", "tried", NULL }));
	rp.result = FR_WR_NOT_STARTED;
	rec_draw(false);
	CHECK(failed_shown());
	CHECK(row_with((const char *const[]){ "fail*", "tried slot", "not started", NULL }));
	rp.result = FR_WR_FRONT;
	rp.flags = 0;
	rec_draw(false);
	CHECK(row_with((const char *const[]){ "new front", "trial", NULL }));
}

/* ---- the screens with keys, the countdown, and every line's fit ---- */

static const uint16_t v_real[4] = { 1, 0, 10, 0 };	/* "v1.0.10", a real build's */

/* Slot b, the one not running, as a try or a switch tiers it. */
static void tier_b(unsigned tier)
{
	struct fr_slot_info *b = &rst.slot[1u - rst.running.slot];

	switch (tier) {
	case FR_TIER_FRONT:
		memset(b->desc.pin, 0x77, sizeof b->desc.pin);
		break;
	case FR_TIER_FOREIGN:
		b->has_front = false;
		break;
	case FR_TIER_BAD:
		b->good = false;
		b->has_front = false;
		b->has_desc = false;
		b->kind = FR_KIND_NONE;
		b->bootable = true;	/* switched to all the same, forced */
		break;
	default:
		break;
	}
}

/* rec_base(), with both slots' streams bootable (S-02.091). */
static void ui_base(void)
{
	rec_base();
	rst.slot[0].bootable = rst.slot[1].bootable = true;
	fr_rec_target(&rst);
}

/* The main screen's slot lines, each state the words for it; the bottom
 * row with and without the running image's descriptor. */
static void test_rec_main(void)
{
	static const uint16_t vte[4] = { 1000, 0, 20, 0 };

	ui_base();
	memcpy(rst.desc.bl_version, v_real, sizeof v_real);
	memcpy(rst.slot[0].desc.bl_version, v_real, sizeof v_real);
	want_foot = "USB v1.0.10 F25";
	rec_draw(true);
	CHECK(line_is("Slot 1 WB v1.0.10 checked running boot slot"));
	CHECK(line_is("Slot 2 WB v1.3.0 checked"));
	CHECK(line_is("USB v1.0.10 F25"));
	want_foot = "v1.0.10 F25";
	rec_draw(false);
	CHECK(line_is("v1.0.10 F25"));
	/* tried, tried and started, failed its check, and each kind */
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rec_draw(false);
	CHECK(line_is("Slot 2 WB v1.3.0 tried"));
	rst.slot[1].started = true;
	rec_draw(false);
	CHECK(line_is("Slot 2 WB v1.3.0 tried, started"));
	rst.slot[1].tried = rst.slot[1].started = false;
	rst.slot[1].kind = FR_KIND_NONE;
	rec_draw(false);
	CHECK(line_is("Slot 2 check failed"));
	rst.slot[1].good = true;
	rst.slot[1].has_desc = rst.slot[1].has_front = false;
	rst.slot[1].kind = FR_KIND_TE_BUILD;
	memcpy(rst.slot[1].te_version, vte, sizeof vte);
	rec_draw(false);
	CHECK(line_is("Slot 2 TE v1000.0.20 checked"));
	rst.slot[1].kind = FR_KIND_TE;
	rec_draw(false);
	CHECK(line_is("Slot 2 TE checked"));
	rst.slot[1].kind = FR_KIND_UNKNOWN;
	rec_draw(false);
	CHECK(line_is("Slot 2 ?? checked"));
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rec_draw(false);
	CHECK(line_is("Slot 2 ?? tried"));
	/* the running image's descriptor did not parse: the front's alone */
	ui_base();
	rst.own_desc = false;
	rec_draw(false);
	CHECK(line_is("F25"));
	/* the running slot not known: neither line says running */
	ui_base();
	rst.running.established = false;
	fr_rec_target(&rst);
	rec_draw(false);
	CHECK(line_is("Slot 1 WB v1.2.3 checked boot slot"));
	CHECK(line_is("Slot 2 WB v1.3.0 checked"));
}

/* The slot menu: a row and a soft key for each action that would start,
 * and only those, M2 on in the order of enum fr_act; the warning of an
 * action under its row, before any hold; M1's way back; how a key acts. */
static void test_rec_menu(void)
{
	static struct fr_ui ui;
	static const char off_on[] = "If it does not start, switch off and on: Slot 1 boots.";
	char want[256];

	memset(&ui, 0, sizeof ui);
	ui.screen = FR_UI_SLOTS;
	/* both good, slot 1 runs: try and switch */
	ui_base();
	rui = &ui;
	rec_draw(true);
	CHECK(strcmp(rs.head, "RECOVERY: BOOT SLOT") == 0);
	CHECK(strcmp(body(), "M2 Try Slot 2 once (suggested)|"
			     "If it does not start, switch off and on: Slot 1 boots.|"
			     "M3 Make Slot 2 the boot slot|A trial first is safer.") == 0);
	CHECK(soft_is("Back|Try once|Set boot slot|"));
	CHECK(has("recovery:action:try", n2) && has("recovery:action:switch", n2) &&
	      has("recovery:back", NULL) && has("recovery:hold", NULL));
	CHECK(line_is("Hold a key for 5 s to confirm. USB v1.2.3 F25"));
	for (unsigned k = 0; k < 4u; k++)
		CHECK(rs.soft_ink[k] == FR_INK_TEXT);
	/* slot 2 tried and started: keep it, which makes it the boot slot, so
	 * no switch */
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rst.slot[1].started = true;
	rst.slot[1].has_log = true;
	rst.slot[1].log0 = 0xFCu;
	fr_rec_target(&rst);
	rec_draw(true);
	snprintf(want, sizeof want, "M2 Try Slot 2 once (suggested)|%s|M3 Keep Slot 2|"
		 "M4 Put Slot 2's record back", off_on);
	CHECK(strcmp(body(), want) == 0);
	CHECK(soft_is("Back|Try once|Keep|Put back"));
	CHECK(has("recovery:action:keep", s2) && has("recovery:action:put_back", n2));
	/* tried, not started: no keep, and the switch */
	rst.slot[1].started = false;
	rst.slot[1].log0 = 0xFDu;
	rec_draw(true);
	snprintf(want, sizeof want, "M2 Try Slot 2 once (suggested)|%s|"
		 "M3 Make Slot 2 the boot slot|A trial first is safer.|"
		 "M4 Put Slot 2's record back", off_on);
	CHECK(strcmp(body(), want) == 0);
	CHECK(soft_is("Back|Try once|Set boot slot|Put back"));
	/* the rows and the soft keys are what the keys stand for, over slot
	 * 2's states; the switch is left out exactly where the keep shows */
	for (unsigned v = 0; v < 16u; v++) {
		struct fr_act_plan sw;
		bool keep;

		ui_base();
		rst.slot[1].good = (v & 1u) != 0u;
		rst.slot[1].tried = !rst.slot[1].good && (v & 2u) != 0u;
		rst.slot[1].started = rst.slot[1].tried && (v & 4u) != 0u;
		rst.slot[1].has_log = true;
		rst.slot[1].log0 = rst.slot[1].started ? 0xFCu : 0xFDu;
		rst.sel.index = (v & 8u) ? 0x01u : 0x00u;
		fr_rec_target(&rst);
		rec_draw(true);
		for (unsigned k = 1; k < 4u; k++) {
			static const char *const word[] = { "", "Try", "Make", "Keep", "Put" };
			const uint8_t act = fr_ui_act(&rst, k);
			char row[24];

			snprintf(row, sizeof row, "M%u %s Slot", k + 1u, word[act]);
			CHECK((rs.soft[k][0] != '\0') == (act != FR_ACT_NONE));
			CHECK(act == FR_ACT_NONE || shows(row));
		}
		keep = shows(" Keep Slot 2");
		fr_rec_act(&rst, FR_ACT_SWITCH, true, &sw);
		CHECK(keep == fr_ui_offers(&rst, FR_ACT_KEEP));
		CHECK(shows(" Make Slot 2") == (sw.status == FR_WR_OK && !keep));
	}
	/* slot 2 runs, slot 1 bad and holding no stream: a try alone, and why
	 * no more, with room for both notes */
	ui_base();
	rst.running.slot = 1;
	rst.sel.index = 0x01;
	rst.slot[0].good = false;
	rst.slot[0].bootable = false;
	rst.slot[0].has_desc = rst.slot[0].has_front = false;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(shows("M2 Try Slot 1 once") && !shows("Make"));
	CHECK(line_is("Slot 1 holds nothing that starts."));
	CHECK(has("recovery:hold", NULL));
	/* a trial start: slot 2 tried and runs, slot 1 trusted: keep slot 2,
	 * the running slot; no try or switch, slot 1 already starts */
	ui_base();
	rst.running.slot = 1;
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rst.slot[1].has_log = true;
	rst.slot[1].log0 = 0xFDu;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(strcmp(body(), "M2 Keep Slot 2, the running slot|Slot 1 is the boot slot already.") == 0);
	CHECK(soft_is("Back|Keep||"));
	/* a try written, not started: slot 2 named once; no room for both
	 * notes, and the slot's wins */
	ui_base();
	rst.sel.index = 0xFF;
	rst.sel.verified = 0xFF;
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rst.home.trial = true;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(shows("Slot 2 starts once at the next start."));
	CHECK(shows("Put Slot 2's record back"));
	/* the running slot not known */
	ui_base();
	rst.running.established = false;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(strcmp(body(), "No write: running slot unknown.") == 0);
	CHECK(soft_is("Back|||") && !has("recovery:hold", NULL));
	/* an action that did not start: why, on the main screen it leads to */
	ui_base();
	ui.screen = FR_UI_MAIN;
	ui.refusal = FR_WR_FLASH;
	rec_draw(true);
	CHECK(line_is("Failed: flash write; write again.") && rs.row[2].ink == FR_INK_ERROR);
	ui.screen = FR_UI_SLOTS;
	ui.refusal = FR_WR_OK;
	/* nothing at all to choose: the selector could not be read */
	ui_base();
	rst.read_error = true;
	fr_rec_target(&rst);
	rec_draw(true);
	CHECK(shows("Nothing to choose for Slot 2.") && soft_is("Back|||"));
	CHECK(!has("recovery:hold", NULL));
	/* while a write runs, the main screen whatever the keys' screen */
	ui_base();
	rp.phase = FR_PH_WRITING;
	rp.w.way = FR_WAY_PLAIN;
	rp.w.target = 1;
	rp.w.state = FR_WS_SLOT;
	rp.w.n = 0x4000u;
	rec_draw(true);
	CHECK(strcmp(rs.head, "RECOVERY") == 0 && soft_is("|||"));
	rui = NULL;
}

/* The key whose cell stands for act, as the menu has it now. */
static uint8_t cell_of(uint8_t act)
{
	for (uint8_t k = 1; k < 4u; k++)
		if (fr_ui_act(&rst, k) == act)
			return k;
	return 0;
}

/* Each action at each tier: what its row warns of before the hold, and its
 * sheet: the question, what will be done, the warnings, the hold's bar and
 * its fill of the key's cell, M1's Cancel. */
static void test_rec_confirm(void)
{
	static struct fr_ui ui;
	static const struct {
		uint8_t act, tier;
		const char *note, *word;
		bool red;
		const char *title, *t[3];
	} cs[] = {
#define TRY_NOTE "If it does not start, switch off and on: Slot 1 boots."
#define TRY_WARN "If it fails, switch off and on: Slot 1 boots."
		{ FR_ACT_TRY, FR_TIER_SAME, TRY_NOTE, "", false, "Try Slot 2 once?",
		  { "Slot 2 (v1.3.0) starts once, as a trial.", TRY_WARN, NULL } },
		{ FR_ACT_TRY, FR_TIER_FRONT, TRY_NOTE, "another front", false, "Try Slot 2 once?",
		  { "Slot 2 (v1.3.0) starts once, as a trial.",
		    "Another front: recovery may not open.", TRY_WARN } },
		{ FR_ACT_TRY, FR_TIER_FOREIGN, TRY_NOTE, "not waffle-boot", false, "Try Slot 2 once?",
		  { "Slot 2 (v1.3.0) starts once, as a trial.",
		    "Not waffle-boot: no recovery from it.", TRY_WARN } },
		{ FR_ACT_TRY, FR_TIER_BAD, TRY_NOTE, "check failed", false, "Try Slot 2 once?",
		  { "Slot 2 starts once, as a trial.",
		    "Its check failed: it may not start.", TRY_WARN } },
		{ FR_ACT_SWITCH, FR_TIER_SAME, "A trial first is safer.", "", false,
		  "Make Slot 2 the boot slot?",
		  { "Slot 2 (v1.3.0) will be the boot slot.", "A trial first is safer.", NULL } },
		{ FR_ACT_SWITCH, FR_TIER_FRONT, "Try it once first: recovery may not open from it.",
		  "another front", false, "Make Slot 2 the boot slot?",
		  { "Slot 2 (v1.3.0) will be the boot slot.",
		    "Another front: recovery may not open.", "Try it once first." } },
		{ FR_ACT_SWITCH, FR_TIER_FOREIGN, "Try it once first: no recovery from it.",
		  "not waffle-boot", true, "Make Slot 2 the boot slot?",
		  { "Slot 2 (v1.3.0) will be the boot slot.",
		    "Not waffle-boot: no recovery from it.", "Try it once first." } },
		{ FR_ACT_SWITCH, FR_TIER_BAD, "Maybe no way back without a flash programmer.",
		  "check failed", true, "Make Slot 2 the boot slot?",
		  { "Slot 2 will be the boot slot.",
		    "Its check failed: nothing will check it again.",
		    "Maybe no way back without a flash programmer." } },
	};

	memset(&ui, 0, sizeof ui);
	rui = &ui;
	for (unsigned i = 0; i < ARRAY_LEN(cs); i++) {
		struct fr_act_plan plan;
		char row[64];
		unsigned n = 1;

		ui_base();
		tier_b(cs[i].tier);
		fr_rec_target(&rst);
		fr_rec_act(&rst, cs[i].act, true, &plan);
		CHECK(plan.status == FR_WR_OK && plan.tier == cs[i].tier);
		ui.cell = cell_of(cs[i].act);
		CHECK(ui.cell != 0u);
		/* before the hold: its row and the warning right under it */
		ui.screen = FR_UI_SLOTS;
		rec_draw(true);
		snprintf(row, sizeof row, "M%u ", ui.cell + 1u);
		for (unsigned k = 2; k + 1u < rs.nrows; k++)
			if (strncmp(laid[k].plain, row, 3) == 0) {
				const size_t w = strlen(cs[i].word), l = strlen(laid[k].plain);

				CHECK(l > w && strcmp(laid[k].plain + l - w, cs[i].word) == 0);
				CHECK(strcmp(laid[k + 1u].plain, cs[i].note) == 0);
				CHECK((rs.row[k + 1u].ink == FR_INK_ERROR) == cs[i].red);
				n = 0;
			}
		CHECK(n == 0u);
		CHECK(rs.soft_ink[ui.cell] == (cs[i].red ? FR_INK_ERROR : FR_INK_TEXT));
		/* the hold */
		ui.screen = FR_UI_HOLD;
		ui.act = cs[i].act;
		ui.hold_pm = (uint16_t)(i * 120u);
		rec_draw(true);
		CHECK(rs.sheet != 0u && strcmp(laid_sheet[0].plain, cs[i].title) == 0);
		for (n = 0; n < 3u && cs[i].t[n] != NULL; n++)
			CHECK(rs.sheet > n + 1u && strcmp(laid_sheet[1u + n].plain, cs[i].t[n]) == 0);
		CHECK(rs.sheet == n + 1u);
		CHECK(rs.hold_cell == ui.cell && rs.hold_pm == ui.hold_pm);
		CHECK(strcmp(rs.soft[0], "Cancel") == 0 && strcmp(rs.soft[ui.cell], "Keep holding") == 0);
		for (unsigned k = 1; k < 4u; k++)
			CHECK(k == ui.cell || rs.soft[k][0] == '\0');
		CHECK(rs.soft_ink[0] == FR_INK_TEXT && rs.soft_ink[ui.cell] == FR_INK_ERROR);
		CHECK(has("recovery:confirm", NULL) && has("recovery:back", NULL));
		CHECK(cs[i].act != FR_ACT_TRY || has("recovery:will:try", n2));
		CHECK(cs[i].act != FR_ACT_SWITCH || has("recovery:will:switch", n2));
		CHECK((cs[i].tier == FR_TIER_FRONT) == has("recovery:tier:front", NULL));
		CHECK((cs[i].tier == FR_TIER_FOREIGN) == has("recovery:tier:foreign", NULL));
		CHECK((cs[i].tier == FR_TIER_BAD) == has("recovery:tier:bad", NULL));
	}
	/* keep and put back of a tried slot 2; keep of the running slot 2 in
	 * its trial start */
	ui_base();
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	rst.slot[1].started = true;
	fr_rec_target(&rst);
	ui.act = FR_ACT_KEEP;
	ui.cell = cell_of(FR_ACT_KEEP);
	ui.hold_pm = 990;
	rec_draw(true);
	CHECK(line_is("Keep Slot 2?") && line_is("Slot 2 will be kept as the boot slot."));
	CHECK(rs.sheet == 2u && ui.cell == 2u && has("recovery:will:keep", s2));
	ui.act = FR_ACT_PUT_BACK;
	ui.cell = cell_of(FR_ACT_PUT_BACK);
	ui.hold_pm = 0;
	rec_draw(true);
	CHECK(line_is("Put Slot 2's record back?"));
	CHECK(line_is("Slot 2's record goes back: checked again.") && line_is("Starts are unchanged."));
	CHECK(rs.hold_pm == 0u && ui.cell == 3u && has("recovery:will:put_back", n2));
	ui_base();
	rst.running.slot = 1;
	rst.slot[1].good = false;
	rst.slot[1].tried = true;
	fr_rec_target(&rst);
	ui.act = FR_ACT_KEEP;
	ui.cell = cell_of(FR_ACT_KEEP);
	rec_draw(true);
	CHECK(line_is("Slot 2 will be kept as the boot slot."));
	/* slot 2 runs: a try of slot 1 falls back to slot 2 */
	ui_base();
	rst.running.slot = 1;
	rst.sel.index = 0x01;
	fr_rec_target(&rst);
	ui.act = FR_ACT_TRY;
	ui.cell = cell_of(FR_ACT_TRY);
	rec_draw(true);
	CHECK(line_is("Slot 1 (v1.2.3) starts once, as a trial."));
	CHECK(line_is("If it fails, switch off and on: Slot 2 boots."));
	rui = NULL;
}

/* S-02.084: the countdown before a host's write or action: what will be
 * written, how to stop it, the bar filling as the time goes. */
static void test_rec_countdown(void)
{
	static struct fr_ui ui;

	ui_base();
	rp.phase = FR_PH_COUNTDOWN;
	rp.w.way = FR_WAY_PLAIN;
	rp.w.target = 1;
	rp.has_version = true;
	memcpy(rp.version, v_real, sizeof v_real);
	for (unsigned left = 15; left >= 1u; left--) {
		char sec[12], want[160];
		const char *const vals[] = { "seconds", sec, NULL };

		snprintf(sec, sizeof sec, "%u", left);
		rp.count_left = (uint8_t)left;
		rp.count_pm = (uint16_t)(1000u - left * 1000u / 15u);
		rec_draw(true);
		CHECK(strcmp(rs.head, "RECOVERY") == 0);
		snprintf(want, sizeof want, "Slot 2: erased, then written with v1.0.10.|"
			 "Then it becomes the boot slot.|Starts in %u s|"
			 "Cancel, or switch the unit off, to stop it.", left);
		CHECK(strcmp(body(), want) == 0);
		CHECK(has("recovery:countdown", vals));
		CHECK(rs.bar_row == 5u && rs.bar_pm == rp.count_pm);
		CHECK(soft_is("Cancel|||") && rs.soft_ink[0] == FR_INK_TEXT);
	}
	/* the keys' screens give way to it */
	memset(&ui, 0, sizeof ui);
	ui.screen = FR_UI_HOLD;
	ui.act = FR_ACT_TRY;
	ui.cell = 1;
	rui = &ui;
	rec_draw(true);
	CHECK(strcmp(rs.head, "RECOVERY") == 0 && rs.sheet == 0u && soft_is("Cancel|||"));
	rui = NULL;
	/* forced */
	rp.flags = FR_BEGIN_F_FORCE;
	rec_draw(true);
	CHECK(line_is("Forced: refusals are off."));
	/* in place, with no version known */
	rp.flags = FR_BEGIN_F_RUNNING;
	rp.w.way = FR_WAY_IN_PLACE;
	rp.w.target = 0;
	rp.has_version = false;
	rec_draw(true);
	CHECK(line_is("Slot 1 (running) will be written in place."));
	CHECK(line_is("It is written with an image: no fallback."));
	/* a trial write */
	rp.flags = FR_BEGIN_F_TRIAL;
	rp.w.way = FR_WAY_TRIAL;
	rp.w.target = 1;
	rec_draw(true);
	CHECK(line_is("It is tried once at the next start."));
	CHECK(line_is("If it does not start, switch off and on: Slot 1 boots."));
	/* a select first */
	rp.flags = FR_BEGIN_F_RUNNING;
	rp.w.way = FR_WAY_SELECT_FIRST;
	rp.w.target = 0;
	rec_draw(true);
	CHECK(line_is("Running: Slot 2 becomes the boot slot first."));
	rp.w.way = FR_WAY_PLAIN;
	rec_draw(true);
	CHECK(line_is("Running: Slot 2 stays the boot slot."));
	/* an action from the host: a try, its tier's warning */
	rp.flags = 0;
	rp.w.way = FR_WAY_TRY;
	rp.w.target = 1;
	rp.tier = FR_TIER_FRONT;
	rp.count_left = 15;
	rp.count_pm = 0;
	rp.has_version = true;
	memcpy(rp.version, v_b, sizeof v_b);
	rec_draw(true);
	CHECK(line_is("Slot 2 (v1.3.0) starts once, as a trial."));
	CHECK(line_is("Another front: recovery may not open."));
	CHECK(line_is("Starts in 15 s"));
}

/* The done screen: what was done, how to start it, never a refusal of the
 * start's state; a request refused since the write, as what to do, first. */
static void test_rec_done(void)
{
	static const struct {
		uint8_t way, target;
		const char *did, *next;
	} ds[] = {
		{ FR_WAY_PLAIN, 1, "Done: Slot 2 written, now the boot slot.", "Restart to start it." },
		{ FR_WAY_SELECT_FIRST, 0, "Done: Slot 1 written, now the boot slot.",
		  "Restart to start it." },
		{ FR_WAY_TRIAL, 1, "Done: Slot 2 written for one trial.", "Restart to try it." },
		{ FR_WAY_TRY, 1, "Done: Slot 2 starts once, as a trial.", "Restart to try it." },
		{ FR_WAY_SWITCH, 1, "Done: Slot 2 is the boot slot.", "Restart to start it." },
		{ FR_WAY_KEEP, 1, "Done: Slot 2 kept as the boot slot.", "Restart to start it." },
		{ FR_WAY_SELECT, 1, "Done: Slot 2 kept as the boot slot.", "Restart to start it." },
		{ FR_WAY_PUT_BACK, 1, "Done: Slot 2's record is back: checked.", "" },
	};

	for (unsigned i = 0; i < ARRAY_LEN(ds); i++) {
		const bool trial = ds[i].way == FR_WAY_TRIAL || ds[i].way == FR_WAY_TRY;
		char want[256];

		ui_base();
		/* the selector after a write names the slot written */
		rst.sel.index = ds[i].target;
		rst.sel.verified = 0x00;
		fr_rec_target(&rst);
		CHECK(rst.target == FR_NO_SLOT);
		rp.phase = FR_PH_DONE;
		rp.made = true;
		rp.w.way = ds[i].way;
		rp.w.target = ds[i].target;
		rp.w.state = FR_WS_DONE;
		rp.w.result = FR_WR_OK;
		rec_draw(true);
		snprintf(want, sizeof want, "%s%s%s%s", ds[i].did, ds[i].next[0] != '\0' ? "|" : "",
			 ds[i].next,
			 trial ? "|If it does not start, switch off and on: Slot 1 boots." : "");
		CHECK(strcmp(body(), want) == 0 && rs.row[2].ink == FR_INK_OK);
		CHECK(soft_is("|||Boot slot"));
		rp.refused = FR_WR_NOT_SELECTED;
		rec_draw(true);
		CHECK(strcmp(laid[2].plain, "Restart before another write.") == 0 &&
		      rs.row[2].ink == FR_INK_ACC);
		CHECK(strcmp(laid[3].plain, ds[i].did) == 0);
		rp.refused = FR_WR_ALREADY;
		rec_draw(true);
		CHECK(strcmp(laid[2].plain, "Already the boot slot.") == 0);
		rp.refused = FR_WR_OK;
	}
	/* not shown in another phase */
	ui_base();
	rp.phase = FR_PH_FAILED;
	rp.result = FR_WR_FLASH;
	rp.refused = FR_WR_NOT_SELECTED;
	rec_draw(true);
	CHECK(!shows("Restart before another write"));
	/* a countdown stopped on the unit, and one its host left */
	rp.refused = FR_WR_OK;
	rp.result = FR_WR_CANCELED;
	rec_draw(true);
	CHECK(line_is("Canceled: nothing written.") && line_is("The unit starts as before."));
	rp.result = FR_WR_STOPPED;
	rec_draw(true);
	CHECK(line_is("Stopped: computer left; nothing written."));
}

/* S-18.004 with the most a screen says: the row of a device not identified
 * is there whenever one is left, and always on the idle screen. */
static void test_rec_unknown(void)
{
	for (unsigned why = 0; why < 2u; why++) {
		ui_base();
		rst.why = why != 0u ? FR_WHY_COUNT : FR_WHY_KEYS;
		rst.dev_how = FR_HO_HOW_UNKNOWN;
		rst.fs_n = 0xFFFFFFFFu;
		rst.fs_c = 0x49267EB8u;
		rec_draw(true);
		CHECK(line_is("Device not identified: n 4294967295, c 49267EB8"));
	}
}

/*
 * Every line a screen can show fits a row whole, with the version a real
 * build carries (v1.0.10) in both slots, the running image and an image
 * written: each refusal, as a failed write's result, an action's on the
 * main screen and a refused request's after a write; each way's lines while
 * counted down to, received, written and done, for either slot as the
 * target and either as running, forced or not, with and without a version;
 * each action's sheet at each tier; the menu in each state.
 * rec_draw() checks that no text is cut or over another and names no tool,
 * and the painter on every 31st screen.
 */
static void test_rec_fits(void)
{
	static struct fr_ui ui;

	paint_check = false;

	for (unsigned run = 0; run < 2u; run++) {
		const unsigned b = 1u - run;
		unsigned n = 0;

		/* refusals and results */
		for (unsigned rc = 0; rc <= FR_ST_DAMAGED; rc++) {
			if (rc > FR_WR_CANCELED && rc < FR_ST_BAD_REQUEST)
				continue;
			for (unsigned v = 0; v < 4u; v++) {
				ui_base();
				rst.running.slot = (uint8_t)run;
				rst.sel.index = (uint8_t)run;
				memcpy(rst.slot[0].desc.bl_version, v_real, sizeof v_real);
				memcpy(rst.slot[1].desc.bl_version, v_real, sizeof v_real);
				memcpy(rst.desc.bl_version, v_real, sizeof v_real);
				want_foot = "v1.0.10 F25";
				fr_rec_target(&rst);
				rp.made = (v & 1u) != 0u;
				rp.flags = (v & 2u) ? FR_BEGIN_F_SELECT : 0u;
				rp.phase = FR_PH_FAILED;
				rp.result = (uint8_t)rc;
				rec_draw(true);
				rp.phase = FR_PH_DONE;
				rp.w.way = FR_WAY_PLAIN;
				rp.w.target = (uint8_t)b;
				rp.refused = (uint8_t)rc;
				rec_draw(true);
				rp.phase = FR_PH_IDLE;
				memset(&ui, 0, sizeof ui);
				ui.screen = FR_UI_MAIN;
				ui.refusal = (uint8_t)rc;
				rui = &ui;
				rec_draw(true);
				rui = NULL;
				n += 3u;
			}
		}
		/* every way, every phase it shows in */
		for (unsigned way = FR_WAY_NONE; way <= FR_WAY_PUT_BACK; way++)
			for (unsigned t = 0; t < 2u; t++)
				for (unsigned v = 0; v < 4u; v++)
					for (unsigned tier = FR_TIER_NONE; tier <= FR_TIER_BAD; tier++) {
						static const uint8_t ph[] = { FR_PH_COUNTDOWN, FR_PH_RECEIVING,
									     FR_PH_WRITING, FR_PH_DONE };

						for (unsigned i = 0; i < ARRAY_LEN(ph); i++) {
							ui_base();
							rst.running.slot = (uint8_t)run;
							rst.sel.index = (uint8_t)run;
							fr_rec_target(&rst);
							rp.phase = ph[i];
							rp.flags = (v & 1u) ? FR_BEGIN_F_FORCE : 0u;
							rp.has_version = (v & 2u) != 0u;
							memcpy(rp.version, v_real, sizeof v_real);
							rp.tier = (uint8_t)tier;
							rp.count_left = 15;
							rp.w.way = (uint8_t)way;
							rp.w.target = (uint8_t)t;
							rp.w.act = way >= FR_WAY_TRY ? FR_ACT_TRY : FR_ACT_NONE;
							rp.w.n = 0x4000u;
							rp.w.state = ph[i] == FR_PH_DONE ? FR_WS_DONE : FR_WS_SLOT;
							rp.w.result = FR_WR_OK;
							rp.plan_way = (uint8_t)way;
							rp.plan_target = (uint8_t)t;
							rp.len = FR_LOG_IMAGE_MAX;
							rp.got = FR_LOG_IMAGE_MAX - 1u;
							rec_draw(true);
							n++;
						}
					}
		/* every action's sheet at every tier, and the menu */
		for (unsigned act = FR_ACT_TRY; act <= FR_ACT_PUT_BACK; act++)
			for (unsigned tier = FR_TIER_SAME; tier <= FR_TIER_BAD; tier++)
				for (unsigned tried = 0; tried < 3u; tried++) {
					ui_base();
					rst.running.slot = (uint8_t)run;
					rst.sel.index = (uint8_t)run;
					memcpy(rst.slot[b].desc.bl_version, v_real, sizeof v_real);
					tier_b(tier);
					if (tried != 0u && tier != FR_TIER_BAD) {
						rst.slot[b].good = false;
						rst.slot[b].tried = true;
						rst.slot[b].started = tried == 2u;
					}
					fr_rec_target(&rst);
					memset(&ui, 0, sizeof ui);
					ui.screen = FR_UI_HOLD;
					ui.cell = (uint8_t)(1u + act % 3u);
					ui.act = (uint8_t)act;
					ui.hold_pm = 500;
					rui = &ui;
					rec_draw(true);
					ui.screen = FR_UI_SLOTS;
					rec_draw(true);
					rui = NULL;
					n += 2u;
				}
		CHECK(n > 1000u);
	}
	paint_check = true;
}

/* S-13c.025: the logo line's band, window row by window row, 18 pixels
 * each, the text centered in dim gray on black, in the boot menu's body
 * face with its baseline on row 14. */
static void test_line(void)
{
	static const char text[] = "Loading recovery menu...";
	static uint8_t band[FR_LINE_BYTES];
	const struct ui_palette *p = ui_palette(UI_SCHEME_AMBER);
	struct ui_gfx g;
	unsigned bad = 0, dim = 0;
	int w;

	CHECK(FR_LINE_BYTES == FR_PANEL_LINE_BYTES && FR_LINE_BYTES == 17280u);
	memset(band, 0x5A, sizeof band);
	fr_paint_line(band, text);
	ui_gfx_init(&g, &m_ops, (int)FR_SCREEN_W, (int)FR_SCREEN_H);
	ui_gfx_set_size(&g, UI_SIZE_LARGE);
	ui_fill(&g, 0, 0, (int)FR_SCREEN_W, (int)FR_SCREEN_H, 0x0000u);
	w = ui_text_width(&g, UI_FACE_BODY, text, strlen(text));
	(void)ui_text(&g, (480 - w) / 2, 140 + 14 - ui_face_base(&g, UI_FACE_BODY), UI_FACE_BODY, text,
		      strlen(text), p->dim);
	for (unsigned r = 0; r < 480u; r++)
		for (unsigned dy = 0; dy < FR_LINE_H; dy++) {
			const uint8_t *q = band + 2u * (r * FR_LINE_H + dy);
			const uint16_t got = (uint16_t)(q[0] << 8 | q[1]);

			bad += got != px[140u + dy][479u - r];
			dim += got == S15_DIM;
		}
	CHECK(bad == 0u && dim != 0u);
	/* nothing of the text above or below the band */
	for (unsigned x = 0; x < 480u; x++)
		CHECK(px[139][x] == 0u && px[140u + FR_LINE_H][x] == 0u);
	CHECK(p->dim == S15_DIM && FR_LINE_Y == 140u && FR_PANEL_LINE_COL == 49u + 140u);
}

/* ---- the panel's sends (src/front/display/panel.c, S-13c.016 - S-13c.025) ----
 * A bus whose TE line, DMA and clock the test sets. */

enum { PE_CMD = 1, PE_DATA, PE_DMA, PE_STOP };

struct pev {
	uint8_t kind, cmd;
	uint32_t n;
	uint64_t t;
	const uint8_t *p;
};

static struct pbus {
	uint64_t now;
	uint32_t te_period, te_high;	/* TE high te_high us of each period; 0: none */
	uint32_t dma_us;		/* a DMA send's time; 0: it never ends */
	bool dma_error;
	bool dma_on;
	uint64_t dma_end;
	struct pev ev[8192];
	unsigned n;
} pb;

static void pb_put(uint8_t kind, uint8_t cmd, uint32_t n, const uint8_t *p)
{
	if (pb.n < ARRAY_LEN(pb.ev)) {
		pb.ev[pb.n].kind = kind;
		pb.ev[pb.n].cmd = cmd;
		pb.ev[pb.n].n = n;
		pb.ev[pb.n].t = pb.now;
		pb.ev[pb.n].p = p;
		pb.n++;
	}
}

static void pb_reset(void *ctx, bool high) { (void)ctx; (void)high; }
static void pb_select(void *ctx, bool on) { (void)ctx; (void)on; }
static void pb_cmd(void *ctx, uint8_t c) { (void)ctx; pb_put(PE_CMD, c, 0, NULL); }

static void pb_data(void *ctx, const uint8_t *p, size_t n)
{
	(void)ctx;
	pb_put(PE_DATA, 0, (uint32_t)n, p);
}

static bool pb_te(void *ctx)
{
	(void)ctx;
	return pb.te_period != 0u && pb.now % pb.te_period < pb.te_high;
}

static void pb_dma_start(void *ctx, const uint8_t *p, uint32_t n)
{
	(void)ctx;
	CHECK(!pb.dma_on);		/* started only on a stopped channel */
	pb.dma_on = true;
	pb.dma_end = pb.now + pb.dma_us;
	pb_put(PE_DMA, 0, n, p);
}

static int pb_dma_state(void *ctx)
{
	(void)ctx;
	if (!pb.dma_on)
		return FR_DMA_IDLE;
	if (pb.dma_error)
		return FR_DMA_ERROR;
	return pb.dma_us != 0u && pb.now >= pb.dma_end ? FR_DMA_IDLE : FR_DMA_BUSY;
}

static void pb_dma_stop(void *ctx)
{
	(void)ctx;
	pb.dma_on = false;
	pb_put(PE_STOP, 0, 0, NULL);
}

static uint64_t pb_now(void *ctx)
{
	(void)ctx;
	return pb.now;
}

static void pb_delay(void *ctx, uint32_t us)
{
	(void)ctx;
	pb.now += us;
}

static const struct fr_panel_bus pbus = { pb_reset, pb_select, pb_cmd, pb_data, pb_te,
					  pb_dma_start, pb_dma_state, pb_dma_stop, NULL };
static const struct fr_clock pclock = { pb_now, pb_delay, NULL };
static struct fr_panel pp;
static unsigned p_served;

static void p_serve(void)
{
	p_served++;
}

/* A started panel with TE at 60 Hz and 15 ms DMA sends; the log from here. */
static void p_up(void)
{
	memset(&pb, 0, sizeof pb);
	pb.now = 1000;
	pb.te_period = 16667;
	pb.te_high = 400;
	pb.dma_us = 15000;
	fr_panel_begin(&pp, &pbus, &pclock, 0, 0, 1);
	fr_panel_start(&pp);
	pb.n = 0;
}

/* The log's events of kind from i on; the first's index, or pb.n. */
static unsigned p_next(unsigned i, uint8_t kind)
{
	while (i < pb.n && pb.ev[i].kind != kind)
		i++;
	return i;
}

/* Whether the events from i are a CPU send: n rows of row bytes from buf,
 * the link served after each. */
static bool p_cpu_rows(unsigned i, const uint8_t *buf, uint32_t row)
{
	for (unsigned r = 0; r < 480u; r++, i++)
		if (i >= pb.n || pb.ev[i].kind != PE_DATA || pb.ev[i].n != row ||
		    pb.ev[i].p != buf + (size_t)r * row)
			return false;
	return true;
}

static bool on_edge(uint64_t t)
{
	return pb.te_period != 0u && t % pb.te_period < pb.te_high && t % pb.te_period <= 20u;
}

/* S-13c.010, S-13c.017: the early logo frame unpaced, by one DMA, its end
 * awaited, then DISPON; every later frame from the previous one's end on a
 * TE rising edge, left going out, the buffer free once it has ended and
 * both channels stopped; at most one a TE period. */
static void test_panel_paced(void)
{
	unsigned i;
	uint64_t t0;

	p_up();
	t0 = pb.now = 5000;		/* TE high here: no edge to wait for */
	fr_panel_frame(&pp, fb);
	CHECK(pb.n == 4u && pb.ev[0].kind == PE_CMD && pb.ev[0].cmd == 0x2Cu);
	CHECK(pb.ev[1].kind == PE_DMA && pb.ev[1].n == 215040u && pb.ev[1].p == fb && pb.ev[1].t == t0);
	CHECK(pb.ev[2].kind == PE_STOP && pb.ev[2].t >= t0 + 15000u && pb.ev[2].t < t0 + 15100u);
	CHECK(pb.ev[3].kind == PE_CMD && pb.ev[3].cmd == 0x29u && pp.on && pp.te_misses == 0u);
	CHECK(!fr_panel_busy(&pp) && !pb.dma_on);
	/* the next frame: on the next rising edge, then going out */
	pb.n = 0;
	fr_panel_frame(&pp, fb);
	CHECK(pb.n == 2u && pb.ev[0].cmd == 0x2Cu && pb.ev[1].kind == PE_DMA && on_edge(pb.ev[1].t));
	CHECK(pb.ev[1].t > t0 + 15000u && pp.te_misses == 0u);
	CHECK(fr_panel_busy(&pp));
	pb.now += 14000u;
	CHECK(fr_panel_busy(&pp));
	pb.now += 1000u;
	CHECK(!fr_panel_busy(&pp) && !pb.dma_on && pb.ev[pb.n - 1u].kind == PE_STOP);
	/* two frames asked at once: the second after the first's end, on the
	 * next edge, one a TE period */
	pb.n = 0;
	p_served = 0;
	fr_serve_hook = p_serve;
	fr_panel_frame(&pp, fb);
	fr_panel_frame(&pp, frame);
	fr_serve_hook = NULL;
	i = p_next(0, PE_DMA);
	CHECK(i < pb.n && p_next(i + 1u, PE_DMA) < pb.n);
	{
		const unsigned j = p_next(i + 1u, PE_DMA);

		CHECK(pb.ev[j].p == frame && on_edge(pb.ev[j].t) && on_edge(pb.ev[i].t));
		CHECK(pb.ev[j].t >= pb.ev[i].t + 15000u && pb.ev[j].t - pb.ev[i].t + 20u >= pb.te_period);
		CHECK(p_next(i, PE_STOP) < j);	/* the first reaped before */
	}
	CHECK(p_served != 0u);		/* the link served in the waits */
	fr_panel_idle(&pp);
	CHECK(!fr_panel_busy(&pp));
}

/* S-13c.017: with no TE edge a frame starts 50 ms after it could, and is
 * counted (saturating); an edge that comes ends the wait. */
static void test_panel_te_miss(void)
{
	uint64_t t0;

	p_up();
	fr_panel_frame(&pp, fb);
	pb.te_period = 0;
	pb.n = 0;
	t0 = pb.now;
	fr_panel_frame(&pp, fb);
	CHECK(pb.ev[1].kind == PE_DMA && pb.ev[1].t >= t0 + 50000u && pb.ev[1].t <= t0 + 50020u);
	CHECK(pp.te_misses == 1u);
	pp.te_misses = 254;
	fr_panel_frame(&pp, fb);
	fr_panel_frame(&pp, fb);
	CHECK(pp.te_misses == 255u);
	/* TE high all the time: no rising edge either */
	pb.te_period = 10;
	pb.te_high = 10;
	fr_panel_idle(&pp);
	t0 = pb.now;
	pb.n = 0;
	fr_panel_frame(&pp, fb);
	CHECK(pb.ev[1].t >= t0 + 50000u && pp.te_misses == 255u);
	/* edges again */
	pb.te_period = 16667;
	pb.te_high = 400;
	fr_panel_idle(&pp);
	pp.te_misses = 3;
	pb.n = 0;
	fr_panel_frame(&pp, fb);
	CHECK(on_edge(pb.ev[1].t) && pp.te_misses == 3u);
}

/* S-13c.017's "A send that does not end": a DMA send not ended 40 ms after
 * its start is stopped and the frame sent again by the CPU, whole, with its
 * own RAMWR, paced; every later frame by the CPU too. A send that fails
 * does the same. The logo frame's, unpaced, before DISPON. */
static void test_panel_dma_stopped(void)
{
	for (unsigned failed = 0; failed < 2u; failed++) {
		unsigned i;
		uint64_t t1;

		p_up();
		fr_panel_frame(&pp, fb);
		pb.dma_us = 0;			/* never ends */
		pb.dma_error = failed != 0u;
		pb.n = 0;
		fr_panel_frame(&pp, fb);
		t1 = pb.ev[1].t;
		CHECK(pb.ev[1].kind == PE_DMA && !pp.cpu);
		if (!failed) {
			pb.now = t1 + 39000u;
			CHECK(fr_panel_busy(&pp));
			pb.now = t1 + 40000u;
		}
		CHECK(!fr_panel_busy(&pp) && pp.cpu && !pb.dma_on);
		i = p_next(2, PE_STOP);
		CHECK(i == 2u && pb.ev[i].t == (failed ? t1 : t1 + 40000u));
		/* RAMWR on an edge, then 480 rows of 448 bytes from the buffer */
		CHECK(pb.ev[3].kind == PE_CMD && pb.ev[3].cmd == 0x2Cu && on_edge(pb.ev[3].t));
		CHECK(p_cpu_rows(4, fb, 448u) && pb.n == 484u);
		/* every later frame by the CPU, paced, whole */
		pb.n = 0;
		fr_panel_frame(&pp, frame);
		CHECK(pb.ev[0].cmd == 0x2Cu && on_edge(pb.ev[0].t) && p_cpu_rows(1, frame, 448u));
		CHECK(pb.n == 481u && p_next(0, PE_DMA) == pb.n && !fr_panel_busy(&pp));
	}
	/* the logo frame's DMA stalled: the CPU's send, then DISPON */
	p_up();
	pb.dma_us = 0;
	pb.now = 5000;
	fr_panel_frame(&pp, fb);
	CHECK(pb.ev[1].kind == PE_DMA && pb.ev[2].kind == PE_STOP && pb.ev[2].t == 45000u);
	CHECK(pb.ev[3].cmd == 0x2Cu && pb.ev[3].t == 45000u && p_cpu_rows(4, fb, 448u));
	CHECK(pb.ev[484].kind == PE_CMD && pb.ev[484].cmd == 0x29u && pb.n == 485u && pp.cpu);
}

/* S-13c.022: at a power-off a frame going out is left to end, at most
 * 60 ms, then stopped; nothing sent then or after. */
static void test_panel_off(void)
{
	uint64_t t1;
	unsigned n;

	for (unsigned k = 0; k < 2u; k++) {
		p_up();
		fr_panel_frame(&pp, fb);
		pb.dma_us = k == 0u ? 15000u : 100000u;
		fr_panel_frame(&pp, fb);
		t1 = pb.now;
		pb.now += 2000u;
		n = pb.n;
		fr_panel_off(&pp);
		CHECK(pb.n == n + 1u && pb.ev[n].kind == PE_STOP && !pb.dma_on && !pp.ready);
		if (k == 0u)
			CHECK(pb.ev[n].t >= t1 + 15000u && pb.ev[n].t < t1 + 15100u);
		else
			CHECK(pb.ev[n].t >= t1 + 62000u && pb.ev[n].t < t1 + 62100u);
		fr_panel_frame(&pp, fb);
		fr_panel_line(&pp, fb);
		CHECK(!fr_panel_busy(&pp));
		fr_panel_off(&pp);
		CHECK(pb.n == n + 1u);
	}
	/* nothing going out: nothing waited, nothing sent */
	p_up();
	fr_panel_frame(&pp, fb);
	n = pb.n;
	t1 = pb.now;
	fr_panel_off(&pp);
	CHECK(pb.n == n && pb.now == t1);
}

/* S-13c.025: the logo line, paced: CASET 189-204, RASET 0-479, RAMWR, its
 * 17,280 bytes by one DMA, then the frame window's CASET at its end; by
 * the CPU, rows of 32 bytes. Not before the display is on. */
static void test_panel_line(void)
{
	static const uint8_t caset_line[4] = { 0x00, 0xBD, 0x00, 0xCE };
	static const uint8_t caset_frame[4] = { 0x00, 0x31, 0x01, 0x10 };
	static const uint8_t raset[4] = { 0x00, 0x00, 0x01, 0xDF };
	unsigned i;

	p_up();
	fr_panel_line(&pp, fb);
	CHECK(pb.n == 0u);		/* the display is off */
	fr_panel_frame(&pp, frame);
	pb.n = 0;
	fr_panel_line(&pp, fb);
	CHECK(pb.ev[0].cmd == 0x2Au && pb.ev[1].kind == PE_DATA && memcmp(pb.ev[1].p, caset_line, 4) == 0);
	CHECK(on_edge(pb.ev[0].t));
	CHECK(pb.ev[2].cmd == 0x2Bu && memcmp(pb.ev[3].p, raset, 4) == 0);
	CHECK(pb.ev[4].cmd == 0x2Cu && pb.ev[5].kind == PE_DMA && pb.ev[5].n == 17280u && pb.ev[5].p == fb);
	CHECK(pb.n == 6u && fr_panel_busy(&pp));
	fr_panel_idle(&pp);
	i = p_next(6, PE_STOP);
	CHECK(i == 6u && pb.ev[7].cmd == 0x2Au && memcmp(pb.ev[8].p, caset_frame, 4) == 0 && pb.n == 9u);
	/* by the CPU */
	pp.cpu = true;
	pb.n = 0;
	fr_panel_line(&pp, fb);
	CHECK(pb.ev[4].cmd == 0x2Cu && p_cpu_rows(5, fb, 36u));
	CHECK(pb.ev[485].cmd == 0x2Au && memcmp(pb.ev[486].p, caset_frame, 4) == 0 && pb.n == 487u);
}

/* Before the jump: the frame going out ended, both channels disabled and
 * their status cleared, so that the main image's first frame starts. */
static void test_panel_end(void)
{
	p_up();
	fr_panel_frame(&pp, fb);
	fr_panel_frame(&pp, fb);
	CHECK(pb.dma_on);
	pb.n = 0;
	fr_panel_end(&pp);
	CHECK(!pb.dma_on && pb.n >= 1u && pb.ev[pb.n - 1u].kind == PE_STOP);
	CHECK(pb.ev[pb.n - 1u].t >= pb.ev[0].t);
	/* the logo frame alone: still a stop last */
	p_up();
	fr_panel_frame(&pp, fb);
	pb.n = 0;
	fr_panel_end(&pp);
	CHECK(pb.n == 1u && pb.ev[0].kind == PE_STOP);
}

int main(void)
{
	RUN(test_font_copy);
	RUN(test_text_helpers);
	RUN(test_logo);
	RUN(test_parts);
	RUN(test_fields);
	RUN(test_rec_idle);
	RUN(test_rec_long_version);
	RUN(test_rec_one_target);
	RUN(test_rec_rescue_rows);
	RUN(test_rec_held_rows);
	RUN(test_rec_new_results);
	RUN(test_rec_selector_survey);
	RUN(test_rec_failed_selector);
	RUN(test_rec_refusals);
	RUN(test_rec_transfer);
	RUN(test_rec_damaged);
	RUN(test_rec_why);
	RUN(test_rec_trial);
	RUN(test_rec_main);
	RUN(test_rec_menu);
	RUN(test_rec_confirm);
	RUN(test_rec_countdown);
	RUN(test_rec_done);
	RUN(test_rec_unknown);
	RUN(test_rec_fits);
	RUN(test_line);
	RUN(test_panel_paced);
	RUN(test_panel_te_miss);
	RUN(test_panel_dma_stopped);
	RUN(test_panel_off);
	RUN(test_panel_line);
	RUN(test_panel_end);
	return check_summary("test_front_draw");
}
