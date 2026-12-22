/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_POOL_H
#define DYNSWAP_POOL_H

#include "common.h"
#include "config.h"
#include "proc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

struct ds_pool_file {
	char name[256];
	char path[PATH_MAX];
	uint64_t size;
	uint64_t used;
	bool active;
	time_t mtime;
	unsigned serial;
};

struct ds_pool {
	int dirfd;
	bool available;
	char directory[PATH_MAX];
	long fs_magic;
	char fs_name[32];
	bool btrfs;

	struct ds_pool_file *files;
	size_t count;
	size_t capacity;
	unsigned next_serial;

	uint64_t active_bytes;
	uint64_t used_bytes;
	uint64_t spare_bytes;
	unsigned active_count;
	unsigned spare_count;
};

int ds_pool_open(struct ds_pool *pool, const struct ds_config *config,
		 bool create, char *error, size_t error_size);
void ds_pool_close(struct ds_pool *pool);
int ds_pool_scan(struct ds_pool *pool, char *error, size_t error_size);
int ds_pool_refresh_active(struct ds_pool *pool,
			   const struct ds_swap_list *swaps, char *error,
			   size_t error_size);

int ds_pool_create_file(struct ds_pool *pool, uint64_t size,
			const struct ds_config *config,
			ds_alloc_mode allocation, struct ds_pool_file **created,
			char *error, size_t error_size);
int ds_pool_activate(struct ds_pool *pool, struct ds_pool_file *file,
		     const struct ds_config *config, char *error,
		     size_t error_size);
int ds_pool_deactivate(struct ds_pool *pool, struct ds_pool_file *file,
		       char *error, size_t error_size);
int ds_pool_delete(struct ds_pool *pool, struct ds_pool_file *file,
		   char *error, size_t error_size);

int ds_pool_grow(struct ds_pool *pool, uint64_t want,
		 const struct ds_config *config, uint64_t disk_free,
		 uint64_t disk_reserve, struct ds_pool_file **activated,
		 char *error, size_t error_size);

struct ds_pool_file *ds_pool_find_spare(struct ds_pool *pool, uint64_t want);
struct ds_pool_file *ds_pool_find_victim(struct ds_pool *pool);
struct ds_pool_file *ds_pool_find_path(struct ds_pool *pool, const char *path);

int ds_pool_trim(struct ds_pool *pool, const struct ds_config *config,
		 uint64_t disk_free, uint64_t disk_reserve, char *error,
		 size_t error_size);
int ds_pool_ensure_spare(struct ds_pool *pool, const struct ds_config *config,
			 uint64_t disk_free, uint64_t disk_reserve,
			 char *error, size_t error_size);
void ds_pool_recalculate(struct ds_pool *pool);

uint64_t ds_pool_disk_reserve(const struct ds_config *config,
			      uint64_t disk_total);

#endif /* DYNSWAP_POOL_H */