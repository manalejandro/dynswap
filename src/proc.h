/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_PROC_H
#define DYNSWAP_PROC_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ds_meminfo {
	uint64_t total;
	uint64_t free;
	uint64_t available;
	uint64_t buffers;
	uint64_t cached;
	uint64_t swap_cached;
	uint64_t active;
	uint64_t inactive;
	uint64_t dirty;
	uint64_t writeback;
	uint64_t anon_pages;
	uint64_t mapped;
	uint64_t shmem;
	uint64_t slab;
	uint64_t sreclaimable;
	uint64_t sunreclaim;
	uint64_t swap_total;
	uint64_t swap_free;
	uint64_t zswap;
	uint64_t zswapped;
};

struct ds_pressure {
	bool available;
	double some10;
	double some60;
	double some300;
	double full10;
	double full60;
	double full300;
	uint64_t some_total_us;
	uint64_t full_total_us;
};

struct ds_vmstat {
	uint64_t pswpin;
	uint64_t pswpout;
	uint64_t pgmajfault;
	uint64_t pgscan_direct;
	uint64_t allocstall;
};

struct ds_swap_entry {
	char path[PATH_MAX];
	char type[16];
	uint64_t size_kb;
	uint64_t used_kb;
	int priority;
};

struct ds_swap_list {
	struct ds_swap_entry *items;
	size_t count;
	size_t capacity;
};

struct ds_sample {
	uint64_t timestamp_ms;
	long page_size;
	struct ds_meminfo meminfo;
	struct ds_pressure memory_pressure;
	struct ds_pressure io_pressure;
	struct ds_vmstat vmstat;
	double load1;
	double load5;
	double load15;
	struct ds_swap_list swaps;
};

int ds_parse_meminfo(const char *text, struct ds_meminfo *meminfo);
int ds_parse_pressure(const char *text, struct ds_pressure *pressure);
int ds_parse_vmstat(const char *text, struct ds_vmstat *vmstat);
int ds_parse_swaps(const char *text, struct ds_swap_list *list);

int ds_proc_meminfo(struct ds_meminfo *meminfo);
int ds_proc_pressure(const char *path, struct ds_pressure *pressure);
int ds_proc_vmstat(struct ds_vmstat *vmstat);
int ds_proc_swaps(struct ds_swap_list *list);

void ds_swap_list_init(struct ds_swap_list *list);
void ds_swap_list_free(struct ds_swap_list *list);
const struct ds_swap_entry *ds_swap_list_find(const struct ds_swap_list *list,
					      const char *path);
uint64_t ds_swap_list_total(const struct ds_swap_list *list, bool used);

int ds_sample_read(struct ds_sample *sample, char *error, size_t error_size);
void ds_sample_free(struct ds_sample *sample);

#endif /* DYNSWAP_PROC_H */