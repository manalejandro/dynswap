/* SPDX-License-Identifier: MIT */
#include "status.h"

#include "common.h"
#include "log.h"
#include "monitor.h"
#include "policy.h"
#include "pool.h"
#include "proc.h"
#include "runtime.h"
#include "swapfile.h"
#include "util.h"
#include "version.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

struct ds_runtime {
	struct ds_sample sample;
	struct ds_pool pool;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;
	struct ds_rates rates;
	pid_t daemon_pid;
	bool daemon_running;
	bool pool_available;
	char pool_error[256];
};

static void json_string(const char *text)
{
	const unsigned char *cursor = (const unsigned char *)text;

	putchar('"');
	for (; cursor != NULL && *cursor != '\0'; cursor++) {
		switch (*cursor) {
		case '\\':
			fputs("\\\\", stdout);
			break;
		case '"':
			fputs("\\\"", stdout);
			break;
		case '\n':
			fputs("\\n", stdout);
			break;
		case '\r':
			fputs("\\r", stdout);
			break;
		case '\t':
			fputs("\\t", stdout);
			break;
		default:
			if (*cursor < 0x20)
				printf("\\u%04x", *cursor);
			else
				putchar(*cursor);
			break;
		}
	}
	putchar('"');
}

static int collect_runtime(const struct ds_config *config,
			   struct ds_runtime *runtime, char *error,
			   size_t error_size)
{
	char pid_path[PATH_MAX];

	memset(runtime, 0, sizeof(*runtime));
	runtime->pool.dirfd = -1;
	ds_swap_list_init(&runtime->sample.swaps);

	if (ds_pool_open(&runtime->pool, config, false, runtime->pool_error,
			 sizeof(runtime->pool_error)) == 0) {
		runtime->pool_available = runtime->pool.available;
		if (runtime->pool_available) {
			if (ds_pool_scan(&runtime->pool, runtime->pool_error,
					 sizeof(runtime->pool_error)) != 0)
				runtime->pool_available = false;
		}
	} else {
		runtime->pool_available = false;
	}
	if (ds_sample_read(&runtime->sample, error, error_size) != 0)
		return -1;
	if (runtime->pool_available)
		(void)ds_pool_refresh_active(&runtime->pool,
					     &runtime->sample.swaps, NULL, 0);
	else
		ds_pool_recalculate(&runtime->pool);

	{
		struct ds_monitor monitor;
		ds_monitor_init(&monitor);
		ds_monitor_update(&monitor, &runtime->sample, &runtime->rates);
	}
	ds_policy_init(&runtime->policy, config);
	ds_fill_policy_input(config, &runtime->sample, &runtime->pool,
			     &runtime->rates, &runtime->input);
	runtime->decision =
		ds_policy_evaluate(&runtime->policy, &runtime->input);

	if (ds_path_join(pid_path, sizeof(pid_path), config->run_dir,
			 "dynswap.pid") == 0 &&
	    ds_read_pid_file(pid_path, &runtime->daemon_pid) == 0 &&
	    ds_pid_alive(runtime->daemon_pid)) {
		runtime->daemon_running = true;
	}
	return 0;
}

static void free_runtime(struct ds_runtime *runtime)
{
	ds_pool_close(&runtime->pool);
	ds_sample_free(&runtime->sample);
}

int ds_status_print(const struct ds_config *config, bool json, bool verbose)
{
	struct ds_runtime runtime;
	char error[256];
	char total[32];
	char available[32];
	char swap_total[32];
	char swap_used[32];
	char active[32];
	char spare[32];
	uint64_t swap_used_bytes = 0;
	double available_percent = 0.0;

	if (collect_runtime(config, &runtime, error, sizeof(error)) != 0) {
		ds_error("cannot collect status: %s", error);
		free_runtime(&runtime);
		return -1;
	}
	if (runtime.input.swap_total >= runtime.input.swap_free)
		swap_used_bytes =
			runtime.input.swap_total - runtime.input.swap_free;
	if (runtime.input.mem_total > 0)
		available_percent = (double)runtime.input.mem_available *
				    100.0 / (double)runtime.input.mem_total;

	ds_format_size(runtime.input.mem_total, total, sizeof(total));
	ds_format_size(runtime.input.mem_available, available,
		       sizeof(available));
	ds_format_size(runtime.input.swap_total, swap_total,
		       sizeof(swap_total));
	ds_format_size(swap_used_bytes, swap_used, sizeof(swap_used));
	ds_format_size(runtime.pool.active_bytes, active, sizeof(active));
	ds_format_size(runtime.pool.spare_bytes, spare, sizeof(spare));

	if (json) {
		printf("{\n");
		printf("  \"version\": \"%s\",\n", DYNSWAP_VERSION);
		printf("  \"daemon\": {\"running\": %s, \"pid\": %ld},\n",
		       runtime.daemon_running ? "true" : "false",
		       (long)runtime.daemon_pid);
		printf("  \"memory\": {\"total_bytes\": %llu, \"available_bytes\": %llu, \"available_percent\": %.3f},\n",
		       (unsigned long long)runtime.input.mem_total,
		       (unsigned long long)runtime.input.mem_available,
		       available_percent);
		printf("  \"swap\": {\"total_bytes\": %llu, \"used_bytes\": %llu},\n",
		       (unsigned long long)runtime.input.swap_total,
		       (unsigned long long)swap_used_bytes);
		printf("  \"pressure\": {\"memory_some10\": %.3f, "
		       "\"memory_full10\": %.3f, \"io_some10\": %.3f, "
		       "\"available\": %s},\n",
		       runtime.sample.memory_pressure.some10,
		       runtime.sample.memory_pressure.full10,
		       runtime.sample.io_pressure.some10,
		       runtime.input.psi_available ? "true" : "false");
		printf("  \"policy\": {\"state\": ");
		json_string(ds_policy_state_name(runtime.decision.state));
		printf(", \"action\": ");
		json_string(ds_policy_action_name(runtime.decision.action));
		printf(", \"desire\": %.6f, \"pressure\": %.3f, \"target_bytes\": %llu, \"add_bytes\": %llu, \"reason\": ",
		       runtime.decision.desire, runtime.decision.pressure,
		       (unsigned long long)runtime.decision.target_bytes,
		       (unsigned long long)runtime.decision.add_bytes);
		json_string(runtime.decision.reason);
		printf("},\n");
		printf("  \"managed\": {\"available\": %s, \"directory\": ",
		       runtime.pool_available ? "true" : "false");
		json_string(runtime.pool_available ? runtime.pool.directory
						   : config->swap_dir);
		printf(", \"filesystem\": ");
		json_string(runtime.pool_available ? runtime.pool.fs_name
						   : "unavailable");
		printf(", \"active_bytes\": %llu, \"used_bytes\": %llu, "
		       "\"spare_bytes\": %llu, \"active_files\": %u, "
		       "\"spare_files\": %u}",
		       (unsigned long long)runtime.pool.active_bytes,
		       (unsigned long long)runtime.pool.used_bytes,
		       (unsigned long long)runtime.pool.spare_bytes,
		       runtime.pool.active_count, runtime.pool.spare_count);
		if (verbose && runtime.pool_available) {
			printf(",\n  \"files\": [");
			for (size_t index = 0; index < runtime.pool.count;
			     index++) {
				struct ds_pool_file *file =
					&runtime.pool.files[index];
				if (index > 0)
					putchar(',');
				printf("\n    {\"name\": ");
				json_string(file->name);
				printf(", \"path\": ");
				json_string(file->path);
				printf(", \"size_bytes\": %llu, \"used_bytes\": %llu, \"active\": %s}",
				       (unsigned long long)file->size,
				       (unsigned long long)file->used,
				       file->active ? "true" : "false");
			}
			printf("\n  ]");
		}
		printf("\n}\n");
	} else {
		printf("dynswap %s\n", DYNSWAP_VERSION);
		if (runtime.daemon_running)
			printf("daemon:    running (pid %ld)\n",
			       (long)runtime.daemon_pid);
		else
			printf("daemon:    not running\n");
		printf("memory:    %s total, %s available (%.1f%%)\n", total,
		       available, available_percent);
		printf("swap:      %s total, %s used; managed %s active, %s spare\n",
		       swap_total, swap_used, active, spare);
		printf("pressure:  memory some10 %.1f%% full10 %.1f%%; io some10 %.1f%%\n",
		       runtime.sample.memory_pressure.some10,
		       runtime.sample.memory_pressure.full10,
		       runtime.sample.io_pressure.some10);
		printf("policy:    %s, desire %.2f, pressure %.1f%%, target ",
		       ds_policy_state_name(runtime.decision.state),
		       runtime.decision.desire, runtime.decision.pressure);
		{
			char target[32];
			ds_format_size(runtime.decision.target_bytes, target,
				       sizeof(target));
			printf("%s\n", target);
		}
		printf("reason:    %s\n", runtime.decision.reason);
		if (runtime.pool_available)
			printf("files:     %u active, %u spare in %s (%s)\n",
			       runtime.pool.active_count, runtime.pool.spare_count,
			       runtime.pool.directory, runtime.pool.fs_name);
		else
			printf("files:     swap directory unavailable: %s\n",
			       runtime.pool_error[0] != '\0'
				       ? runtime.pool_error
				       : config->swap_dir);
		if (verbose && runtime.pool_available) {
			printf("\n");
			for (size_t index = 0; index < runtime.pool.count;
			     index++) {
				struct ds_pool_file *file =
					&runtime.pool.files[index];
				char file_size[32];
				char file_used[32];
				ds_format_size(file->size, file_size,
					       sizeof(file_size));
				ds_format_size(file->used, file_used,
					       sizeof(file_used));
				printf("  %-40s %10s %10s  %s\n", file->name,
				       file_size, file_used,
				       file->active ? "active" : "spare");
			}
		}
	}
	free_runtime(&runtime);
	return 0;
}

int ds_plan_print(const struct ds_config *config, bool json)
{
	struct ds_runtime runtime;
	char error[256];

	if (collect_runtime(config, &runtime, error, sizeof(error)) != 0) {
		ds_error("cannot evaluate the policy: %s", error);
		free_runtime(&runtime);
		return -1;
	}
	if (json) {
		printf("{\"action\": ");
		json_string(ds_policy_action_name(runtime.decision.action));
		printf(", \"state\": ");
		json_string(ds_policy_state_name(runtime.decision.state));
		printf(", \"desire\": %.6f, \"pressure\": %.3f, \"target_bytes\": %llu, \"add_bytes\": %llu, \"reason\": ",
		       runtime.decision.desire, runtime.decision.pressure,
		       (unsigned long long)runtime.decision.target_bytes,
		       (unsigned long long)runtime.decision.add_bytes);
		json_string(runtime.decision.reason);
		printf(", \"managed_active_bytes\": %llu, \"mem_available_bytes\": %llu, \"disk_free_bytes\": %llu}\n",
		       (unsigned long long)runtime.pool.active_bytes,
		       (unsigned long long)runtime.input.mem_available,
		       (unsigned long long)runtime.input.disk_free);
	} else {
		char size[32];
		char target[32];
		char active[32];
		ds_format_size(runtime.decision.add_bytes, size, sizeof(size));
		ds_format_size(runtime.decision.target_bytes, target,
			       sizeof(target));
		ds_format_size(runtime.pool.active_bytes, active, sizeof(active));
		printf("current managed swap: %s\n", active);
		printf("target managed swap:  %s\n", target);
		printf("desire:               %.2f (pressure %.1f%%)\n",
		       runtime.decision.desire, runtime.decision.pressure);
		printf("state:                %s\n",
		       ds_policy_state_name(runtime.decision.state));
		if (runtime.decision.action == DS_ACTION_ADD)
			printf("action:               add %s\n", size);
		else if (runtime.decision.action == DS_ACTION_REMOVE)
			printf("action:               release one swap file\n");
		else
			printf("action:               none\n");
		printf("reason:               %s\n", runtime.decision.reason);
	}
	free_runtime(&runtime);
	return 0;
}

int ds_files_print(const struct ds_config *config, bool json)
{
	struct ds_runtime runtime;
	char error[256];

	if (collect_runtime(config, &runtime, error, sizeof(error)) != 0) {
		ds_error("cannot inspect the swap pool: %s", error);
		free_runtime(&runtime);
		return -1;
	}
	if (!runtime.pool_available) {
		ds_error("swap directory is unavailable: %s",
			 runtime.pool_error[0] != '\0' ? runtime.pool_error
						       : config->swap_dir);
		free_runtime(&runtime);
		return -1;
	}
	if (json) {
		printf("[");
		for (size_t index = 0; index < runtime.pool.count; index++) {
			struct ds_pool_file *file = &runtime.pool.files[index];
			if (index > 0)
				putchar(',');
			printf("\n  {\"name\": ");
			json_string(file->name);
			printf(", \"path\": ");
			json_string(file->path);
			printf(", \"size_bytes\": %llu, \"used_bytes\": %llu, \"active\": %s, \"mtime\": %lld}",
			       (unsigned long long)file->size,
			       (unsigned long long)file->used,
			       file->active ? "true" : "false",
			       (long long)file->mtime);
		}
		if (runtime.pool.count > 0)
			printf("\n");
		printf("]\n");
	} else {
		printf("%-42s %10s %10s  %-7s %s\n", "FILE", "SIZE", "USED",
		       "STATE", "MODIFIED");
		for (size_t index = 0; index < runtime.pool.count; index++) {
			struct ds_pool_file *file = &runtime.pool.files[index];
			char file_size[32];
			char file_used[32];
			char stamp[32] = "?";
			struct tm tm;
			if (localtime_r(&file->mtime, &tm) != NULL)
				strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M",
					 &tm);
			ds_format_size(file->size, file_size, sizeof(file_size));
			ds_format_size(file->used, file_used, sizeof(file_used));
			printf("%-42s %10s %10s  %-7s %s\n", file->name,
			       file_size, file_used,
			       file->active ? "active" : "spare", stamp);
		}
	}
	free_runtime(&runtime);
	return 0;
}

static int count_zram_devices(void)
{
	DIR *directory = opendir("/sys/block");
	struct dirent *entry;
	int count = 0;

	if (directory == NULL)
		return 0;
	while ((entry = readdir(directory)) != NULL) {
		if (strncmp(entry->d_name, "zram", 4) == 0)
			count++;
	}
	closedir(directory);
	return count;
}

static void print_check(const char *status, const char *format, ...)
{
	va_list args;
	printf("[%-4s] ", status);
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	putchar('\n');
}

int ds_check_print(const struct ds_config *config, const char *config_path,
		   bool json)
{
	struct ds_runtime runtime;
	char error[256];
	char path[PATH_MAX];
	unsigned failures = 0;
	unsigned warnings = 0;
	bool root = geteuid() == 0;
	bool psi = access("/proc/pressure/memory", R_OK) == 0;
	bool have_config = access(config_path, R_OK) == 0;
	int zram = count_zram_devices();
	char zswap[64] = "unknown";
	bool hibernation = false;

	(void)json;
	if (collect_runtime(config, &runtime, error, sizeof(error)) != 0) {
		ds_error("cannot collect diagnostics: %s", error);
		free_runtime(&runtime);
		return 1;
	}

	{
		char version[256] = "unknown";
		if (ds_read_file("/proc/version", version, sizeof(version), NULL) ==
		    0) {
			char *newline = strchr(version, '\n');
			if (newline != NULL)
				*newline = '\0';
		}
		print_check("ok", "kernel: %s", version);
	}
	print_check("ok", "configuration: %s (%s)", config_path,
		    have_config ? "present" : "using defaults");

	if (!root) {
		print_check("fail", "root privileges are required to swapon/swapoff");
		failures++;
	} else {
		print_check("ok", "running as root");
	}
	if (!psi) {
		print_check("warn", "PSI is not available; dynswap will use memory counters only");
		warnings++;
	} else {
		print_check("ok", "PSI memory pressure is available");
	}
	print_check("ok", "MemAvailable: %llu MiB",
		    (unsigned long long)(runtime.input.mem_available / DS_MIB));

	if (runtime.pool_available) {
		char fs_error[256];
		char fs_name[32];
		long fs_magic;
		if (ds_swapfile_detect_fs(runtime.pool.directory, &fs_magic,
					  fs_name, sizeof(fs_name), fs_error,
					  sizeof(fs_error)) != 0) {
			(void)fs_magic;
			print_check("fail", "swap filesystem is not safe for swap files: %s",
				    fs_error);
			failures++;
		} else {
			print_check("ok", "swap directory: %s (%s)",
				    runtime.pool.directory, fs_name);
		}
		print_check("ok", "filesystem free: %llu MiB, reserve: %llu MiB",
			    (unsigned long long)(runtime.input.disk_free / DS_MIB),
			    (unsigned long long)(ds_pool_disk_reserve(
						 config, runtime.input.disk_total) /
						 DS_MIB));
		runtime.pool_error[0] = '\0';
		if (runtime.pool.btrfs)
			print_check("ok", "btrfs: NOCOW is required and will be set on new files");
	} else {
		print_check("fail", "swap directory: %s",
			    runtime.pool_error[0] != '\0' ? runtime.pool_error
							  : config->swap_dir);
		failures++;
	}

	if (ds_read_file("/sys/module/zswap/parameters/enabled", zswap,
			 sizeof(zswap), NULL) == 0) {
		char *newline = strchr(zswap, '\n');
		if (newline != NULL)
			*newline = '\0';
		print_check("ok", "zswap: %s", zswap);
	} else {
		print_check("ok", "zswap: not present");
	}
	print_check("ok", "zram devices: %d", zram);

	if (ds_read_file("/sys/power/resume", path, sizeof(path), NULL) == 0) {
		char *newline = strchr(path, '\n');
		if (newline != NULL)
			*newline = '\0';
		hibernation = strcmp(path, "0:0") != 0;
	}
	if (hibernation) {
		print_check("warn", "hibernation is configured; keep a static swap area for resume");
		warnings++;
	} else {
		print_check("ok", "hibernation: no resume device configured");
	}

	if (config->dry_run) {
		print_check("warn", "dry_run is enabled; no swap changes will be made");
		warnings++;
	}
	if (!runtime.pool_available)
		;
	else if (runtime.pool.active_count > 0)
		print_check("ok", "managed swap: %u active, %u spare, %llu MiB used",
			    runtime.pool.active_count, runtime.pool.spare_count,
			    (unsigned long long)(runtime.pool.used_bytes / DS_MIB));
	else
		print_check("ok", "managed swap: no active files");

	if (runtime.daemon_running)
		print_check("ok", "daemon: running (pid %ld)",
			    (long)runtime.daemon_pid);
	else
		print_check("warn", "daemon: not running");
	if (runtime.pool_error[0] != '\0')
		print_check("warn", "%s", runtime.pool_error);

	printf("\n%u failure(s), %u warning(s)\n", failures, warnings);
	free_runtime(&runtime);
	return failures == 0 ? 0 : 1;
}

static int lock_is_held(const struct ds_config *config)
{
	char lock_path[PATH_MAX];
	int fd;
	int result;

	if (ds_path_join(lock_path, sizeof(lock_path), config->run_dir,
			 "dynswap.lock") != 0)
		return 0;
	fd = open(lock_path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	result = flock(fd, LOCK_EX | LOCK_NB) != 0;
	if (!result)
		(void)flock(fd, LOCK_UN);
	close(fd);
	return result;
}

int ds_cleanup(const struct ds_config *config, bool force)
{
	struct ds_pool pool;
	struct ds_sample sample;
	char error[256];
	uint64_t mem_available;
	unsigned removed = 0;
	unsigned released = 0;
	int result = -1;

	if (geteuid() != 0) {
		ds_error("cleanup requires root");
		return -1;
	}
	if (lock_is_held(config)) {
		ds_error("the dynswap daemon is running; stop it before cleanup");
		return -1;
	}
	if (ds_pool_open(&pool, config, false, error, sizeof(error)) != 0) {
		ds_error("%s", error);
		return -1;
	}
	if (!pool.available) {
		ds_error("swap directory is not available: %s", config->swap_dir);
		ds_pool_close(&pool);
		return -1;
	}
	if (ds_pool_scan(&pool, error, sizeof(error)) != 0) {
		ds_error("%s", error);
		ds_pool_close(&pool);
		return -1;
	}
	if (ds_sample_read(&sample, error, sizeof(error)) != 0) {
		ds_error("cannot read memory state: %s", error);
		ds_pool_close(&pool);
		return -1;
	}
	(void)ds_pool_refresh_active(&pool, &sample.swaps, NULL, 0);
	mem_available = sample.meminfo.available;
	ds_sample_free(&sample);

	if (config->dry_run) {
		printf("dry-run: would release %u active file(s) and remove %zu managed file(s)\n",
		       pool.active_count, pool.count);
		for (size_t index = 0; index < pool.count; index++) {
			struct ds_pool_file *file = &pool.files[index];
			printf("  %-42s %s\n", file->name,
			       file->active ? "active" : "spare");
		}
		ds_pool_close(&pool);
		return 0;
	}

	for (size_t index = 0; index < pool.count; index++) {
		struct ds_pool_file *file = &pool.files[index];
		double allowed = (double)mem_available *
				 config->max_swapoff_used_ratio;
		if (file->active && (double)file->used > allowed && !force) {
			ds_error("%s holds %llu MiB; refusing to swap it off (use --force to override)",
				 file->name,
				 (unsigned long long)(file->used / DS_MIB));
			ds_pool_close(&pool);
			return -1;
		}
	}
	for (size_t index = 0; index < pool.count; index++) {
		struct ds_pool_file *file = &pool.files[index];
		if (!file->active)
			continue;
		if (ds_pool_deactivate(&pool, file, error, sizeof(error)) != 0) {
			ds_error("%s", error);
			ds_pool_close(&pool);
			return -1;
		}
		released++;
	}
	while (pool.count > 0) {
		struct ds_pool_file *file = &pool.files[0];
		if (ds_pool_delete(&pool, file, error, sizeof(error)) != 0) {
			ds_error("%s", error);
			ds_pool_close(&pool);
			return -1;
		}
		removed++;
	}
	ds_pool_close(&pool);
	printf("released %u active swap file(s), removed %u managed file(s)\n",
	       released, removed);
	result = 0;
	return result;
}

int ds_reload(const struct ds_config *config)
{
	char pid_path[PATH_MAX];
	pid_t pid;

	if (ds_path_join(pid_path, sizeof(pid_path), config->run_dir,
			 "dynswap.pid") != 0 ||
	    ds_read_pid_file(pid_path, &pid) != 0 || !ds_pid_alive(pid)) {
		ds_error("dynswap is not running");
		return -1;
	}
	if (kill(pid, SIGHUP) != 0) {
		ds_error_errno(errno, "cannot signal dynswap (pid %ld)",
			       (long)pid);
		return -1;
	}
	printf("reload requested from dynswap (pid %ld)\n", (long)pid);
	return 0;
}