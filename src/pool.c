/* SPDX-License-Identifier: MIT */
#include "pool.h"

#include "log.h"
#include "swapfile.h"
#include "util.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

#define SET_ERROR(...)                                                          \
	do {                                                                     \
		if (error != NULL && error_size > 0)                              \
			snprintf(error, error_size, __VA_ARGS__);                  \
	} while (0)

static int compare_serial(const void *left, const void *right)
{
	const struct ds_pool_file *a = left;
	const struct ds_pool_file *b = right;
	if (a->serial < b->serial)
		return -1;
	if (a->serial > b->serial)
		return 1;
	return strcmp(a->name, b->name);
}

static int append_file(struct ds_pool *pool, const struct ds_pool_file *file)
{
	if (pool->count == pool->capacity) {
		size_t capacity = pool->capacity == 0 ? 8 : pool->capacity * 2;
		struct ds_pool_file *items =
			realloc(pool->files, capacity * sizeof(*items));
		if (items == NULL)
			return -1;
		pool->files = items;
		pool->capacity = capacity;
	}
	pool->files[pool->count++] = *file;
	return 0;
}

static void remove_index(struct ds_pool *pool, size_t index)
{
	if (index >= pool->count)
		return;
	if (index + 1 < pool->count) {
		memmove(&pool->files[index], &pool->files[index + 1],
			(pool->count - index - 1) * sizeof(pool->files[0]));
	}
	pool->count--;
}

void ds_pool_recalculate(struct ds_pool *pool)
{
	size_t index;

	pool->active_bytes = 0;
	pool->used_bytes = 0;
	pool->spare_bytes = 0;
	pool->active_count = 0;
	pool->spare_count = 0;
	for (index = 0; index < pool->count; index++) {
		if (pool->files[index].active) {
			pool->active_bytes += pool->files[index].size;
			pool->used_bytes += pool->files[index].used;
			pool->active_count++;
		} else {
			pool->spare_bytes += pool->files[index].size;
			pool->spare_count++;
		}
	}
}

int ds_pool_open(struct ds_pool *pool, const struct ds_config *config,
		 bool create, char *error, size_t error_size)
{
	struct statfs fs;
	char resolved[PATH_MAX];

	memset(pool, 0, sizeof(*pool));
	pool->dirfd = -1;
	pool->next_serial = 1;

	if (create &&
	    ds_prepare_directory(config->swap_dir, 0700, true) != 0) {
		SET_ERROR("cannot prepare swap directory %s: %s",
			  config->swap_dir, strerror(errno));
		return -1;
	}
	if (realpath(config->swap_dir, resolved) == NULL) {
		if (!create && errno == ENOENT)
			return 0;
		SET_ERROR("cannot resolve swap directory %s: %s",
			  config->swap_dir, strerror(errno));
		return -1;
	}
	if (statfs(resolved, &fs) != 0) {
		SET_ERROR("cannot stat filesystem for %s: %s", resolved,
			  strerror(errno));
		return -1;
	}
	if (create &&
	    ds_swapfile_detect_fs(resolved, &pool->fs_magic, pool->fs_name,
				  sizeof(pool->fs_name), error,
				  error_size) != 0)
		return -1;
	if (!create)
		ds_swapfile_detect_fs(resolved, &pool->fs_magic, pool->fs_name,
				      sizeof(pool->fs_name), error,
				      error_size);

	pool->dirfd = open(resolved, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (pool->dirfd < 0) {
		SET_ERROR("cannot open swap directory %s: %s", resolved,
			  strerror(errno));
		return -1;
	}
	ds_strlcpy(pool->directory, resolved, sizeof(pool->directory));
	pool->fs_magic = (long)fs.f_type;
	pool->btrfs = fs.f_type == BTRFS_SUPER_MAGIC;
	pool->available = true;

	if (pool->btrfs && create) {
		if (ds_swapfile_set_directory_nocow(pool->dirfd, resolved, error,
						    error_size) != 0) {
			ds_warn("could not set NOCOW on %s: %s", resolved,
				error != NULL ? error : "unknown error");
			SET_ERROR("cannot prepare btrfs swap directory %s",
				  resolved);
			close(pool->dirfd);
			pool->dirfd = -1;
			pool->available = false;
			return -1;
		}
	}
	return 0;
}

void ds_pool_close(struct ds_pool *pool)
{
	if (pool->dirfd >= 0)
		close(pool->dirfd);
	free(pool->files);
	memset(pool, 0, sizeof(*pool));
	pool->dirfd = -1;
}

int ds_pool_scan(struct ds_pool *pool, char *error, size_t error_size)
{
	DIR *directory;
	struct dirent *entry;
	long page_size = sysconf(_SC_PAGESIZE);
	int scan_error = 0;

	if (!pool->available || pool->dirfd < 0)
		return 0;
	if (page_size <= 0)
		page_size = 4096;
	pool->count = 0;
	pool->next_serial = 1;

	directory = fdopendir(dup(pool->dirfd));
	if (directory == NULL) {
		SET_ERROR("cannot list swap directory %s: %s", pool->directory,
			  strerror(errno));
		return -1;
	}
	rewinddir(directory);
	for (;;) {
		struct ds_pool_file file;
		struct stat st;
		uint64_t encoded_size;
		unsigned serial;

		errno = 0;
		entry = readdir(directory);
		if (entry == NULL) {
			scan_error = errno;
			break;
		}
		if (ds_swapfile_parse_name(entry->d_name, &serial,
					   &encoded_size) != 0)
			continue;
		if (fstatat(pool->dirfd, entry->d_name, &st,
			    AT_SYMLINK_NOFOLLOW) != 0)
			continue;
		if (!S_ISREG(st.st_mode))
			continue;
		if (geteuid() == 0 && st.st_uid != 0) {
			ds_warn("ignoring %s: it is not owned by root",
				entry->d_name);
			continue;
		}
		if ((st.st_mode & 077) != 0) {
			if (geteuid() == 0) {
				if (fchmodat(pool->dirfd, entry->d_name, 0600,
					     0) != 0) {
					ds_warn("cannot fix permissions on %s: %s",
						entry->d_name, strerror(errno));
					continue;
				}
			} else {
				continue;
			}
		}
		if (st.st_size < 0 || (uint64_t)st.st_size != encoded_size)
			continue;
		if (encoded_size == 0 ||
		    encoded_size % (uint64_t)page_size != 0)
			continue;

		memset(&file, 0, sizeof(file));
		ds_strlcpy(file.name, entry->d_name, sizeof(file.name));
		if (ds_path_join(file.path, sizeof(file.path), pool->directory,
				 entry->d_name) != 0)
			continue;
		file.size = encoded_size;
		file.mtime = st.st_mtime;
		file.serial = serial;
		if (append_file(pool, &file) != 0) {
			closedir(directory);
			SET_ERROR("out of memory while scanning %s",
				  pool->directory);
			return -1;
		}
		if (serial >= pool->next_serial)
			pool->next_serial = serial + 1;
	}
	if (scan_error != 0) {
		SET_ERROR("error while reading %s: %s", pool->directory,
			  strerror(scan_error));
		closedir(directory);
		return -1;
	}
	closedir(directory);

	qsort(pool->files, pool->count, sizeof(pool->files[0]), compare_serial);
	ds_pool_recalculate(pool);
	return 0;
}

struct ds_pool_file *ds_pool_find_path(struct ds_pool *pool, const char *path)
{
	size_t index;

	for (index = 0; index < pool->count; index++) {
		if (strcmp(pool->files[index].path, path) == 0)
			return &pool->files[index];
	}
	return NULL;
}

int ds_pool_refresh_active(struct ds_pool *pool,
			   const struct ds_swap_list *swaps, char *error,
			   size_t error_size)
{
	size_t index;

	(void)error;
	(void)error_size;
	for (index = 0; index < pool->count; index++) {
		pool->files[index].active = false;
		pool->files[index].used = 0;
	}
	for (index = 0; index < swaps->count; index++) {
		struct ds_pool_file *file =
			ds_pool_find_path(pool, swaps->items[index].path);
		if (file == NULL)
			continue;
		file->active = true;
		file->used = swaps->items[index].used_kb * 1024ULL;
		if (file->size != swaps->items[index].size_kb * 1024ULL)
			ds_debug("kernel reports %llu bytes for %s, expected %llu",
				 (unsigned long long)(swaps->items[index].size_kb *
						      1024ULL),
				 file->path, (unsigned long long)file->size);
	}
	ds_pool_recalculate(pool);
	return 0;
}

int ds_pool_create_file(struct ds_pool *pool, uint64_t size,
			const struct ds_config *config,
			ds_alloc_mode allocation,
			struct ds_pool_file **created, char *error,
			size_t error_size)
{
	struct ds_pool_file file;
	struct ds_config local = *config;
	char name[256];
	unsigned attempts;
	long page_size = sysconf(_SC_PAGESIZE);

	if (!pool->available || pool->dirfd < 0) {
		SET_ERROR("swap directory is not available");
		return -1;
	}
	if (page_size <= 0)
		page_size = 4096;
	size = ds_align_down(size, (uint64_t)page_size);
	if (size < config->min_file)
		size = config->min_file;
	if (size > config->max_file)
		size = config->max_file;
	if (size < (uint64_t)DS_SWAP_HEADER_MIN_PAGES * (uint64_t)page_size) {
		SET_ERROR("requested swap file is too small");
		return -1;
	}
	local.allocation = allocation;

	for (attempts = 0; attempts < 1000; attempts++) {
		struct stat st;
		unsigned serial = pool->next_serial++;

		memset(name, 0, sizeof(name));
		if (ds_swapfile_make_name(name, sizeof(name), serial, size) != 0) {
			SET_ERROR("cannot build a swap file name");
			return -1;
		}
		if (fstatat(pool->dirfd, name, &st, AT_SYMLINK_NOFOLLOW) == 0)
			continue;
		if (errno != ENOENT)
			continue;
		if (ds_swapfile_create(pool->dirfd, pool->directory, name, size,
				       &local, pool->btrfs, error,
				       error_size) != 0)
			return -1;

		memset(&file, 0, sizeof(file));
		ds_strlcpy(file.name, name, sizeof(file.name));
		if (ds_path_join(file.path, sizeof(file.path), pool->directory,
				 name) != 0) {
			unlinkat(pool->dirfd, name, 0);
			SET_ERROR("swap directory path is too long");
			return -1;
		}
		file.size = size;
		file.mtime = time(NULL);
		file.serial = serial;
		if (append_file(pool, &file) != 0) {
			unlinkat(pool->dirfd, name, 0);
			SET_ERROR("out of memory while adding a swap file");
			return -1;
		}
		qsort(pool->files, pool->count, sizeof(pool->files[0]),
		      compare_serial);
		ds_pool_recalculate(pool);
		if (created != NULL)
			*created = ds_pool_find_path(pool, file.path);
		return 0;
	}
	SET_ERROR("cannot find an unused swap file name");
	return -1;
}

int ds_pool_activate(struct ds_pool *pool, struct ds_pool_file *file,
		     const struct ds_config *config, char *error,
		     size_t error_size)
{
	int saved_errno = 0;

	if (file->active)
		return 0;
	if (ds_swapfile_swapon(file->path, config, error, error_size) != 0) {
		saved_errno = errno;
		errno = saved_errno;
		return -1;
	}
	file->active = true;
	file->used = 0;
	ds_pool_recalculate(pool);
	return 0;
}

int ds_pool_deactivate(struct ds_pool *pool, struct ds_pool_file *file,
		       char *error, size_t error_size)
{
	if (!file->active)
		return 0;
	if (ds_swapfile_swapoff(file->path, error, error_size) != 0)
		return -1;
	file->active = false;
	file->used = 0;
	ds_pool_recalculate(pool);
	return 0;
}

int ds_pool_delete(struct ds_pool *pool, struct ds_pool_file *file,
		   char *error, size_t error_size)
{
	size_t index;

	if (file->active) {
		SET_ERROR("refusing to delete active swap file %s", file->path);
		return -1;
	}
	if (unlinkat(pool->dirfd, file->name, 0) != 0 && errno != ENOENT) {
		SET_ERROR("cannot delete %s: %s", file->path, strerror(errno));
		return -1;
	}
	for (index = 0; index < pool->count; index++) {
		if (&pool->files[index] == file) {
			remove_index(pool, index);
			ds_pool_recalculate(pool);
			return 0;
		}
	}
	return 0;
}

struct ds_pool_file *ds_pool_find_spare(struct ds_pool *pool, uint64_t want)
{
	struct ds_pool_file *best = NULL;
	struct ds_pool_file *largest = NULL;
	size_t index;

	for (index = 0; index < pool->count; index++) {
		struct ds_pool_file *file = &pool->files[index];
		if (file->active)
			continue;
		if (largest == NULL || file->size > largest->size)
			largest = file;
		if (file->size >= want &&
		    (best == NULL || file->size < best->size))
			best = file;
	}
	return best != NULL ? best : largest;
}

struct ds_pool_file *ds_pool_find_victim(struct ds_pool *pool)
{
	struct ds_pool_file *victim = NULL;
	size_t index;

	for (index = 0; index < pool->count; index++) {
		struct ds_pool_file *file = &pool->files[index];
		if (!file->active)
			continue;
		if (victim == NULL || file->used < victim->used ||
		    (file->used == victim->used && file->size > victim->size))
			victim = file;
	}
	return victim;
}

int ds_pool_grow(struct ds_pool *pool, uint64_t want,
		 const struct ds_config *config, uint64_t disk_free,
		 uint64_t disk_reserve, struct ds_pool_file **activated,
		 char *error, size_t error_size)
{
	struct ds_pool_file *file;
	bool created = false;
	long page_size = sysconf(_SC_PAGESIZE);
	int saved_errno;

	if (pool->active_count >= config->max_files) {
		SET_ERROR("all %u swap slots are already active",
			  config->max_files);
		return -1;
	}
	if (page_size <= 0)
		page_size = 4096;
	want = ds_align_down(want, (uint64_t)page_size);
	if (want < config->min_file)
		want = config->min_file;
	if (want > config->max_file)
		want = config->max_file;

	file = ds_pool_find_spare(pool, want);
	if (file == NULL) {
		if (disk_free <= disk_reserve + want) {
			SET_ERROR("not enough free disk space for a %llu MiB swap file",
				  (unsigned long long)(want / DS_MIB));
			return -1;
		}
		if (ds_pool_create_file(pool, want, config, config->allocation,
					&file, error, error_size) != 0 ||
		    file == NULL) {
			SET_ERROR("could not create a swap file");
			return -1;
		}
		created = true;
	}
	if (file == NULL) {
		SET_ERROR("could not find the created swap file");
		return -1;
	}

	errno = 0;
	if (ds_pool_activate(pool, file, config, error, error_size) == 0) {
		if (activated != NULL)
			*activated = file;
		return 0;
	}
	saved_errno = errno;

	/*
	 * Some filesystems accept fallocate() but reject the resulting extents
	 * in swapon().  A zero-filled file is the portable fallback.  Only do
	 * this once per file, and only when the caller allows automatic mode.
	 */
	if (saved_errno == EINVAL && config->allocation == DS_ALLOC_AUTO) {
		char fallback_error[256] = "";
		char old_path[PATH_MAX];
		uint64_t size = file->size;

		ds_strlcpy(old_path, file->path, sizeof(old_path));
		ds_warn("swapon rejected %s (%s); retrying with a zero-filled file",
			old_path, error != NULL ? error : "invalid argument");
		if (ds_pool_delete(pool, file, NULL, 0) != 0) {
			SET_ERROR("cannot remove rejected swap file %s", old_path);
			return -1;
		}
		if (ds_pool_create_file(pool, size, config, DS_ALLOC_ZERO, &file,
					fallback_error,
					sizeof(fallback_error)) != 0 ||
		    file == NULL) {
			SET_ERROR("zero-filled fallback failed: %s",
				  fallback_error);
			return -1;
		}
		created = true;
		if (ds_pool_activate(pool, file, config, error, error_size) ==
		    0) {
			if (activated != NULL)
				*activated = file;
			return 0;
		}
		saved_errno = errno;
	}

	if (created && file != NULL) {
		char path[PATH_MAX];
		ds_strlcpy(path, file->path, sizeof(path));
		ds_pool_delete(pool, file, NULL, 0);
		ds_warn("removed unusable swap file %s", path);
	}
	errno = saved_errno;
	return -1;
}

uint64_t ds_pool_disk_reserve(const struct ds_config *config,
			      uint64_t disk_total)
{
	uint64_t percentage =
		(uint64_t)((long double)disk_total *
			   (long double)config->disk_reserve_percent / 100.0L);
	return DS_MAX(config->disk_reserve, percentage);
}

int ds_pool_trim(struct ds_pool *pool, const struct ds_config *config,
		 uint64_t disk_free, uint64_t disk_reserve, char *error,
		 size_t error_size)
{
	time_t now = time(NULL);
	bool progress = true;

	while (progress) {
		struct ds_pool_file *oldest = NULL;
		size_t index;

		progress = false;
		for (index = 0; index < pool->count; index++) {
			struct ds_pool_file *file = &pool->files[index];
			bool too_many;
			bool too_large;
			bool expired;
			bool disk_low;

			if (file->active)
				continue;
			too_many = !config->warm_pool ||
				   pool->spare_count > config->spare_files;
			too_large = pool->spare_bytes > config->spare_pool;
			expired = config->spare_ttl_ms > 0 &&
				  now > file->mtime &&
				  (uint64_t)(now - file->mtime) * 1000ULL >
					  config->spare_ttl_ms;
			disk_low = disk_free < disk_reserve;
			if (!too_many && !too_large && !expired && !disk_low)
				continue;
			if (oldest == NULL || file->mtime < oldest->mtime)
				oldest = file;
		}
		if (oldest == NULL)
			break;
		if (ds_pool_delete(pool, oldest, error, error_size) != 0)
			return -1;
		progress = true;
		if (disk_free < disk_reserve)
			break; /* one file per pass; the caller will re-stat */
	}
	return 0;
}

int ds_pool_ensure_spare(struct ds_pool *pool, const struct ds_config *config,
			 uint64_t disk_free, uint64_t disk_reserve,
			 char *error, size_t error_size)
{
	uint64_t size;

	if (!config->warm_pool || config->spare_files == 0 ||
	    config->spare_pool == 0)
		return 0;
	if (pool->spare_count >= config->spare_files ||
	    pool->spare_bytes >= config->spare_pool)
		return 0;

	size = config->spare_pool - pool->spare_bytes;
	if (size > config->max_file)
		size = config->max_file;
	if (size < config->min_file)
		return 0;
	if (disk_free <= disk_reserve + size)
		return 0;

	if (ds_pool_create_file(pool, size, config, config->allocation, NULL,
				error, error_size) != 0)
		return -1;
	ds_info("preallocated a %llu MiB spare swap file",
		(unsigned long long)(size / DS_MIB));
	return 1;
}