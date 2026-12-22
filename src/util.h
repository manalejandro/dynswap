/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_UTIL_H
#define DYNSWAP_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

int ds_parse_size(const char *text, uint64_t *value);
int ds_parse_duration_ms(const char *text, uint64_t *value);
int ds_parse_bool(const char *text, bool *value);
int ds_parse_u64(const char *text, uint64_t *value);

void ds_format_size(uint64_t bytes, char *buffer, size_t size);
void ds_format_duration(uint64_t milliseconds, char *buffer, size_t size);

uint64_t ds_now_ms(void);
uint64_t ds_realtime_sec(void);

int ds_strlcpy(char *destination, const char *source, size_t size);
int ds_strlcat(char *destination, const char *source, size_t size);
char *ds_trim(char *text);

int ds_path_join(char *destination, size_t size, const char *directory,
		 const char *name);
bool ds_path_is_absolute_safe(const char *path);
bool ds_filename_is_safe(const char *name);

int ds_read_file(const char *path, char *buffer, size_t capacity,
		 size_t *length);
int ds_write_all(int fd, const void *data, size_t length);
int ds_write_file_atomic(const char *path, const void *data, size_t length,
			 mode_t mode);
int ds_fsync_directory(const char *path);

int ds_mkdir_p(const char *path, mode_t mode);
int ds_prepare_directory(const char *path, mode_t mode, bool require_root);

int ds_random_bytes(void *buffer, size_t length);
int ds_uuid_v4(unsigned char uuid[16]);

int ds_pid_alive(pid_t pid);
int ds_read_pid_file(const char *path, pid_t *pid);
int ds_write_pid_file(const char *path, pid_t pid);

#endif /* DYNSWAP_UTIL_H */