/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The settings sector (S-02.096 - S-02.099, S-02.103 - S-02.105): each slot
 * keeps the settings of its own image in the 4 KiB sector just below its
 * start log, at offset S02_STORE_SLOT_MAX of the slot. Records are appended
 * one 256-byte page at a time, each at a page's start. Little-endian:
 *
 *     +0      magic   u32  57 42 53 53 ("WBSS")
 *     +4      version u16  1
 *     +6      length  u16  N, the payload's bytes, 1 to S02_STORE_PAYLOAD_MAX
 *     +8      stamp   u32  the CRC-32 the slot's record holds for its image
 *     +12     payload N bytes
 *     +12+N   crc     u32  S-02.015's CRC-32 over bytes 0 to 12+N
 *
 * Payload version 1: byte 0 holds the flags, bit 0 developer mode, bit 1
 * color, bit 2 MTP target macOS, bit 3 start in boot menu; S-02.116: bits 4
 * and 5 the color scheme (0 the color bit's, 1 Paper, 2 Night; 3 reads as
 * 0); bits 6 and 7 are reserved, written 0 and ignored when read. A
 * record with bits 4 and 5 clear is byte for byte an earlier writer's, and
 * an earlier reader ignores them. Byte 1, bit 0: the host link is off;
 * S-02.117: bits 1 to 4 a scheme past Night, 1 to S02_STORE_SCHEME2_MAX,
 * which then stands for byte 0's (another value, or no byte 1, reads as 0:
 * none); S-02.118: bits 5 and 6 the text size (0 Normal, 1 Small, 2 Large;
 * 3, or no byte 1, reads as Normal); S-02.119: bit 7 the row spacing
 * Compact (0, or no byte 1, Normal). With no byte 1 the host link is on.
 * No record at all gives Large and Compact (s02_store_defaults()).
 * Byte 2 (S-02.114): the trusted key's length L, 0 or S02_STORE_KEY_MIN to
 * S02_STORE_KEY_MAX; bytes 3 to 3 + L - 1: the key, each 0x20 to 0x7E.
 * S-02.115: byte 3 + L, Confirm power-on, 1 on and any other value off;
 * byte 4 + L, Auto-off's minutes, one of S02_STORE_AUTO_OFF, any other
 * value off. S-02.120: byte 5 + L, the navigation style, 1 to
 * S02_STORE_NAV_MAX; another value, or no such byte, reads as 0, Tabs. A
 * writer with no key, both power settings off and Tabs writes N = 1
 * while the host link is on, no scheme past Night is set, the text size
 * is Normal and the row spacing Normal, N = 2 otherwise; with a key and both
 * off, N = 3 + L; with either power setting on, N = 5 + L, L 0 without a
 * key; with a style other than Tabs, N = 6 + L, the power bytes written
 * whether on or off. A reader takes any N from 1 up, uses the bytes it knows and ignores
 * the rest; a key whose length or bytes are out of range, or that N does
 * not hold, reads as no key; the power bytes read off, and the style Tabs,
 * when N does not hold them or byte 2 is not 0 or a key's length. Byte 1
 * is S-02.096's too.
 *
 * A page is used when any of its bytes is not 0xFF. The sector reads valid
 * when its used pages are its first ones, with no erased page before a used
 * one. A read takes the highest page whose record is valid and whose stamp
 * is the running slot's record's CRC; none gives the defaults. A save
 * programs the first erased page after the used ones, and erases the sector
 * first when all 16 pages are used or it does not read valid.
 *
 * The sector lies inside its slot: the store is used only while the slot's
 * record has the tag, a length from 1 to S02_STORE_SLOT_MAX, and the image
 * was found good at this start; otherwise a read gives the defaults without
 * reading the sector, and a save or a clear is refused before any erase.
 */
#ifndef WAFFLE_FLASH_SETTINGS_H
#define WAFFLE_FLASH_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "waffle/flash/layout.h"

#define S02_STORE_SIZE        S02_SECTOR_SIZE
#define S02_STORE_PAGES       (S02_STORE_SIZE / S02_PAGE_SIZE)
/* The longest image that leaves a slot its settings sector: 0x76000. */
#define S02_STORE_SLOT_MAX    (S02_SLOT_CAPACITY - 2u * S02_SECTOR_SIZE)

#define S02_STORE_MAGIC       0x53534257u	/* "WBSS" as little-endian */
#define S02_STORE_VERSION     1u
#define S02_STORE_HEADER      12u
#define S02_STORE_CRC         4u
#define S02_STORE_PAYLOAD_MAX (S02_PAGE_SIZE - S02_STORE_HEADER - S02_STORE_CRC)
#define S02_STORE_FLAG_DEV        0x01u
#define S02_STORE_FLAG_COLOR      0x02u
#define S02_STORE_FLAG_MTP_MACOS  0x04u
#define S02_STORE_FLAG_START_MENU 0x08u
/* S-02.116: the look, in byte 0's bits 4 and 5; bits 6 and 7 reserved */
#define S02_STORE_SCHEME_SHIFT    4u
#define S02_STORE_SCHEME_MASK     0x30u
#define S02_STORE_FLAG2_HOST_OFF  0x01u	/* payload byte 1 */
/* S-02.117: payload byte 1's bits 1 to 4 */
#define S02_STORE_SCHEME2_SHIFT   1u
#define S02_STORE_SCHEME2_MASK    0x1Eu
#define S02_STORE_SCHEME2_MAX     12u
/* S-02.118: payload byte 1's bits 5 and 6, the text size */
#define S02_STORE_SIZE_SHIFT      5u
#define S02_STORE_SIZE_MASK       0x60u
enum s02_store_size {
	S02_STORE_SIZE_NORMAL,
	S02_STORE_SIZE_SMALL,
	S02_STORE_SIZE_LARGE
};
/* S-02.119: payload byte 1's bit 7, the row spacing Compact */
#define S02_STORE_FLAG2_COMPACT   0x80u
/* S-02.116: the color scheme's field; any other value reads as BY_COLOR */
enum s02_store_scheme {
	S02_STORE_SCHEME_BY_COLOR,	/* Amber with the color bit, Mono without */
	S02_STORE_SCHEME_PAPER,
	S02_STORE_SCHEME_NIGHT
};
#define S02_STORE_KEY_MIN     8u	/* S-02.114: the trusted key's bytes */
#define S02_STORE_KEY_MAX     32u
/* S-02.115: Auto-off's minutes a record keeps, 0 for off */
#define S02_STORE_AUTO_OFF    { 15u, 30u, 60u }
#define S02_STORE_NAV_MAX     4u	/* S-02.120: the last navigation style */
/* The record a writer writes: one payload byte, two with the host link
 * off or byte 1's look not all 0, 3 and the key's with a key, 2 more with
 * a power setting on, and 1 more with a style other than Tabs. */
#define S02_STORE_WRITTEN     (S02_STORE_HEADER + 1u + S02_STORE_CRC)
#define S02_STORE_WRITTEN_MAX (S02_STORE_HEADER + 6u + S02_STORE_KEY_MAX + S02_STORE_CRC)

struct s02_store {
	bool dev_mode;		/* developer mode */
	bool color;		/* S-15.173 */
	bool mtp_macos;		/* S-15.174 */
	bool start_menu;	/* S-15.175 */
	bool host_link;		/* the host link answers */
	uint8_t key_len;	/* S-02.114: the trusted key, 0 for none */
	uint8_t key[S02_STORE_KEY_MAX];
	bool power_confirm;	/* S-02.115: Confirm power-on */
	uint8_t auto_off;	/* S-02.115: Auto-off's minutes, 0 for off */
	uint8_t scheme;		/* S-02.116: enum s02_store_scheme */
	uint8_t scheme2;	/* S-02.117: a scheme past Night, 1 to 12; 0 none */
	uint8_t size;		/* S-02.118: enum s02_store_size */
	bool compact;		/* S-02.119: the row spacing Compact */
	uint8_t nav;		/* S-02.120: the navigation style, 0 for Tabs */
};

/* The running slot as this start found it (S-01.002, S-02.054): its index,
 * its record and whether its image passed S-02.016. established false: the
 * running slot is not known, and the store is not used. */
struct s02_store_slot {
	bool established;
	unsigned slot;
	struct s02_record rec;
	bool good;
};

/* What a save or a clear did. */
enum s02_store_rc {
	S02_STORE_OK,		/* written and read back, or nothing to write */
	S02_STORE_UNUSABLE,	/* the slot keeps no settings: nothing done */
	S02_STORE_IO,		/* an erase, program or read failed */
	S02_STORE_VERIFY	/* a read-back differed */
};

/* The settings sector of slot `slot` (0 or 1). */
uint32_t s02_store_off(unsigned slot);
/* The defaults: developer mode off, color off, MTP for macOS, start in boot
 * menu off, host link on, no trusted key, Confirm power-on and Auto-off
 * off, the scheme by the color bit, the text size Large, the row spacing
 * Compact (a record of them has byte 1) and Tabs. The board takes the color's by
 * device where no record gives it (opxy_store_defaults(), S-15.173). */
void s02_store_defaults(struct s02_store *s);
/* S-02.114: whether n bytes at k make a trusted key: S02_STORE_KEY_MIN to
 * S02_STORE_KEY_MAX of them, each 0x20 to 0x7E. */
bool s02_store_key_ok(const uint8_t *k, size_t n);
/* S-02.115: whether a record keeps m as Auto-off's minutes: 0 or one of
 * S02_STORE_AUTO_OFF. */
bool s02_store_auto_off_ok(uint32_t m);
/* The record at p, n bytes from a page's start, with the stamp it must
 * hold. False, with the defaults, when it is not a valid record. */
bool s02_store_decode(const uint8_t *p, size_t n, uint32_t stamp, struct s02_store *out);
/* The record written for s, into buf; its length, or 0 when cap is too
 * small. */
size_t s02_store_encode(const struct s02_store *s, uint32_t stamp, uint8_t *buf, size_t cap);
/* Whether a slot record leaves its slot the settings sector: the tag and a
 * length from 1 to S02_STORE_SLOT_MAX. */
bool s02_store_record_ok(const struct s02_record *rec);
/* The settings a sector's bytes give for this stamp (S-02.097): the
 * highest page that holds a valid record with it; false, with the
 * defaults, for none. */
bool s02_store_pick(const uint8_t sector[S02_STORE_SIZE], uint32_t stamp, struct s02_store *out);
/* S-02.097: the running slot usable, its record read again and the same,
 * then the sector with one read into env->scratch; false, with the
 * defaults, otherwise. Reading never writes. */
bool s02_store_read(const struct s02_env *env, const struct s02_store_slot *run,
		    struct s02_store *out);
/* S-02.098: usable as for a read, then one page programmed, or the sector
 * erased and its first page programmed, and read back. A save of the value
 * the sector already gives writes nothing. Every erase, program and read
 * lies inside the running slot's settings sector. */
enum s02_store_rc s02_store_write(const struct s02_env *env, const struct s02_store_slot *run,
				  const struct s02_store *s);
/* S-02.105: the factory reset's clear: usable as for a save, then the
 * sector erased and read back erased; an erased sector is left alone. */
enum s02_store_rc s02_store_clear(const struct s02_env *env, const struct s02_store_slot *run);

#endif /* WAFFLE_FLASH_SETTINGS_H */
