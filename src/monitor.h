/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_MONITOR_H
#define DYNSWAP_MONITOR_H

#include "proc.h"

#include <stdbool.h>
#include <stdint.h>

struct ds_rates {
	double pswpout_bytes_per_sec;
	double pswpin_bytes_per_sec;
	double majfault_per_sec;
	double direct_reclaim_per_sec;
	uint64_t interval_ms;
};

struct ds_monitor {
	bool have_previous;
	uint64_t previous_ms;
	uint64_t previous_pswpin;
	uint64_t previous_pswpout;
	uint64_t previous_majfault;
	uint64_t previous_pgscan_direct;
	long page_size;
};

void ds_monitor_init(struct ds_monitor *monitor);
void ds_monitor_update(struct ds_monitor *monitor,
		       const struct ds_sample *sample, struct ds_rates *rates);

#endif /* DYNSWAP_MONITOR_H */