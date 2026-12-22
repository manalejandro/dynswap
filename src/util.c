/* SPDX-License-Identifier: MIT */
#include "util.h"

#include "common.h"
#include "log.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static int parse_multiplier(const char *suffix, uint64_t *multiplier)
{
	char normalized[8];
	size_t length = 0;

	while (*suffix != '\0' && isspace((unsigned char)*suffix))
		suffix++;
	while (*suffix != '\0' && !isspace((unsigned char)*suffix)) {
		if (length + 1 >= sizeof(normalized))
			return -1;
		normalized[length++] = (char)tolower((unsigned char)*suffix);
		suffix++;
	}
	normalized[length] = '\0';

	if (length == 0 || strcmp(normalized, "b") == 0) {
		*multiplier = 1;
		return 0;
	}
	if (strcmp(normalized, "k") == 0 || strcmp(normalized, "kb") == 0 ||
	    strcmp(normalized, "kib") == 0) {
		*multiplier = 1024ULL;
		return 0;
	}
	if (strcmp(normalized, "m") == 0 || strcmp(normalized, "mb") == 0 ||
	    strcmp(normalized, "mib") == 0) {
		*multiplier = 1024ULL * 1024ULL;
		return 0;
	}
	if (strcmp(normalized, "g") == 0 || strcmp(normalized, "gb") == 0 ||
	    strcmp(normalized, "gib") == 0) {
		*multiplier = 1024ULL * 1024ULL * 1024ULL;
		return 0;
	}
	if (strcmp(normalized, "t") == 0 || strcmp(normalized, "tb") == 0 ||
	    strcmp(normalized, "tib") == 0) {
		*multiplier = 1024ULL * 1024ULL * 1024ULL * 1024ULL;
		return 0;
	}
	return -1;
}

int ds_parse_size(const char *text, uint64_t *value)
{
	char *end = NULL;
	uint64_t multiplier = 1;
	long double number;
	const char *cursor;

	if (text == NULL || value == NULL)
		return -1;
	cursor = text;
	while (isspace((unsigned char)*cursor))
		cursor++;
	if (*cursor == '\0' || *cursor == '-')
		return -1;

	errno = 0;
	number = strtold(cursor, &end);
	if (errno != 0 || end == cursor || !isfinite((double)number) ||
	    number < 0)
		return -1;
	if (parse_multiplier(end, &multiplier) != 0)
		return -1;
	if (number > (long double)UINT64_MAX / (long double)multiplier)
		return -1;

	*value = (uint64_t)llroundl(number * (long double)multiplier);
	return 0;
}

int ds_parse_duration_ms(const char *text, uint64_t *value)
{
	char *end = NULL;
	long double number;
	long double multiplier = 1000.0L; /* bare numbers are seconds */
	const char *cursor;

	if (text == NULL || value == NULL)
		return -1;
	cursor = text;
	while (isspace((unsigned char)*cursor))
		cursor++;
	if (*cursor == '\0' || *cursor == '-')
		return -1;

	errno = 0;
	number = strtold(cursor, &end);
	if (errno != 0 || end == cursor || !isfinite((double)number) ||
	    number < 0)
		return -1;
	while (isspace((unsigned char)*end))
		end++;
	if (*end != '\0') {
		if (strcasecmp(end, "ms") == 0)
			multiplier = 1.0L;
		else if (strcasecmp(end, "s") == 0 ||
			 strcasecmp(end, "sec") == 0 ||
			 strcasecmp(end, "secs") == 0)
			multiplier = 1000.0L;
		else if (strcasecmp(end, "m") == 0 ||
			 strcasecmp(end, "min") == 0 ||
			 strcasecmp(end, "mins") == 0)
			multiplier = 60.0L * 1000.0L;
		else if (strcasecmp(end, "h") == 0 ||
			 strcasecmp(end, "hour") == 0 ||
			 strcasecmp(end, "hours") == 0)
			multiplier = 60.0L * 60.0L * 1000.0L;
		else if (strcasecmp(end, "d") == 0 ||
			 strcasecmp(end, "day") == 0 ||
			 strcasecmp(end, "days") == 0)
			multiplier = 24.0L * 60.0L * 60.0L * 1000.0L;
		else
			return -1;
	}
	if (number > (long double)UINT64_MAX / multiplier)
		return -1;
	*value = (uint64_t)llroundl(number * multiplier);
	return 0;
}

int ds_parse_bool(const char *text, bool *value)
{
	if (text == NULL || value == NULL)
		return -1;
	if (strcasecmp(text, "1") == 0 || strcasecmp(text, "yes") == 0 ||
	    strcasecmp(text, "true") == 0 || strcasecmp(text, "on") == 0) {
		*value = true;
		return 0;
	}
	if (strcasecmp(text, "0") == 0 || strcasecmp(text, "no") == 0 ||
	    strcasecmp(text, "false") == 0 || strcasecmp(text, "off") == 0) {
		*value = false;
		return 0;
	}
	return -1;
}

int ds_parse_u64(const char *text, uint64_t *value)
{
	char *end = NULL;
	unsigned long long parsed;

	if (text == NULL || value == NULL || *text == '\0' || *text == '-')
		return -1;
	errno = 0;
	parsed = strtoull(text, &end, 10);
	if (errno != 0 || end == text)
		return -1;
	while (isspace((unsigned char)*end))
		end++;
	if (*end != '\0')
		return -1;
	*value = (uint64_t)parsed;
	return 0;
}

void ds_format_size(uint64_t bytes, char *buffer, size_t size)
{
	static const char *units[] = { "B", "KiB", "MiB", "GiB", "TiB", "PiB" };
	double value = (double)bytes;
	size_t unit = 0;

	while (value >= 1024.0 && unit + 1 < DS_ARRAY_SIZE(units)) {
		value /= 1024.0;
		unit++;
	}
	if (unit == 0)
		snprintf(buffer, size, "%llu B", (unsigned long long)bytes);
	else
		snprintf(buffer, size, "%.1f %s", value, units[unit]);
}

void ds_format_duration(uint64_t milliseconds, char *buffer, size_t size)
{
	if (milliseconds < 1000)
		snprintf(buffer, size, "%llu ms",
			 (unsigned long long)milliseconds);
	else if (milliseconds < 60 * 1000)
		snprintf(buffer, size, "%.1f s", (double)milliseconds / 1000.0);
	else if (milliseconds < 60 * 60 * 1000)
		snprintf(buffer, size, "%.1f min",
			 (double)milliseconds / 60000.0);
	else
		snprintf(buffer, size, "%.1f h",
			 (double)milliseconds / 3600000.0);
}

uint64_t ds_now_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0;
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

uint64_t ds_realtime_sec(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
		return 0;
	return (uint64_t)ts.tv_sec;
}

int ds_strlcpy(char *destination, const char *source, size_t size)
{
	size_t length;

	if (destination == NULL || source == NULL || size == 0)
		return -1;
	length = strlen(source);
	if (length >= size) {
		memcpy(destination, source, size - 1);
		destination[size - 1] = '\0';
		return -1;
	}
	memcpy(destination, source, length + 1);
	return (int)length;
}

int ds_strlcat(char *destination, const char *source, size_t size)
{
	size_t dest_length;
	size_t source_length;

	if (destination == NULL || source == NULL || size == 0)
		return -1;
	dest_length = strlen(destination);
	if (dest_length >= size)
		return -1;
	source_length = strlen(source);
	if (dest_length + source_length >= size) {
		memcpy(destination + dest_length, source, size - dest_length - 1);
		destination[size - 1] = '\0';
		return -1;
	}
	memcpy(destination + dest_length, source, source_length + 1);
	return (int)(dest_length + source_length);
}

char *ds_trim(char *text)
{
	char *end;

	if (text == NULL)
		return NULL;
	while (isspace((unsigned char)*text))
		text++;
	end = text + strlen(text);
	while (end > text && isspace((unsigned char)end[-1]))
		end--;
	*end = '\0';
	return text;
}

int ds_path_join(char *destination, size_t size, const char *directory,
		 const char *name)
{
	int written;

	if (destination == NULL || size == 0 || directory == NULL ||
	    name == NULL)
		return -1;
	written = snprintf(destination, size, "%s/%s", directory, name);
	if (written < 0 || (size_t)written >= size)
		return -1;
	return 0;
}

bool ds_path_is_absolute_safe(const char *path)
{
	const unsigned char *cursor;

	if (path == NULL || path[0] != '/')
		return false;
	for (cursor = (const unsigned char *)path; *cursor != '\0'; cursor++) {
		if (*cursor < 0x20 || *cursor == 0x7f || isspace(*cursor))
			return false;
	}
	return true;
}

bool ds_filename_is_safe(const char *name)
{
	const unsigned char *cursor;

	if (name == NULL || *name == '\0' || strcmp(name, ".") == 0 ||
	    strcmp(name, "..") == 0)
		return false;
	if (strlen(name) >= 255)
		return false;
	for (cursor = (const unsigned char *)name; *cursor != '\0'; cursor++) {
		if (!(isalnum(*cursor) || *cursor == '-' || *cursor == '_' ||
		      *cursor == '.'))
			return false;
	}
	return true;
}

int ds_read_file(const char *path, char *buffer, size_t capacity,
		 size_t *length)
{
	int fd;
	ssize_t result;
	size_t used = 0;

	if (path == NULL || buffer == NULL || capacity == 0)
		return -1;
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return -1;
	for (;;) {
		if (used + 1 >= capacity) {
			close(fd);
			errno = ENOSPC;
			return -1;
		}
		result = read(fd, buffer + used, capacity - used - 1);
		if (result < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return -1;
		}
		if (result == 0)
			break;
		used += (size_t)result;
	}
	buffer[used] = '\0';
	if (length != NULL)
		*length = used;
	close(fd);
	return 0;
}

int ds_write_all(int fd, const void *data, size_t length)
{
	const unsigned char *cursor = data;
	size_t remaining = length;

	while (remaining > 0) {
		ssize_t written = write(fd, cursor, remaining);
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
		remaining -= (size_t)written;
	}
	return 0;
}

int ds_fsync_directory(const char *path)
{
	int fd;
	int result;

	fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	result = fsync(fd);
	close(fd);
	return result;
}

int ds_write_file_atomic(const char *path, const void *data, size_t length,
			 mode_t mode)
{
	char temporary[PATH_MAX];
	char directory[PATH_MAX];
	const char *slash;
	int fd = -1;
	int result = -1;
	size_t directory_length;

	if (path == NULL || strlen(path) + 32 >= sizeof(temporary)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	slash = strrchr(path, '/');
	if (slash == NULL) {
		strcpy(directory, ".");
	} else {
		directory_length = (size_t)(slash - path);
		if (directory_length == 0)
			directory_length = 1;
		if (directory_length >= sizeof(directory)) {
			errno = ENAMETOOLONG;
			return -1;
		}
		memcpy(directory, path, directory_length);
		directory[directory_length] = '\0';
	}
	snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", path,
		 (long)getpid());

	unlink(temporary);
	fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
	if (fd < 0)
		return -1;
	if (ds_write_all(fd, data, length) != 0)
		goto out;
	if (fchmod(fd, mode) != 0)
		goto out;
	if (fsync(fd) != 0)
		goto out;
	if (close(fd) != 0) {
		fd = -1;
		goto out;
	}
	fd = -1;
	if (rename(temporary, path) != 0)
		goto out;
	if (ds_fsync_directory(directory) != 0 && errno != EINVAL)
		goto out;
	result = 0;

out:
	if (fd >= 0)
		close(fd);
	if (result != 0)
		unlink(temporary);
	return result;
}

int ds_mkdir_p(const char *path, mode_t mode)
{
	char copy[PATH_MAX];
	char *cursor;
	struct stat st;

	if (path == NULL || strlen(path) >= sizeof(copy)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	strcpy(copy, path);
	for (cursor = copy + 1; *cursor != '\0'; cursor++) {
		if (*cursor != '/')
			continue;
		*cursor = '\0';
		if (mkdir(copy, mode) != 0 && errno != EEXIST)
			return -1;
		*cursor = '/';
	}
	if (mkdir(copy, mode) != 0 && errno != EEXIST)
		return -1;
	if (stat(copy, &st) != 0)
		return -1;
	if (!S_ISDIR(st.st_mode)) {
		errno = ENOTDIR;
		return -1;
	}
	return 0;
}

int ds_prepare_directory(const char *path, mode_t mode, bool require_root)
{
	struct stat st;

	if (!ds_path_is_absolute_safe(path)) {
		errno = EINVAL;
		return -1;
	}
	if (ds_mkdir_p(path, mode) != 0)
		return -1;
	if (lstat(path, &st) != 0)
		return -1;
	if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
		errno = ENOTDIR;
		return -1;
	}
	if (require_root && st.st_uid != 0) {
		errno = EPERM;
		return -1;
	}
	if ((st.st_mode & 07777) != mode) {
		if (chmod(path, mode) != 0)
			return -1;
	}
	if (ds_fsync_directory(path) != 0 && errno != EINVAL &&
	    errno != EROFS)
		ds_debug_errno(errno, "cannot fsync directory %s", path);
	return 0;
}

int ds_random_bytes(void *buffer, size_t length)
{
	unsigned char *cursor = buffer;
	size_t remaining = length;

	while (remaining > 0) {
		ssize_t result = getrandom(cursor, remaining, GRND_NONBLOCK);
		if (result < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		cursor += (size_t)result;
		remaining -= (size_t)result;
	}
	if (remaining == 0)
		return 0;

	{
		int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			return -1;
		while (remaining > 0) {
			ssize_t result = read(fd, cursor, remaining);
			if (result < 0) {
				if (errno == EINTR)
					continue;
				close(fd);
				return -1;
			}
			if (result == 0) {
				close(fd);
				errno = EIO;
				return -1;
			}
			cursor += (size_t)result;
			remaining -= (size_t)result;
		}
		close(fd);
	}
	return 0;
}

int ds_uuid_v4(unsigned char uuid[16])
{
	if (ds_random_bytes(uuid, 16) != 0)
		return -1;
	uuid[6] = (unsigned char)((uuid[6] & 0x0f) | 0x40);
	uuid[8] = (unsigned char)((uuid[8] & 0x3f) | 0x80);
	return 0;
}

int ds_pid_alive(pid_t pid)
{
	if (pid <= 0)
		return 0;
	if (kill(pid, 0) == 0)
		return 1;
	return errno == EPERM ? 1 : 0;
}

int ds_read_pid_file(const char *path, pid_t *pid)
{
	char buffer[64];
	uint64_t value;

	if (ds_read_file(path, buffer, sizeof(buffer), NULL) != 0)
		return -1;
	if (ds_parse_u64(ds_trim(buffer), &value) != 0 || value == 0 ||
	    value > (uint64_t)INT_MAX) {
		errno = EINVAL;
		return -1;
	}
	*pid = (pid_t)value;
	return 0;
}

int ds_write_pid_file(const char *path, pid_t pid)
{
	char buffer[64];
	int length = snprintf(buffer, sizeof(buffer), "%ld\n", (long)pid);

	if (length < 0 || (size_t)length >= sizeof(buffer)) {
		errno = EOVERFLOW;
		return -1;
	}
	return ds_write_file_atomic(path, buffer, (size_t)length, 0644);
}