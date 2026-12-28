/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S-05.009 to S-05.012: the load function the boot kernel calls
 * (src/board/boot/handover.c), run at the addresses it has on the board, with
 * memory mapped there: every kind of destination, the count 0, and the result,
 * which the kernel takes as success.
 */
#define _DEFAULT_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "support/check.h"
#include "support/fake_core.h"
#include "support/fake_mmr.h"

#include "waffle/board/boot.h"
#include "waffle/boot/handoff.h"
#include "waffle/boot/memmap.h"
#include "waffle/drivers/bf70x/coremmr.h"

#define CONFIG 0x88000000u	/* the kernel's configuration block, anywhere in DDR */
#define SPAN 0x10000u

/* The page's memory where the board has it; NULL when this host has no room
 * there. */
static uint8_t *map_at(uint32_t addr)
{
	void *want = (void *)(uintptr_t)addr;
	void *got = mmap(want, SPAN, PROT_READ | PROT_WRITE,
			 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (got == MAP_FAILED)
		return NULL;
	if (got != want) {
		(void)munmap(got, SPAN);
		return NULL;
	}
	return got;
}

static uint32_t *field(uint32_t off)
{
	return (uint32_t *)(uintptr_t)(CONFIG + off);
}

int main(void)
{
	static const struct {
		uint32_t dst, n;
	} calls[] = {
		{ 0x84000100u, 16u },		/* DDR, a header's words */
		{ 0x11A00020u, 0u },		/* nothing to copy */
		{ 0x11A00020u, 0x40u },		/* L1 code, whole words */
		{ 0x11A0010Du, 13u },		/* ... and neither end on one */
		{ 0x11800021u, 5u },		/* L1 data */
		{ 0x84000403u, 0x1001u },	/* DDR, odd at both ends */
		{ 0x08004001u, 0x7Fu },		/* L2 */
	};
	static const uint32_t places[] = {
		CONFIG, S01_STAGING_START, 0x84000000u, 0x11A00000u, 0x11800000u, 0x08000000u,
	};
	const uint8_t *staged = (const uint8_t *)(uintptr_t)S01_STAGING_START;
	uint32_t src = 0;

	for (unsigned i = 0; i < ARRAY_LEN(places); i++)
		if (map_at(places[i]) == NULL) {
			printf("test_board_load_fn: SKIPPED, no memory at 0x%08x on this host\n",
			       (unsigned)places[i]);
			return 0;
		}
	fake_mmr_reset();
	fake_core_reset();
	fake_mmr_set(L1DM_DCTL, 0x5u);
	for (uint32_t i = 0; i < SPAN; i++)
		((uint8_t *)(uintptr_t)S01_STAGING_START)[i] = (uint8_t)(i * 7u + (i >> 8) + 1u);

	for (unsigned i = 0; i < ARRAY_LEN(calls); i++) {
		uint8_t *d = (uint8_t *)(uintptr_t)calls[i].dst;
		const uint32_t n = calls[i].n;

		memset(d - 8, 0xEE, n + 16u);
		*field(S05_CFG_PSOURCE) = src;
		*field(S05_CFG_PDEST) = calls[i].dst;
		*field(S05_CFG_COUNT) = n;
		CHECK(opxy_load_fn(CONFIG) == 0u);	/* S-05.009 */
		CHECK(memcmp(d, staged + src, n) == 0);
		CHECK(d[-1] == 0xEEu && d[n] == 0xEEu);
		src += n;
		CHECK(*field(S05_CFG_PSOURCE) == src);
		CHECK(fake_mmr_get(L1DM_DCTL) == 0x5u);	/* ENX as it was */
	}
	return check_summary("test_board_load_fn");
}
