/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "proc.h"

static int check_meminfo(void)
{
	const char *text =
		"MemTotal:       16384000 kB\n"
		"MemFree:         2000000 kB\n"
		"MemAvailable:    8000000 kB\n"
		"Buffers:          100000 kB\n"
		"Cached:          4000000 kB\n"
		"SwapCached:            8 kB\n"
		"Active:          5000000 kB\n"
		"Inactive:        6000000 kB\n"
		"Dirty:               100 kB\n"
		"Writeback:             0 kB\n"
		"AnonPages:       3000000 kB\n"
		"Mapped:          1000000 kB\n"
		"Shmem:            200000 kB\n"
		"Slab:             500000 kB\n"
		"SReclaimable:     300000 kB\n"
		"SUnreclaim:       200000 kB\n"
		"SwapTotal:       4000000 kB\n"
		"SwapFree:        3000000 kB\n"
		"Zswap:             12345 kB\n"
		"Zswapped:          54321 kB\n";
	struct ds_meminfo meminfo;

	CHECK_EQ_INT(ds_parse_meminfo(text, &meminfo), 0);
	CHECK_EQ_U64(meminfo.total, 16384000ULL * 1024);
	CHECK_EQ_U64(meminfo.available, 8000000ULL * 1024);
	CHECK_EQ_U64(meminfo.swap_total, 4000000ULL * 1024);
	CHECK_EQ_U64(meminfo.swap_free, 3000000ULL * 1024);
	CHECK_EQ_U64(meminfo.zswap, 12345ULL * 1024);
	CHECK_EQ_U64(meminfo.zswapped, 54321ULL * 1024);

	CHECK_EQ_INT(ds_parse_meminfo(
			     "MemTotal: 1000 kB\nMemFree: 100 kB\n"
			     "Buffers: 50 kB\nCached: 200 kB\n",
			     &meminfo),
		     0);
	CHECK_EQ_U64(meminfo.available, 350ULL * 1024);
	CHECK_EQ_U64(meminfo.swap_total, 0);
	CHECK(ds_parse_meminfo("MemFree: 100 kB\n", &meminfo) != 0);
	return 0;
}

static int check_pressure(void)
{
	const char *text =
		"some avg10=1.25 avg60=0.50 avg300=0.10 total=12345\n"
		"full avg10=0.25 avg60=0.10 avg300=0.01 total=678\n";
	struct ds_pressure pressure;

	CHECK_EQ_INT(ds_parse_pressure(text, &pressure), 0);
	CHECK(pressure.available);
	CHECK(pressure.some10 > 1.24 && pressure.some10 < 1.26);
	CHECK(pressure.some60 > 0.49 && pressure.some60 < 0.51);
	CHECK(pressure.full10 > 0.24 && pressure.full10 < 0.26);
	CHECK_EQ_U64(pressure.some_total_us, 12345);
	CHECK_EQ_U64(pressure.full_total_us, 678);
	CHECK(ds_parse_pressure("nonsense\n", &pressure) != 0);
	return 0;
}

static int check_vmstat(void)
{
	const char *text =
		"nr_free_pages 123\n"
		"pswpin 10\n"
		"pswpout 20\n"
		"pgmajfault 30\n"
		"pgscan_direct 40\n"
		"pgscan_direct_throttle 2\n"
		"allocstall_dma 1\n"
		"allocstall_normal 3\n";
	struct ds_vmstat vmstat;

	CHECK_EQ_INT(ds_parse_vmstat(text, &vmstat), 0);
	CHECK_EQ_U64(vmstat.pswpin, 10);
	CHECK_EQ_U64(vmstat.pswpout, 20);
	CHECK_EQ_U64(vmstat.pgmajfault, 30);
	CHECK_EQ_U64(vmstat.pgscan_direct, 42);
	CHECK_EQ_U64(vmstat.allocstall, 4);
	return 0;
}

static int check_swaps(void)
{
	const char *text =
		"Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n"
		"/dev/dm-3                               partition\t7798780\t\t1280\t\t-2\n"
		"/var/lib/dyn swap/dynswap-0001-4096.swap\tfile\t4096\t\t128\t\t100\n";
	struct ds_swap_list list;
	const struct ds_swap_entry *entry;

	ds_swap_list_init(&list);
	CHECK_EQ_INT(ds_parse_swaps(text, &list), 0);
	CHECK_EQ_U64(list.count, 2);
	CHECK_STREQ(list.items[0].path, "/dev/dm-3");
	CHECK_STREQ(list.items[0].type, "partition");
	CHECK_EQ_U64(list.items[0].size_kb, 7798780);
	CHECK_EQ_U64(list.items[0].used_kb, 1280);
	CHECK_EQ_INT(list.items[0].priority, -2);
	CHECK_STREQ(list.items[1].path, "/var/lib/dyn swap/dynswap-0001-4096.swap");
	CHECK_STREQ(list.items[1].type, "file");
	CHECK_EQ_INT(list.items[1].priority, 100);
	entry = ds_swap_list_find(&list, "/var/lib/dyn swap/dynswap-0001-4096.swap");
	CHECK(entry != NULL);
	CHECK_EQ_U64(ds_swap_list_total(&list, false), (7798780ULL + 4096ULL) * 1024);
	CHECK_EQ_U64(ds_swap_list_total(&list, true), (1280ULL + 128ULL) * 1024);
	ds_swap_list_free(&list);
	return 0;
}

int test_proc(void)
{
	if (check_meminfo() != 0)
		return 1;
	if (check_pressure() != 0)
		return 1;
	if (check_vmstat() != 0)
		return 1;
	if (check_swaps() != 0)
		return 1;
	return 0;
}