/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Held mode's settings' defaults and their record's fields
 * (waffle/ui/settings.h). */
#include "waffle/ui/settings.h"

#include <stddef.h>

_Static_assert((int)S02_STORE_SIZE_NORMAL == (int)UI_SIZE_NORMAL &&
	       (int)S02_STORE_SIZE_SMALL == (int)UI_SIZE_SMALL &&
	       (int)S02_STORE_SIZE_LARGE == (int)UI_SIZE_LARGE, "a record's text size is the view's");
_Static_assert((int)UI_SCHEME_NIGHT + (int)S02_STORE_SCHEME2_MAX < (int)UI_SCHEME_COUNT,
	       "every scheme past Night a record names is one of the view's");
_Static_assert((int)UI_NAV_COUNT == (int)S02_STORE_NAV_MAX + 1, "a record keeps every navigation style");

bool s15_color_default(const struct wb_device *dev)
{
	return dev != NULL && dev->id == WB_DEV_OP1F;
}

enum ui_scheme s15_scheme_default(const struct wb_device *dev)
{
	return s15_color_default(dev) ? UI_SCHEME_AMBER : UI_SCHEME_MONO;
}

bool s15_scheme_gray(unsigned scheme)
{
	return scheme == UI_SCHEME_MONO;
}

void s15_settings_defaults(struct s15_settings *s, const struct wb_device *dev)
{
	s->dev_mode = false;
	s->scheme = (uint8_t)s15_scheme_default(dev);
	s->mtp_macos = true;
	s->start_menu = false;
	s->host_link = true;
	s->key_set = false;
	s->power_confirm = false;
	s->auto_off = 0u;
	s->text_size = UI_SIZE_LARGE;	/* S-15.220 */
	s->compact = true;		/* S-15.221 */
	s->nav = UI_NAV_TABS;		/* S-15.223 */
}

void s15_settings_of_store(struct s15_settings *s, const struct s02_store *st)
{
	s->dev_mode = st->dev_mode;
	if (st->scheme2 >= 1u && st->scheme2 <= S02_STORE_SCHEME2_MAX)
		s->scheme = (uint8_t)(UI_SCHEME_NIGHT + st->scheme2);	/* S-02.117 */
	else if (st->scheme == S02_STORE_SCHEME_PAPER)
		s->scheme = UI_SCHEME_PAPER;
	else if (st->scheme == S02_STORE_SCHEME_NIGHT)
		s->scheme = UI_SCHEME_NIGHT;
	else
		s->scheme = (uint8_t)(st->color ? UI_SCHEME_AMBER : UI_SCHEME_MONO);
	s->mtp_macos = st->mtp_macos;
	s->start_menu = st->start_menu;
	s->host_link = st->host_link;
	s->key_set = st->key_len != 0u;
	s->power_confirm = st->power_confirm;
	s->auto_off = st->auto_off;
	s->text_size = st->size < UI_SIZE_COUNT ? st->size : (uint8_t)UI_SIZE_NORMAL;	/* S-02.118 */
	s->compact = st->compact;	/* S-02.119 */
	s->nav = st->nav < UI_NAV_COUNT ? st->nav : (uint8_t)UI_NAV_TABS;	/* S-02.120 */
}

void s15_settings_to_store(const struct s15_settings *s, struct s02_store *st)
{
	st->dev_mode = s->dev_mode;
	/* the color bit for a reader that knows no scheme: gray for Mono */
	st->color = !s15_scheme_gray(s->scheme);
	st->scheme = s->scheme == UI_SCHEME_PAPER ? S02_STORE_SCHEME_PAPER :
		     s->scheme == UI_SCHEME_NIGHT ? S02_STORE_SCHEME_NIGHT :
						    S02_STORE_SCHEME_BY_COLOR;
	/* S-02.117: past Night in byte 1, byte 0 then the color bit's Amber */
	st->scheme2 = (uint8_t)(s->scheme > UI_SCHEME_NIGHT && s->scheme < UI_SCHEME_COUNT ?
				s->scheme - (unsigned)UI_SCHEME_NIGHT : 0u);
	st->mtp_macos = s->mtp_macos;
	st->start_menu = s->start_menu;
	st->host_link = s->host_link;
	st->power_confirm = s->power_confirm;
	st->auto_off = s->auto_off;
	st->size = s->text_size < UI_SIZE_COUNT ? s->text_size : (uint8_t)S02_STORE_SIZE_NORMAL;
	st->compact = s->compact;
	st->nav = s->nav < UI_NAV_COUNT ? s->nav : (uint8_t)UI_NAV_TABS;
}
