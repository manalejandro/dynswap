/* SPDX-License-Identifier: MIT */
#include "proc.h"

#include "log.h"
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SET_ERROR(...)                                                          \
	do {                                                                     \
		if (error != NULL && error_size > 0)                              \
			snprintf(error, error_size, __VA_ARGS__);                  \
	} while (0)

void ds_swap_list_init(struct ds_swap_list *list)
{
	memset(list, 0, sizeof(*list));
}

void ds_swap_list_free(struct ds_swap_list *list)
{
	free(list->items);
	memset(list, 0, sizeof(*list));
}

static uint64_t meminfo_value(const char *value)
{
	char *end = NULL;
	unsigned long long number;

	errno = 0;
	number = strtoull(value, &end, 10);
	if (errno != 0 || end == value)
		return 0;
	while (isspace((unsigned char)*end))
		end++;
	if (strncmp(end, "kB", 2) == 0)
		return (uint64_t)number * 1024ULL;
	return (uint64_t)number;
}

int ds_parse_meminfo(const char *text, struct ds_meminfo *meminfo)
{
	char *copy;
	char *line;
	char *save = NULL;
	bool have_available = false;

	memset(meminfo, 0, sizeof(*meminfo));
	copy = strdup(text);
	if (copy == NULL)
		return -1;

	for (line = strtok_r(copy, "\n", &save); line != NULL;
	     line = strtok_r(NULL, "\n", &save)) {
		char *colon = strchr(line, ':');
		char *value;
		if (colon == NULL)
			continue;
		*colon = '\0';
		value = ds_trim(colon + 1);
		if (ds_streq(line, "MemTotal"))
			meminfo->total = meminfo_value(value);
		else if (ds_streq(line, "MemFree"))
			meminfo->free = meminfo_value(value);
		else if (ds_streq(line, "MemAvailable")) {
			meminfo->available = meminfo_value(value);
			have_available = true;
		} else if (ds_streq(line, "Buffers"))
			meminfo->buffers = meminfo_value(value);
		else if (ds_streq(line, "Cached"))
			meminfo->cached = meminfo_value(value);
		else if (ds_streq(line, "SwapCached"))
			meminfo->swap_cached = meminfo_value(value);
		else if (ds_streq(line, "Active"))
			meminfo->active = meminfo_value(value);
		else if (ds_streq(line, "Inactive"))
			meminfo->inactive = meminfo_value(value);
		else if (ds_streq(line, "Dirty"))
			meminfo->dirty = meminfo_value(value);
		else if (ds_streq(line, "Writeback"))
			meminfo->writeback = meminfo_value(value);
		else if (ds_streq(line, "AnonPages"))
			meminfo->anon_pages = meminfo_value(value);
		else if (ds_streq(line, "Mapped"))
			meminfo->mapped = meminfo_value(value);
		else if (ds_streq(line, "Shmem"))
			meminfo->shmem = meminfo_value(value);
		else if (ds_streq(line, "Slab"))
			meminfo->slab = meminfo_value(value);
		else if (ds_streq(line, "SReclaimable"))
			meminfo->sreclaimable = meminfo_value(value);
		else if (ds_streq(line, "SUnreclaim"))
			meminfo->sunreclaim = meminfo_value(value);
		else if (ds_streq(line, "SwapTotal"))
			meminfo->swap_total = meminfo_value(value);
		else if (ds_streq(line, "SwapFree"))
			meminfo->swap_free = meminfo_value(value);
		else if (ds_streq(line, "Zswap"))
			meminfo->zswap = meminfo_value(value);
		else if (ds_streq(line, "Zswapped"))
			meminfo->zswapped = meminfo_value(value);
	}
	free(copy);

	if (!have_available)
		meminfo->available = meminfo->free + meminfo->buffers +
				     meminfo->cached;
	if (meminfo->available > meminfo->total)
		meminfo->available = meminfo->total;
	if (meminfo->swap_free > meminfo->swap_total)
		meminfo->swap_free = meminfo->swap_total;
	return meminfo->total > 0 ? 0 : -1;
}

static int parse_pressure_line(char *line, bool full, struct ds_pressure *pressure)
{
	char *save = NULL;
	char *token = strtok_r(line, " \t", &save);

	while (token != NULL) {
		char *equals = strchr(token, '=');
		if (equals != NULL) {
			char *value;
			*equals = '\0';
			value = equals + 1;
			if (ds_streq(token, "avg10")) {
				double parsed = strtod(value, NULL);
				if (full)
					pressure->full10 = parsed;
				else
					pressure->some10 = parsed;
			} else if (ds_streq(token, "avg60")) {
				double parsed = strtod(value, NULL);
				if (full)
					pressure->full60 = parsed;
				else
					pressure->some60 = parsed;
			} else if (ds_streq(token, "avg300")) {
				double parsed = strtod(value, NULL);
				if (full)
					pressure->full300 = parsed;
				else
					pressure->some300 = parsed;
			} else if (ds_streq(token, "total")) {
				uint64_t parsed = strtoull(value, NULL, 10);
				if (full)
					pressure->full_total_us = parsed;
				else
					pressure->some_total_us = parsed;
			}
		}
		token = strtok_r(NULL, " \t", &save);
	}
	return 0;
}

int ds_parse_pressure(const char *text, struct ds_pressure *pressure)
{
	char *copy;
	char *line;
	char *save = NULL;

	memset(pressure, 0, sizeof(*pressure));
	copy = strdup(text);
	if (copy == NULL)
		return -1;
	for (line = strtok_r(copy, "\n", &save); line != NULL;
	     line = strtok_r(NULL, "\n", &save)) {
		char *trimmed = ds_trim(line);
		if (strncmp(trimmed, "some ", 5) == 0) {
			parse_pressure_line(trimmed + 5, false, pressure);
			pressure->available = true;
		} else if (strncmp(trimmed, "full ", 5) == 0) {
			parse_pressure_line(trimmed + 5, true, pressure);
			pressure->available = true;
		}
	}
	free(copy);
	return pressure->available ? 0 : -1;
}

int ds_parse_vmstat(const char *text, struct ds_vmstat *vmstat)
{
	char *copy;
	char *line;
	char *save = NULL;

	memset(vmstat, 0, sizeof(*vmstat));
	copy = strdup(text);
	if (copy == NULL)
		return -1;
	for (line = strtok_r(copy, "\n", &save); line != NULL;
	     line = strtok_r(NULL, "\n", &save)) {
		char *cursor = line;
		char *key;
		char *value;
		uint64_t number;

		while (isspace((unsigned char)*cursor))
			cursor++;
		key = cursor;
		while (*cursor != '\0' && !isspace((unsigned char)*cursor))
			cursor++;
		if (*cursor == '\0')
			continue;
		*cursor++ = '\0';
		value = ds_trim(cursor);
		if (ds_parse_u64(value, &number) != 0)
			continue;
		if (ds_streq(key, "pswpin"))
			vmstat->pswpin = number;
		else if (ds_streq(key, "pswpout"))
			vmstat->pswpout = number;
		else if (ds_streq(key, "pgmajfault"))
			vmstat->pgmajfault = number;
		else if (ds_streq(key, "pgscan_direct") ||
			 ds_streq(key, "pgscan_direct_throttle"))
			vmstat->pgscan_direct += number;
		else if (strncmp(key, "allocstall", 10) == 0)
			vmstat->allocstall += number;
	}
	free(copy);
	return 0;
}

static char *previous_token(char *line, char **token_end)
{
	char *end = line + strlen(line);

	while (end > line && isspace((unsigned char)end[-1]))
		end--;
	if (end == line)
		return NULL;
	*token_end = end;
	while (end > line && !isspace((unsigned char)end[-1]))
		end--;
	return end;
}

static int parse_swaps_line(char *line, struct ds_swap_entry *entry)
{
	char *priority_end;
	char *priority_start;
	char *used_end;
	char *used_start;
	char *size_end;
	char *size_start;
	char *type_end;
	char *type_start;
	char *path_end;

	memset(entry, 0, sizeof(*entry));
	priority_start = previous_token(line, &priority_end);
	if (priority_start == NULL)
		return -1;
	entry->priority = (int)strtol(priority_start, NULL, 10);
	*priority_start = '\0';

	used_start = previous_token(line, &used_end);
	if (used_start == NULL)
		return -1;
	entry->used_kb = strtoull(used_start, NULL, 10);
	*used_start = '\0';

	size_start = previous_token(line, &size_end);
	if (size_start == NULL)
		return -1;
	entry->size_kb = strtoull(size_start, NULL, 10);
	*size_start = '\0';

	type_start = previous_token(line, &type_end);
	if (type_start == NULL)
		return -1;
	*type_end = '\0';
	ds_strlcpy(entry->type, type_start, sizeof(entry->type));
	*type_start = '\0';

	path_end = type_start;
	while (path_end > line && isspace((unsigned char)path_end[-1]))
		path_end--;
	*path_end = '\0';
	{
		char *path_start = line;
		while (isspace((unsigned char)*path_start))
			path_start++;
		if (*path_start == '\0' || strlen(path_start) >= PATH_MAX)
			return -1;
		ds_strlcpy(entry->path, path_start, sizeof(entry->path));
	}
	return 0;
}

static int swap_list_append(struct ds_swap_list *list,
			    const struct ds_swap_entry *entry)
{
	if (list->count == list->capacity) {
		size_t new_capacity = list->capacity == 0 ? 8 : list->capacity * 2;
		struct ds_swap_entry *new_items =
			realloc(list->items, new_capacity * sizeof(*new_items));
		if (new_items == NULL)
			return -1;
		list->items = new_items;
		list->capacity = new_capacity;
	}
	list->items[list->count++] = *entry;
	return 0;
}

int ds_parse_swaps(const char *text, struct ds_swap_list *list)
{
	char *copy;
	char *line;
	char *save = NULL;

	ds_swap_list_free(list);
	copy = strdup(text);
	if (copy == NULL)
		return -1;
	for (line = strtok_r(copy, "\n", &save); line != NULL;
	     line = strtok_r(NULL, "\n", &save)) {
		struct ds_swap_entry entry;
		char *trimmed = ds_trim(line);
		if (*trimmed == '\0' || strncmp(trimmed, "Filename", 8) == 0)
			continue;
		if (parse_swaps_line(trimmed, &entry) != 0)
			continue;
		if (swap_list_append(list, &entry) != 0) {
			free(copy);
			ds_swap_list_free(list);
			return -1;
		}
	}
	free(copy);
	return 0;
}

const struct ds_swap_entry *ds_swap_list_find(const struct ds_swap_list *list,
					      const char *path)
{
	size_t index;

	for (index = 0; index < list->count; index++) {
		if (strcmp(list->items[index].path, path) == 0)
			return &list->items[index];
	}
	return NULL;
}

uint64_t ds_swap_list_total(const struct ds_swap_list *list, bool used)
{
	uint64_t total = 0;
	size_t index;

	for (index = 0; index < list->count; index++) {
		if (used)
			total += list->items[index].used_kb * 1024ULL;
		else
			total += list->items[index].size_kb * 1024ULL;
	}
	return total;
}

static int read_proc_text(const char *path, char *buffer, size_t capacity)
{
	if (ds_read_file(path, buffer, capacity, NULL) != 0) {
		ds_debug_errno(errno, "cannot read %s", path);
		return -1;
	}
	return 0;
}

int ds_proc_meminfo(struct ds_meminfo *meminfo)
{
	char buffer[128 * 1024];
	if (read_proc_text("/proc/meminfo", buffer, sizeof(buffer)) != 0)
		return -1;
	return ds_parse_meminfo(buffer, meminfo);
}

int ds_proc_pressure(const char *path, struct ds_pressure *pressure)
{
	char buffer[16 * 1024];
	if (read_proc_text(path, buffer, sizeof(buffer)) != 0) {
		memset(pressure, 0, sizeof(*pressure));
		return -1;
	}
	return ds_parse_pressure(buffer, pressure);
}

int ds_proc_vmstat(struct ds_vmstat *vmstat)
{
	char buffer[256 * 1024];
	if (read_proc_text("/proc/vmstat", buffer, sizeof(buffer)) != 0)
		return -1;
	return ds_parse_vmstat(buffer, vmstat);
}

int ds_proc_swaps(struct ds_swap_list *list)
{
	char buffer[128 * 1024];
	if (read_proc_text("/proc/swaps", buffer, sizeof(buffer)) != 0)
		return -1;
	return ds_parse_swaps(buffer, list);
}

static void read_loadavg(struct ds_sample *sample)
{
	char buffer[256];
	char *save = NULL;
	char *token;

	if (read_proc_text("/proc/loadavg", buffer, sizeof(buffer)) != 0)
		return;
	token = strtok_r(buffer, " \t", &save);
	if (token != NULL)
		sample->load1 = strtod(token, NULL);
	token = strtok_r(NULL, " \t", &save);
	if (token != NULL)
		sample->load5 = strtod(token, NULL);
	token = strtok_r(NULL, " \t", &save);
	if (token != NULL)
		sample->load15 = strtod(token, NULL);
}

int ds_sample_read(struct ds_sample *sample, char *error, size_t error_size)
{
	memset(sample, 0, sizeof(*sample));
	sample->timestamp_ms = ds_now_ms();
	sample->page_size = sysconf(_SC_PAGESIZE);
	if (sample->page_size <= 0)
		sample->page_size = 4096;

	if (ds_proc_meminfo(&sample->meminfo) != 0) {
		SET_ERROR("cannot read /proc/meminfo: %s", strerror(errno));
		return -1;
	}
	if (ds_proc_pressure("/proc/pressure/memory",
			     &sample->memory_pressure) != 0)
		ds_debug("memory pressure information is not available");
	if (ds_proc_pressure("/proc/pressure/io", &sample->io_pressure) != 0)
		ds_debug("I/O pressure information is not available");
	if (ds_proc_vmstat(&sample->vmstat) != 0) {
		SET_ERROR("cannot read /proc/vmstat: %s", strerror(errno));
		return -1;
	}
	ds_swap_list_init(&sample->swaps);
	if (ds_proc_swaps(&sample->swaps) != 0) {
		SET_ERROR("cannot read /proc/swaps: %s", strerror(errno));
		return -1;
	}
	read_loadavg(sample);
	return 0;
}

void ds_sample_free(struct ds_sample *sample)
{
	ds_swap_list_free(&sample->swaps);
}