/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef FUZZ_H
#define FUZZ_H

/*
 * What the fuzzers of the bootloader's own parsers share: the input read as
 * fields (past its end every field is zero or empty), and a check of what
 * must hold whatever the input is, which ends the run as a finding.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FZ_CHECK(cond, what)						\
	do {								\
		if (!(cond)) {						\
			fprintf(stderr, "%s:%d: does not hold: %s\n",	\
				__FILE__, __LINE__, what);		\
			abort();					\
		}							\
	} while (0)

struct fz {
	const uint8_t *p;
	size_t n;
};

static inline uint8_t fz_u8(struct fz *f)
{
	if (f->n == 0)
		return 0;
	f->n--;
	return *f->p++;
}

static inline uint32_t fz_u16(struct fz *f)
{
	const uint32_t lo = fz_u8(f);

	return lo | (uint32_t)fz_u8(f) << 8;
}

static inline uint32_t fz_u32(struct fz *f)
{
	const uint32_t lo = fz_u16(f);

	return lo | fz_u16(f) << 16;
}

/* The next n bytes, or what is left: their number in *got. */
static inline const uint8_t *fz_take(struct fz *f, size_t n, size_t *got)
{
	const uint8_t *p = f->p;

	*got = n < f->n ? n : f->n;
	f->p += *got;
	f->n -= *got;
	return p;
}

/* A copy of n bytes with nothing after them, so that a read past their end
 * is one AddressSanitizer sees. The caller frees it. */
static inline uint8_t *fz_exact(const uint8_t *p, size_t n)
{
	uint8_t *c = malloc(n != 0 ? n : 1);

	if (c == NULL)
		abort();
	if (n != 0)
		memcpy(c, p, n);
	return c;
}

static inline void fz_put16(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static inline void fz_put32(uint8_t *p, uint32_t v)
{
	fz_put16(p, v);
	fz_put16(p + 2, v >> 16);
}

static inline uint32_t fz_get16(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static inline uint32_t fz_get32(const uint8_t *p)
{
	return fz_get16(p) | fz_get16(p + 2) << 16;
}

#endif /* FUZZ_H */
