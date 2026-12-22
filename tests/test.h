/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_TEST_H
#define DYNSWAP_TEST_H

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                       \
	do {                                                                   \
		if (!(condition)) {                                            \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, \
				__LINE__, #condition);                         \
			return 1;                                              \
		}                                                              \
	} while (0)

#define CHECK_EQ_U64(actual, expected)                                         \
	do {                                                                   \
		uint64_t a_ = (uint64_t)(actual);                              \
		uint64_t e_ = (uint64_t)(expected);                            \
		if (a_ != e_) {                                                \
			fprintf(stderr,                                        \
				"%s:%d: expected %llu, got %llu (%s)\n",      \
				__FILE__, __LINE__,                            \
				(unsigned long long)e_,                        \
				(unsigned long long)a_, #actual);              \
			return 1;                                              \
		}                                                              \
	} while (0)

#define CHECK_EQ_INT(actual, expected)                                         \
	do {                                                                   \
		long long a_ = (long long)(actual);                            \
		long long e_ = (long long)(expected);                          \
		if (a_ != e_) {                                                \
			fprintf(stderr,                                        \
				"%s:%d: expected %lld, got %lld (%s)\n",      \
				__FILE__, __LINE__, e_, a_, #actual);          \
			return 1;                                              \
		}                                                              \
	} while (0)

#define CHECK_STREQ(actual, expected)                                          \
	do {                                                                   \
		const char *a_ = (actual);                                     \
		const char *e_ = (expected);                                   \
		if (a_ == NULL || strcmp(a_, e_) != 0) {                       \
			fprintf(stderr, "%s:%d: expected \"%s\", got \"%s\"\n", \
				__FILE__, __LINE__, e_,                        \
				a_ != NULL ? a_ : "(null)");                   \
			return 1;                                              \
		}                                                              \
	} while (0)

int test_util(void);
int test_config(void);
int test_proc(void);
int test_swapfile(void);
int test_pool(void);
int test_policy(void);
int test_monitor(void);
int test_metrics(void);

#endif /* DYNSWAP_TEST_H */