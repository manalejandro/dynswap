/* SPDX-License-Identifier: MIT */
#include "monitor.h"

#include <string.h>

static double counter_rate(uint64_t current, uint64_t previous, double seconds,
			   double scale)
{
	if (current < previous)
		return 0.0;
	return ((double)(current - previous) * scale) / seconds;
}

void ds_monitor_init(struct ds_monitor *monitor)
{
	memset(monitor, 0, sizeof(*monitor));
}

void ds_monitor_update(struct ds_monitor *monitor,
		       const struct ds_sample *sample, struct ds_rates *rates)
{
	memset(rates, 0, sizeof(*rates));
	rates->interval_ms = 0;

	if (monitor->have_previous && sample->timestamp_ms > monitor->previous_ms) {
		double seconds =
			(double)(sample->timestamp_ms - monitor->previous_ms) /
			1000.0;
		long page_size = sample->page_size > 0 ? sample->page_size
						       : monitor->page_size;

		if (seconds > 0.0 && seconds < 600.0) {
			rates->pswpout_bytes_per_sec = counter_rate(
				sample->vmstat.pswpout, monitor->previous_pswpout,
				seconds, (double)page_size);
			rates->pswpin_bytes_per_sec = counter_rate(
				sample->vmstat.pswpin, monitor->previous_pswpin,
				seconds, (double)page_size);
			rates->majfault_per_sec = counter_rate(
				sample->vmstat.pgmajfault, monitor->previous_majfault,
				seconds, 1.0);
			rates->direct_reclaim_per_sec = counter_rate(
				sample->vmstat.pgscan_direct,
				monitor->previous_pgscan_direct, seconds, 1.0);
			rates->interval_ms =
				sample->timestamp_ms - monitor->previous_ms;
		}
	}

	monitor->have_previous = true;
	monitor->previous_ms = sample->timestamp_ms;
	monitor->previous_pswpin = sample->vmstat.pswpin;
	monitor->previous_pswpout = sample->vmstat.pswpout;
	monitor->previous_majfault = sample->vmstat.pgmajfault;
	monitor->previous_pgscan_direct = sample->vmstat.pgscan_direct;
	monitor->page_size = sample->page_size;
}