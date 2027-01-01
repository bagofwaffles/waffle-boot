/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef FUZZ_MEMFS_H
#define FUZZ_MEMFS_H

/*
 * A small volume in memory for the fuzzers: files and folders by their whole
 * path ("/a/b"), each name once, every folder on a path there. It checks what
 * it is asked: a path of another form is a finding.
 */
#include <stdbool.h>

#include "fuzz.h"

#define MF_NODES 48
#define MF_PATH 800u
#define MF_DATA 8192u

struct mf_node {
	bool used, dir;
	uint32_t len, mtime;
	char path[MF_PATH];
	uint8_t data[MF_DATA];
};

static struct mf_node mf[MF_NODES];

static inline void mf_reset(void)
{
	for (int i = 0; i < MF_NODES; i++)
		mf[i].used = false;
}

static inline void mf_path_ok(const char *path)
{
	const char *c = path;

	FZ_CHECK(path[0] == '/' && strlen(path) < MF_PATH,
		 "a path starts at the root and fits");
	while (*c == '/') {
		const char *s = ++c;

		while (*c != '\0' && *c != '/')
			c++;
		FZ_CHECK(c != s || path[1] == '\0', "no empty name in a path");
		FZ_CHECK(!(c - s == 1 && s[0] == '.') &&
			 !(c - s == 2 && s[0] == '.' && s[1] == '.'),
			 "no name of a path is . or ..");
	}
}

static inline int mf_find(const char *path)
{
	mf_path_ok(path);
	for (int i = 0; i < MF_NODES; i++)
		if (mf[i].used && strcmp(mf[i].path, path) == 0)
			return i;
	return -1;
}

/* The folder a path is in is there ("" and "/" are the root). */
static inline bool mf_parent(const char *path)
{
	char up[MF_PATH];
	const size_t n = (size_t)(strrchr(path, '/') - path);
	int i;

	if (n == 0)
		return true;
	memcpy(up, path, n);
	up[n] = '\0';
	i = mf_find(up);
	return i >= 0 && mf[i].dir;
}

/* A new node, or -1 when there is no room or no folder for it. */
static inline int mf_add(const char *path, bool dir)
{
	FZ_CHECK(mf_find(path) < 0, "a name made once");
	if (!mf_parent(path))
		return -1;
	for (int i = 0; i < MF_NODES; i++) {
		if (mf[i].used)
			continue;
		mf[i].used = true;
		mf[i].dir = dir;
		mf[i].len = 0;
		mf[i].mtime = 1000000000u;
		strcpy(mf[i].path, path);
		return i;
	}
	return -1;
}

static inline bool mf_append(int i, const uint8_t *p, size_t n)
{
	if (n > MF_DATA - mf[i].len)
		return false;
	memcpy(mf[i].data + mf[i].len, p, n);
	mf[i].len += (uint32_t)n;
	return true;
}

/* Node i's name when it is directly in folder dir ("" or "/": the root). */
static inline const char *mf_child(int i, const char *dir)
{
	const size_t d = strcmp(dir, "/") == 0 ? 0 : strlen(dir);
	const char *last;

	if (!mf[i].used)
		return NULL;
	last = strrchr(mf[i].path, '/');
	return (size_t)(last - mf[i].path) == d &&
	       memcmp(mf[i].path, dir, d) == 0 ? last + 1 : NULL;
}

/* Node i is path or beneath it. */
static inline bool mf_under(int i, const char *path)
{
	const size_t n = strlen(path);

	return mf[i].used && strncmp(mf[i].path, path, n) == 0 &&
	       (mf[i].path[n] == '\0' || mf[i].path[n] == '/');
}

static inline void mf_remove(const char *path)
{
	for (int i = 0; i < MF_NODES; i++)
		if (mf_under(i, path))
			mf[i].used = false;
}

/* path and what is beneath it under its new name; false when that is taken,
 * inside path itself, has no folder, or is too long. */
static inline bool mf_rename(const char *from, const char *to)
{
	const size_t a = strlen(from), b = strlen(to);
	char moved[MF_PATH];
	const int i = mf_find(from);

	if (i < 0 || mf_find(to) >= 0 || !mf_parent(to) ||
	    (strncmp(to, from, a) == 0 && to[a] == '/'))
		return false;
	for (int k = 0; k < MF_NODES; k++)
		if (mf_under(k, from) && strlen(mf[k].path) - a + b >= MF_PATH)
			return false;
	for (int k = 0; k < MF_NODES; k++) {
		if (!mf_under(k, from))
			continue;
		memcpy(moved, to, b);
		strcpy(moved + b, mf[k].path + a);
		strcpy(mf[k].path, moved);
	}
	return true;
}

#endif /* FUZZ_MEMFS_H */
