/* SPDX-License-Identifier: MIT */
#include "swapfile.h"

#include "common.h"
#include "log.h"
#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/magic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/swap.h>
#include <unistd.h>

#ifndef SWAP_FLAG_PREFER
#define SWAP_FLAG_PREFER 0x8000
#endif
#ifndef SWAP_FLAG_PRIO_MASK
#define SWAP_FLAG_PRIO_MASK 0x7fff
#endif
#ifndef SWAP_FLAG_DISCARD
#define SWAP_FLAG_DISCARD 0x10000
#endif
#ifndef SWAP_FLAG_DISCARD_ONCE
#define SWAP_FLAG_DISCARD_ONCE 0x20000
#endif
#ifndef SWAP_FLAG_DISCARD_PAGES
#define SWAP_FLAG_DISCARD_PAGES 0x40000
#endif

#ifndef OVERLAYFS_SUPER_MAGIC
#define OVERLAYFS_SUPER_MAGIC 0x794c7630
#endif
#ifndef RAMFS_MAGIC
#define RAMFS_MAGIC 0x858458f6
#endif
#ifndef CIFS_MAGIC_NUMBER
#define CIFS_MAGIC_NUMBER 0xff534d42
#endif
#ifndef SMB_SUPER_MAGIC
#define SMB_SUPER_MAGIC 0x517b
#endif
#ifndef FUSE_SUPER_MAGIC
#define FUSE_SUPER_MAGIC 0x65735546
#endif
#ifndef ZFS_SUPER_MAGIC
#define ZFS_SUPER_MAGIC 0x2fc12fc1
#endif

#define SET_ERROR(...)                                                          \
	do {                                                                     \
		if (error != NULL && error_size > 0)                              \
			snprintf(error, error_size, __VA_ARGS__);                  \
	} while (0)

struct ds_swap_header_v1 {
	unsigned char bootbits[1024];
	uint32_t version;
	uint32_t last_page;
	uint32_t nr_badpages;
	unsigned char uuid[16];
	char volume_name[16];
	uint32_t padding[117];
	uint32_t badpages[1];
} __attribute__((packed));

int ds_swapfile_build_header(unsigned char *page, size_t page_size,
			     uint64_t size, const unsigned char uuid[16])
{
	struct ds_swap_header_v1 *header;
	uint64_t pages;

	if (page == NULL || page_size < 2048 || size == 0)
		return -1;
	if (size % page_size != 0)
		return -1;
	pages = size / page_size;
	if (pages < DS_SWAP_HEADER_MIN_PAGES || pages - 1 > UINT32_MAX)
		return -1;

	memset(page, 0, page_size);
	header = (struct ds_swap_header_v1 *)page;
	header->version = 1;
	header->last_page = (uint32_t)(pages - 1);
	header->nr_badpages = 0;
	if (uuid != NULL)
		memcpy(header->uuid, uuid, 16);
	memcpy(header->volume_name, DS_SWAP_HEADER_LABEL,
	       DS_MIN(strlen(DS_SWAP_HEADER_LABEL), sizeof(header->volume_name)));
	memcpy(page + page_size - 10, "SWAPSPACE2", 10);
	return 0;
}

static int parse_decimal(const char **cursor, uint64_t *value)
{
	const char *start = *cursor;
	uint64_t result = 0;
	bool digit = false;

	while (**cursor >= '0' && **cursor <= '9') {
		unsigned int current = (unsigned int)(**cursor - '0');
		if (result > (UINT64_MAX - current) / 10)
			return -1;
		result = result * 10 + current;
		digit = true;
		(*cursor)++;
	}
	if (!digit || *cursor == start)
		return -1;
	*value = result;
	return 0;
}

int ds_swapfile_parse_name(const char *name, unsigned *serial, uint64_t *size)
{
	const char *cursor;
	uint64_t parsed_serial;
	uint64_t parsed_size;
	size_t prefix_length = strlen(DS_FILE_PREFIX);
	size_t suffix_length = strlen(DS_FILE_SUFFIX);

	if (name == NULL || strncmp(name, DS_FILE_PREFIX, prefix_length) != 0)
		return -1;
	cursor = name + prefix_length;
	if (parse_decimal(&cursor, &parsed_serial) != 0 ||
	    parsed_serial > 999999)
		return -1;
	if (*cursor != '-')
		return -1;
	cursor++;
	if (parse_decimal(&cursor, &parsed_size) != 0 || parsed_size == 0)
		return -1;
	if (strcmp(cursor, DS_FILE_SUFFIX) != 0)
		return -1;
	if (strlen(name) < prefix_length + suffix_length + 3)
		return -1;
	if (serial != NULL)
		*serial = (unsigned)parsed_serial;
	if (size != NULL)
		*size = parsed_size;
	return 0;
}

int ds_swapfile_make_name(char *buffer, size_t size, unsigned serial,
			  uint64_t bytes)
{
	int written = snprintf(buffer, size, "%s%04u-%llu%s", DS_FILE_PREFIX,
			       serial, (unsigned long long)bytes,
			       DS_FILE_SUFFIX);

	if (written < 0 || (size_t)written >= size)
		return -1;
	return 0;
}

int ds_swapfile_detect_fs(const char *directory, long *magic, char *name,
			  size_t name_size, char *error, size_t error_size)
{
	struct statfs fs;

	if (statfs(directory, &fs) != 0) {
		SET_ERROR("cannot stat %s: %s", directory, strerror(errno));
		return -1;
	}
	if (magic != NULL)
		*magic = (long)fs.f_type;

	switch ((long)fs.f_type) {
	case EXT4_SUPER_MAGIC:
		ds_strlcpy(name, "ext2/3/4", name_size);
		break;
	case XFS_SUPER_MAGIC:
		ds_strlcpy(name, "xfs", name_size);
		break;
	case BTRFS_SUPER_MAGIC:
		ds_strlcpy(name, "btrfs", name_size);
		break;
	case F2FS_SUPER_MAGIC:
		ds_strlcpy(name, "f2fs", name_size);
		break;
	case TMPFS_MAGIC:
		ds_strlcpy(name, "tmpfs", name_size);
		SET_ERROR("%s is on tmpfs; swap files need a real block device",
			  directory);
		return -1;
	case RAMFS_MAGIC:
		ds_strlcpy(name, "ramfs", name_size);
		SET_ERROR("%s is on ramfs; swap files need a real block device",
			  directory);
		return -1;
	case NFS_SUPER_MAGIC:
		ds_strlcpy(name, "nfs", name_size);
		SET_ERROR("%s is on NFS; swap over NFS is not supported",
			  directory);
		return -1;
	case CIFS_MAGIC_NUMBER:
	case SMB_SUPER_MAGIC:
		ds_strlcpy(name, "cifs/smb", name_size);
		SET_ERROR("%s is on a network filesystem; swap files are not supported",
			  directory);
		return -1;
	case FUSE_SUPER_MAGIC:
		ds_strlcpy(name, "fuse", name_size);
		SET_ERROR("%s is on FUSE; swap files are not supported",
			  directory);
		return -1;
	case ZFS_SUPER_MAGIC:
		ds_strlcpy(name, "zfs", name_size);
		SET_ERROR("%s is on ZFS; swap files are not supported",
			  directory);
		return -1;
	case OVERLAYFS_SUPER_MAGIC:
		ds_strlcpy(name, "overlayfs", name_size);
		SET_ERROR("%s is on overlayfs; use a directory on the underlying filesystem",
			  directory);
		return -1;
	default:
		snprintf(name, name_size, "unknown (0x%lx)", (unsigned long)fs.f_type);
		break;
	}
	return 0;
}

int ds_swapfile_set_nocow(int fd, const char *path, char *error,
			  size_t error_size)
{
	long flags = 0;

	if (ioctl(fd, FS_IOC_GETFLAGS, &flags) != 0) {
		SET_ERROR("cannot read filesystem flags on %s: %s", path,
			  strerror(errno));
		return -1;
	}
	flags &= ~FS_COMPR_FL;
	flags |= FS_NOCOW_FL;
	if (ioctl(fd, FS_IOC_SETFLAGS, &flags) != 0) {
		SET_ERROR("cannot set NOCOW on %s: %s", path, strerror(errno));
		return -1;
	}
	return 0;
}

int ds_swapfile_set_directory_nocow(int dirfd, const char *path, char *error,
				    size_t error_size)
{
	long flags = 0;

	if (ioctl(dirfd, FS_IOC_GETFLAGS, &flags) != 0) {
		SET_ERROR("cannot read filesystem flags on %s: %s", path,
			  strerror(errno));
		return -1;
	}
	if ((flags & FS_NOCOW_FL) != 0)
		return 0;
	flags &= ~FS_COMPR_FL;
	flags |= FS_NOCOW_FL;
	if (ioctl(dirfd, FS_IOC_SETFLAGS, &flags) != 0) {
		SET_ERROR("cannot set NOCOW on %s: %s", path, strerror(errno));
		return -1;
	}
	return 0;
}

static int pwrite_all(int fd, const void *data, size_t length, off_t offset)
{
	const unsigned char *cursor = data;
	size_t remaining = length;

	while (remaining > 0) {
		ssize_t written = pwrite(fd, cursor, remaining, offset);
		if (written < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (written == 0) {
			errno = EIO;
			return -1;
		}
		cursor += (size_t)written;
		offset += written;
		remaining -= (size_t)written;
	}
	return 0;
}

static int write_zeroes(int fd, uint64_t size)
{
	unsigned char *buffer;
	uint64_t offset = 0;
	int result = -1;

	buffer = calloc(1, (size_t)DS_MIB);
	if (buffer == NULL)
		return -1;
	while (offset < size) {
		size_t chunk = (size_t)DS_MIN((uint64_t)DS_MIB, size - offset);
		ssize_t written = pwrite(fd, buffer, chunk, (off_t)offset);
		if (written < 0) {
			if (errno == EINTR)
				continue;
			goto out;
		}
		if (written == 0) {
			errno = EIO;
			goto out;
		}
		offset += (uint64_t)written;
	}
	result = 0;
out:
	free(buffer);
	return result;
}

static int allocate_file(int fd, const char *path, uint64_t size,
			 const struct ds_config *config, char *error,
			 size_t error_size)
{
	bool fallocate_failed = false;

	if (config->allocation != DS_ALLOC_ZERO) {
		if (fallocate(fd, 0, 0, (off_t)size) == 0)
			return 0;
		if (errno == ENOSPC || errno == EDQUOT) {
			SET_ERROR("cannot allocate %llu MiB for %s: %s",
				  (unsigned long long)(size / DS_MIB), path,
				  strerror(errno));
			return -1;
		}
		fallocate_failed = true;
		if (config->allocation == DS_ALLOC_FALLOCATE) {
			SET_ERROR("fallocate failed for %s: %s", path,
				  strerror(errno));
			return -1;
		}
	}
	if (ftruncate(fd, (off_t)size) != 0) {
		SET_ERROR("cannot set size of %s: %s", path, strerror(errno));
		return -1;
	}
	if (fallocate_failed || config->allocation == DS_ALLOC_ZERO) {
		if (write_zeroes(fd, size) != 0) {
			SET_ERROR("cannot zero-fill %s: %s", path, strerror(errno));
			return -1;
		}
	}
	return 0;
}

int ds_swapfile_create(int dirfd, const char *directory, const char *name,
		       uint64_t size, const struct ds_config *config,
		       bool btrfs, char *error, size_t error_size)
{
	char path[PATH_MAX];
	unsigned char *page = NULL;
	unsigned char uuid[16];
	long page_size = sysconf(_SC_PAGESIZE);
	int fd = -1;
	int result = -1;

	if (dirfd < 0 || !ds_filename_is_safe(name) ||
	    ds_path_join(path, sizeof(path), directory, name) != 0) {
		SET_ERROR("invalid swap file name or directory");
		return -1;
	}
	if (page_size <= 0)
		page_size = 4096;
	if (size < (uint64_t)DS_SWAP_HEADER_MIN_PAGES * (uint64_t)page_size) {
		SET_ERROR("%s is too small to be a swap file", name);
		return -1;
	}

	fd = openat(dirfd, name,
		    O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0) {
		SET_ERROR("cannot create %s: %s", path, strerror(errno));
		return -1;
	}
	if (fchmod(fd, 0600) != 0) {
		SET_ERROR("cannot set mode on %s: %s", path, strerror(errno));
		goto out;
	}
	if (geteuid() == 0 && fchown(fd, 0, 0) != 0) {
		SET_ERROR("cannot set ownership on %s: %s", path,
			  strerror(errno));
		goto out;
	}
	if (btrfs && ds_swapfile_set_nocow(fd, path, error, error_size) != 0)
		goto out;
	if (allocate_file(fd, path, size, config, error, error_size) != 0)
		goto out;
	if (ftruncate(fd, (off_t)size) != 0) {
		SET_ERROR("cannot set final size of %s: %s", path,
			  strerror(errno));
		goto out;
	}

	page = calloc(1, (size_t)page_size);
	if (page == NULL) {
		SET_ERROR("out of memory while creating %s", path);
		goto out;
	}
	if (ds_uuid_v4(uuid) != 0)
		memset(uuid, 0, sizeof(uuid));
	if (ds_swapfile_build_header(page, (size_t)page_size, size, uuid) != 0) {
		SET_ERROR("cannot build a swap header for %s", path);
		goto out;
	}
	if (pwrite_all(fd, page, (size_t)page_size, 0) != 0) {
		SET_ERROR("cannot write the swap header to %s: %s", path,
			  strerror(errno));
		goto out;
	}
	if (fsync(fd) != 0) {
		SET_ERROR("cannot sync %s: %s", path, strerror(errno));
		goto out;
	}
	result = 0;

out:
	free(page);
	if (fd >= 0)
		close(fd);
	if (result != 0)
		unlinkat(dirfd, name, 0);
	return result;
}

int ds_swapfile_swapon(const char *path, const struct ds_config *config,
		       char *error, size_t error_size)
{
	int flags = 0;

	if (config->priority >= 0)
		flags |= SWAP_FLAG_PREFER |
			 (config->priority & SWAP_FLAG_PRIO_MASK);
	switch (config->discard) {
	case DS_DISCARD_NONE:
		break;
	case DS_DISCARD_ONCE:
		flags |= SWAP_FLAG_DISCARD | SWAP_FLAG_DISCARD_ONCE;
		break;
	case DS_DISCARD_PAGES:
		flags |= SWAP_FLAG_DISCARD | SWAP_FLAG_DISCARD_PAGES;
		break;
	}

	if (swapon(path, flags) != 0) {
		SET_ERROR("swapon %s failed: %s", path, strerror(errno));
		return -1;
	}
	return 0;
}

int ds_swapfile_swapoff(const char *path, char *error, size_t error_size)
{
	if (swapoff(path) != 0) {
		SET_ERROR("swapoff %s failed: %s", path, strerror(errno));
		return -1;
	}
	return 0;
}