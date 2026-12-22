/* SPDX-License-Identifier: MIT */
/*
 * dynswap - pressure-adaptive swap management for Linux
 *
 * Small, dependency-free helpers shared by the whole project.
 */
#ifndef DYNSWAP_COMMON_H
#define DYNSWAP_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define DS_ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#define DS_MIN(a, b) ((a) < (b) ? (a) : (b))
#define DS_MAX(a, b) ((a) > (b) ? (a) : (b))

#define DS_MIB (1024ULL * 1024ULL)
#define DS_GIB (1024ULL * 1024ULL * 1024ULL)
#define DS_TIB (1024ULL * 1024ULL * 1024ULL * 1024ULL)

static inline uint64_t ds_clamp_u64(uint64_t value, uint64_t low, uint64_t high)
{
	if (value < low)
		return low;
	if (value > high)
		return high;
	return value;
}

static inline double ds_clamp_double(double value, double low, double high)
{
	if (value < low)
		return low;
	if (value > high)
		return high;
	return value;
}

static inline uint64_t ds_align_down(uint64_t value, uint64_t alignment)
{
	if (alignment == 0)
		return value;
	return value - (value % alignment);
}

static inline uint64_t ds_align_up(uint64_t value, uint64_t alignment)
{
	if (alignment == 0)
		return value;
	return ds_align_down(value + alignment - 1, alignment);
}

static inline bool ds_streq(const char *a, const char *b)
{
	if (a == NULL || b == NULL)
		return a == b;
	while (*a != '\0' && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

#endif /* DYNSWAP_COMMON_H */