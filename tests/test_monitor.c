/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "monitor.h"

int test_monitor(void)
{
	struct ds_monitor monitor;
	struct ds_sample sample;
	struct ds_rates rates;

	ds_monitor_init(&monitor);
	memset(&sample, 0, sizeof(sample));
	sample.page_size = 4096;
	sample.timestamp_ms = 1000;
	sample.vmstat.pswpin = 10;
	sample.vmstat.pswpout = 20;
	sample.vmstat.pgmajfault = 30;
	sample.vmstat.pgscan_direct = 40;
	ds_monitor_update(&monitor, &sample, &rates);
	CHECK_EQ_U64(rates.pswpout_bytes_per_sec, 0);
	CHECK_EQ_U64(rates.majfault_per_sec, 0);

	sample.timestamp_ms = 11000;
	sample.vmstat.pswpin = 20;
	sample.vmstat.pswpout = 120;
	sample.vmstat.pgmajfault = 80;
	sample.vmstat.pgscan_direct = 140;
	ds_monitor_update(&monitor, &sample, &rates);
	CHECK_EQ_U64(rates.pswpout_bytes_per_sec, 100 * 4096 / 10);
	CHECK_EQ_U64(rates.pswpin_bytes_per_sec, 10 * 4096 / 10);
	CHECK_EQ_U64(rates.majfault_per_sec, 50 / 10);
	CHECK_EQ_U64(rates.direct_reclaim_per_sec, 100 / 10);
	CHECK_EQ_U64(rates.interval_ms, 10000);

	sample.timestamp_ms = 12000;
	sample.vmstat.pswpout = 1;
	ds_monitor_update(&monitor, &sample, &rates);
	CHECK_EQ_U64(rates.pswpout_bytes_per_sec, 0);

	ds_monitor_update(&monitor, &sample, &rates);
	CHECK_EQ_U64(rates.interval_ms, 0);
	return 0;
}