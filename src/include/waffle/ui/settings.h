/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-15.172: held mode's settings that last across resets. They are kept in
 * the running slot's settings sector on the SPI flash (waffle/flash/settings.h);
 * the board reads and writes it (s15_env_ops.settings_save). No file on the
 * eMMC is read or written for them.
 */
#ifndef WAFFLE_UI_SETTINGS_H
#define WAFFLE_UI_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

#include "waffle/boot/device.h"
#include "waffle/flash/settings.h"
#include "waffle/ui/gfx.h"

struct s15_settings {
	bool dev_mode;   /* Developer mode: the developer menu, the serial port */
	uint8_t scheme;  /* S-15.173: the color scheme, enum ui_scheme */
	bool mtp_macos;  /* S-15.174: MTP for macOS, not Windows */
	bool start_menu; /* S-15.175: start in the boot menu */
	bool host_link;  /* S-15.176: the host link answers */
	bool key_set;    /* S-15.206: a trusted key is stored (S-02.114) */
	bool power_confirm; /* S-15.210: Confirm power-on */
	uint8_t auto_off;   /* S-15.211: Auto-off's minutes, 0 for off */
	uint8_t text_size;  /* S-15.220: the view's text size, enum ui_text_size */
	bool compact;       /* S-15.221: the view's row spacing Compact */
	uint8_t nav;        /* S-15.223: the navigation style, enum ui_nav */
};

/* S-15.223: the navigation styles, how the boot menu is drawn and keyed,
 * in the order Display's digit 1 steps through and the numbers a record
 * keeps (S-02.120): the view's tabs; the menu's own console look, every
 * item on its number key; numbered pages on M1 to M4; a rail and a list
 * any one knob works; a tab bar and rows whose values the knobs set. */
enum ui_nav {
	UI_NAV_TABS,
	UI_NAV_BUTTONS,
	UI_NAV_PAGES,
	UI_NAV_KNOB,
	UI_NAV_UNFOLD,
	UI_NAV_COUNT
};

/* S-15.173: the color's default on dev, where no setting is stored: on for
 * the OP-1F, off (gray) for the OP-XY and when dev is NULL.
 * SPEC-Q: S-15.172 and S-15.173 give one default, color off, for every
 * device; here the OP-1F's is on. Whether the contract states it by device
 * is the maintainer's to confirm. */
bool s15_color_default(const struct wb_device *dev);
/* S-15.173: the scheme's default on dev: Amber where the color's default is
 * on, Mono where it is off. */
enum ui_scheme s15_scheme_default(const struct wb_device *dev);
/* S-15.173: drawn in gray, the old console's look included: Mono alone. */
bool s15_scheme_gray(unsigned scheme);
/* The defaults on dev: developer mode off, the scheme by
 * s15_scheme_default(), MTP for macOS, start in boot menu off, host link
 * on, no trusted key, Confirm power-on and Auto-off off, the text size
 * Large, the row spacing Compact and the navigation style Tabs. */
void s15_settings_defaults(struct s15_settings *s, const struct wb_device *dev);

/* S-02.116: the settings a record's fields give (key_set from its key), and
 * the fields a record keeps for s (its key left as it is). The color bit
 * and the scheme's field give the scheme: Paper or Night by the field, else
 * Amber with the color bit and Mono without; S-02.117: a scheme past Night
 * by byte 1's number. A scheme out of range is kept as Amber. S-02.118: the
 * text size, one out of range as Normal; S-02.119: the row spacing;
 * S-02.120: the navigation style, one out of range as Tabs. */
void s15_settings_of_store(struct s15_settings *s, const struct s02_store *st);
void s15_settings_to_store(const struct s15_settings *s, struct s02_store *st);

#endif /* WAFFLE_UI_SETTINGS_H */
