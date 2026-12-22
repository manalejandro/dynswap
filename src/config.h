/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_CONFIG_H
#define DYNSWAP_CONFIG_H

#include "common.h"
#include "log.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DS_DEFAULT_CONFIG_PATH "/etc/dynswap/dynswap.conf"
#define DS_DEFAULT_SWAP_DIR "/var/lib/dynswap/swap"
#define DS_DEFAULT_RUN_DIR "/run/dynswap"
#define DS_FILE_PREFIX "dynswap-"
#define DS_FILE_SUFFIX ".swap"

typedef enum {
	DS_DISCARD_NONE = 0,
	DS_DISCARD_ONCE,
	DS_DISCARD_PAGES
} ds_discard_mode;

typedef enum {
	DS_ALLOC_AUTO = 0,
	DS_ALLOC_FALLOCATE,
	DS_ALLOC_ZERO
} ds_alloc_mode;

struct ds_config {
	char swap_dir[PATH_MAX];
	char run_dir[PATH_MAX];
	char metrics_path[PATH_MAX];

	uint64_t interval_ms;
	ds_log_level log_level;

	uint64_t min_swap;
	uint64_t max_swap;
	double max_swap_ratio;
	uint64_t min_file;
	uint64_t max_file;
	unsigned max_files;
	int priority;
	ds_discard_mode discard;
	ds_alloc_mode allocation;

	double grow_threshold;
	double shrink_threshold;
	double low_watermark;
	double psi_some_high;
	double psi_full_high;
	double psi_full_critical;
	double pswpout_high_mib;
	double io_caution;

	uint64_t grow_cooldown_ms;
	uint64_t shrink_cooldown_ms;
	uint64_t settle_ms;
	uint64_t lookahead_ms;
	double ewma_alpha;
	double growth_factor;

	uint64_t disk_reserve;
	double disk_reserve_percent;

	bool warm_pool;
	uint64_t spare_pool;
	unsigned spare_files;
	uint64_t spare_ttl_ms;

	double max_swapoff_used_ratio;

	bool metrics;
	bool notify;
	bool dry_run;
};

void ds_config_defaults(struct ds_config *config);
int ds_config_load(struct ds_config *config, const char *path, bool required,
		   char *error, size_t error_size);
int ds_config_set(struct ds_config *config, const char *key, const char *value,
		  char *error, size_t error_size);
int ds_config_validate(const struct ds_config *config, char *error,
		       size_t error_size);

uint64_t ds_config_resolved_max_swap(const struct ds_config *config,
				     uint64_t mem_total);

const char *ds_discard_mode_name(ds_discard_mode mode);
const char *ds_alloc_mode_name(ds_alloc_mode mode);

#endif /* DYNSWAP_CONFIG_H */