/* SPDX-License-Identifier: MIT */
#include "test.h"

struct test_case {
	const char *name;
	int (*function)(void);
};

static const struct test_case cases[] = {
	{ "util", test_util },
	{ "config", test_config },
	{ "proc", test_proc },
	{ "swapfile", test_swapfile },
	{ "pool", test_pool },
	{ "policy", test_policy },
	{ "monitor", test_monitor },
	{ "metrics", test_metrics },
};

int main(void)
{
	unsigned failures = 0;
	size_t index;

	for (index = 0; index < sizeof(cases) / sizeof(cases[0]); index++) {
		int result = cases[index].function();
		if (result != 0) {
			fprintf(stderr, "FAIL %s\n", cases[index].name);
			failures++;
		} else {
			printf("ok   %s\n", cases[index].name);
		}
	}
	printf("\n%u test group(s) failed\n", failures);
	return failures == 0 ? 0 : 1;
}