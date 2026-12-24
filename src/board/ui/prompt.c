/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-05.025, S-15.180: the boot prompt on the master, in a build with it on
 * (OPXY_BOOT_PROMPT, make BOOT_PROMPT=1). In every other build this file
 * compiles to nothing and the boot master's op is NULL.
 *
 * The prompt comes after the slave's init session, and before S-05.003's
 * PMIC step and the hand-over frame. Its frame is drawn with the boot menu's
 * parts (waffle/ui/form.h) under the title Boot, its two digits as M1's and
 * M2's soft keys, lit by the early logo's 0x51 {3C 80 02}
 * (S-13c.019: the prompt sends no 0x51 of its own). While it waits the
 * PSoC's messages are handled as S-07.076 says, with the boot ops of
 * S-10c.045 (board/ui/services.c, host_boot_start); nothing is written to any
 * medium and no bridge request is made.
 */
#include "waffle/board/boot.h"

#if OPXY_BOOT_PROMPT

#include "waffle/drivers/bf70x/core.h"
#include "waffle/util/version.h"
#include "waffle/ui/form.h"
#include "waffle/ui/prompt.h"

static struct s15_prompt prompt;
/* The board's key hook (board/boot/master.c's, for the menus), kept while the
 * prompt's stands in for it. */
static void (*menu_key)(void *ctx, uint8_t key, bool down);

/* S-07.031's events while the prompt is shown: the menus keep their key
 * state as on every boot (S-15.013), and the prompt reads the event. */
static void prompt_key(void *ctx, uint8_t key, bool down)
{
	if (menu_key != NULL)
		menu_key(ctx, key, down);
	s15_prompt_key(&prompt, key, down);
}

/* S-15.180's values: the running slot as the boot established it (S-01.002,
 * kept by the slave's start), the selector and its verified byte as read
 * now (S-02; a read is no write), the INIT entry SP (S-01.007) and the
 * debug key (S-07.032). */
static void values(struct opxy_master *m, struct s15_prompt_values *v)
{
	struct s02_selector sel;

	v->running = m->running_established ? (int)m->running_slot : -1;
	if (s02_read_selector(&m->flash, &sel) == S02_OK) {
		v->selector = (int)s02_selected_slot(sel.index);
		v->verified = sel.verified;
	} else {
		v->selector = -1;
		v->verified = -1;
	}
	v->sp_kept = true;
	v->entry_sp = opxy_init_sp;
	v->debug = m->debug_key;
}

/*
 * S-15.180: the version at the title's right; the frame is in gray on every
 * device, since the settings are read only when held mode starts
 * (opxy_held_screen() fills the rest of sv->boot then).
 */
static void frame_info(struct opxy_master *m)
{
	struct opxy_services *sv = &m->sv;
	static const struct s11_version v = {
		OPXY_BL_VERSION_MAJOR, OPXY_BL_VERSION_MINOR,
		OPXY_BL_VERSION_PATCH, OPXY_BL_VERSION_BUILD,
	};

	sv->bl_text[s11_version_text(&v, sv->bl_text, S11_VERSION_TEXT_MAX)] = '\0';
	sv->boot.version = sv->bl_text;
	sv->boot.running_known = m->running_established;
	sv->boot.running_slot = m->running_slot;
}

/* The frame drawn and sent: the boot path has not set held mode's draw
 * ops, so they are taken here. */
static void draw(struct opxy_master *m)
{
	struct opxy_services *sv = &m->sv;
	const struct s15_geometry *g = opxy_display_geometry();
	/* M1 and M2 are digits 1 and 2 (waffle/boot/device.h) */
	static const struct ui_soft soft[4] = {
		{ UI_SOFT_KEY, 1, "Start the OS" }, { UI_SOFT_KEY, 2, "Boot menu" },
	};
	const struct ui_form f = {
		.title = s15_prompt_title, .note = sv->bl_text, .con = &sv->menu.con,
		.soft = soft, .scheme = UI_SCHEME_MONO,
	};

	/* cppcheck-suppress knownConditionTrueFalse ; a weak default */
	if (g == NULL)
		return;
	opxy_display_draw_ops(m, &sv->draw);
	opxy_display_gfx_ops(m, &sv->gfx);
	ui_form_render(&f, &sv->gfx, g);
	opxy_display_show();
}

int opxy_boot_prompt(void *ctx)
{
	struct opxy_master *m = ctx;
	struct s15_prompt_values v;

	frame_info(m);
	values(m, &v);
	s15_prompt_show(&m->sv.menu, &v);	/* logged */
	draw(m);
	/* S-02.095: the prompt shown, alive; the finished mark, and the log's
	 * erase when due (S-02.101), before the wait. */
	opxy_start_finished(m);
	opxy_start_log_tidy(m);
	/*
	 * S-15.180: every bitmap that arrived before the screen was shown is
	 * taken into account first; its events choose nothing. The keys
	 * down then act after an up and a down.
	 */
	if (s07_poll(&m->psoc) == S07_POWEROFF)
		goto off;
	s15_prompt_open(&prompt, opxy_dev(m), m->psoc.keys);
	menu_key = m->psoc_ops.key_event;
	m->psoc_ops.key_event = prompt_key;
	while (s15_prompt_choice(&prompt) == S15_PROMPT_WAIT) {
		/* S-07.076: the PSoC's messages, and only their answers. */
		if (s07_poll(&m->psoc) == S07_POWEROFF)
			goto off;
		s06_idle(&m->clock, s06_now(&m->clock) + 1000u);
	}
	m->psoc_ops.key_event = menu_key;
	return s15_prompt_choice(&prompt) == S15_PROMPT_START ?
		       BOOT_PROMPT_START : BOOT_PROMPT_HELD;
off:
	/* S-07.051: the PSoC removes the power. */
	opxy_powered_off(m);
}

#else

/* No prompt in this build: nothing to compile. */
typedef int opxy_prompt_off;

#endif /* OPXY_BOOT_PROMPT */
