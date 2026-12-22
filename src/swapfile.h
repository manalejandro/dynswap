/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_SWAPFILE_H
#define DYNSWAP_SWAPFILE_H

#include "config.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DS_SWAP_HEADER_MIN_PAGES 10
#define DS_SWAP_HEADER_LABEL "dynswap"

int ds_swapfile_build_header(unsigned char *page, size_t page_size,
			     uint64_t size, const unsigned char uuid[16]);
int ds_swapfile_parse_name(const char *name, unsigned *serial, uint64_t *size);
int ds_swapfile_make_name(char *buffer, size_t size, unsigned serial,
			  uint64_t bytes);

int ds_swapfile_detect_fs(const char *directory, long *magic, char *name,
			  size_t name_size, char *error, size_t error_size);
int ds_swapfile_set_nocow(int fd, const char *path, char *error,
			  size_t error_size);
int ds_swapfile_set_directory_nocow(int dirfd, const char *path, char *error,
				    size_t error_size);

int ds_swapfile_create(int dirfd, const char *directory, const char *name,
		       uint64_t size, const struct ds_config *config,
		       bool btrfs, char *error, size_t error_size);
int ds_swapfile_swapon(const char *path, const struct ds_config *config,
		       char *error, size_t error_size);
int ds_swapfile_swapoff(const char *path, char *error, size_t error_size);

#endif /* DYNSWAP_SWAPFILE_H */