/* SPDX-License-Identifier: MIT */
#include "runtime.h"

#include <string.h>
#include <sys/statvfs.h>

void ds_disk_space(const struct ds_pool *pool, const struct ds_config *config,
		   uint64_t *total, uint64_t *free_bytes)
{
	struct statvfs fs;

	*total = 0;
	*free_bytes = 0;
	if (pool->dirfd >= 0) {
		if (fstatvfs(pool->dirfd, &fs) == 0) {
			uint64_t block_size =
				fs.f_frsize != 0 ? fs.f_frsize : fs.f_bsize;
			*total = (uint64_t)fs.f_blocks * block_size;
			*free_bytes = (uint64_t)fs.f_bavail * block_size;
			return;
		}
	}
	if (statvfs(config->swap_dir, &fs) == 0) {
		uint64_t block_size =
			fs.f_frsize != 0 ? fs.f_frsize : fs.f_bsize;
		*total = (uint64_t)fs.f_blocks * block_size;
		*free_bytes = (uint64_t)fs.f_bavail * block_size;
	}
}

void ds_fill_policy_input(const struct ds_config *config,
			  const struct ds_sample *sample,
			  const struct ds_pool *pool,
			  const struct ds_rates *rates,
			  struct ds_policy_input *input)
{
	uint64_t disk_total;
	uint64_t disk_free;

	memset(input, 0, sizeof(*input));
	ds_disk_space(pool, config, &disk_total, &disk_free);

	input->now_ms = sample->timestamp_ms;
	input->mem_total = sample->meminfo.total;
	input->mem_available = sample->meminfo.available;
	input->swap_total = sample->meminfo.swap_total;
	input->swap_free = sample->meminfo.swap_free;
	input->managed_active_bytes = pool->active_bytes;
	input->managed_used_bytes = pool->used_bytes;
	input->managed_active_files = pool->active_count;
	input->managed_spare_files = pool->spare_count;
	input->unmanaged_swap_bytes =
		input->swap_total > pool->active_bytes
			? input->swap_total - pool->active_bytes
			: 0;
	input->disk_total = disk_total;
	input->disk_free = disk_free;
	input->max_swap = ds_config_resolved_max_swap(config, input->mem_total);
	input->min_swap = config->min_swap;
	if (input->max_swap < input->min_swap)
		input->max_swap = input->min_swap;

	input->psi_available = sample->memory_pressure.available;
	input->memory_some10 = sample->memory_pressure.some10;
	input->memory_some60 = sample->memory_pressure.some60;
	input->memory_full10 = sample->memory_pressure.full10;
	input->memory_full60 = sample->memory_pressure.full60;
	input->io_some10 = sample->io_pressure.some10;
	input->io_full10 = sample->io_pressure.full10;
	input->rates = *rates;
}