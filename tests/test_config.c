/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "config.h"
#include "util.h"

#include <unistd.h>

static int write_config(const char *directory, const char *contents, char *path,
			size_t path_size)
{
	snprintf(path, path_size, "%s/dynswap.conf", directory);
	return ds_write_file_atomic(path, contents, strlen(contents), 0600);
}

static int check_defaults(void)
{
	struct ds_config config;
	char error[256];

	ds_config_defaults(&config);
	CHECK_EQ_INT(ds_config_validate(&config, error, sizeof(error)), 0);
	CHECK_EQ_U64(config.min_file, 256 * DS_MIB);
	CHECK_EQ_U64(config.max_file, 4 * DS_GIB);
	CHECK_EQ_U64(config.max_swap, 0);
	CHECK_EQ_INT(config.priority, 100);
	CHECK_EQ_INT(config.max_files, 8);
	CHECK_EQ_INT(ds_config_resolved_max_swap(&config, 8 * DS_GIB),
		     8 * DS_GIB);
	config.max_swap_ratio = 2.0;
	CHECK_EQ_U64(ds_config_resolved_max_swap(&config, 8 * DS_GIB), 16 * DS_GIB);
	return 0;
}

static int check_parse(void)
{
	char directory[] = "/tmp/dynswap-config-XXXXXX";
	char path[512];
	struct ds_config config;
	char error[256];
	const char *contents =
		"# sample\n"
		"interval = 2s\n"
		"min_swap = 512M\n"
		"max_swap = auto\n"
		"max_swap_ratio = 1.5\n"
		"min_file = 128M\n"
		"max_file = 2G\n"
		"max_files = 12\n"
		"priority = 200\n"
		"discard = once\n"
		"allocation = zero\n"
		"warm_pool = no\n"
		"spare_pool = 0\n"
		"spare_files = 0\n"
		"spare_ttl = 0\n"
		"metrics = false\n"
		"log_level = debug\n"
		"dry_run = true\n";

	CHECK(mkdtemp(directory) != NULL);
	CHECK_EQ_INT(write_config(directory, contents, path, sizeof(path)), 0);
	CHECK_EQ_INT(ds_config_load(&config, path, true, error, sizeof(error)), 0);
	CHECK_EQ_U64(config.interval_ms, 2000);
	CHECK_EQ_U64(config.min_swap, 512 * DS_MIB);
	CHECK_EQ_U64(config.max_swap, 0);
	CHECK_EQ_U64(config.min_file, 128 * DS_MIB);
	CHECK_EQ_U64(config.max_file, 2 * DS_GIB);
	CHECK_EQ_INT(config.max_files, 12);
	CHECK_EQ_INT(config.priority, 200);
	CHECK_EQ_INT(config.discard, DS_DISCARD_ONCE);
	CHECK_EQ_INT(config.allocation, DS_ALLOC_ZERO);
	CHECK(!config.warm_pool);
	CHECK(!config.metrics);
	CHECK(config.dry_run);
	CHECK_EQ_INT(ds_config_validate(&config, error, sizeof(error)), 0);

	unlink(path);
	rmdir(directory);
	return 0;
}

static int check_errors(void)
{
	char directory[] = "/tmp/dynswap-config-XXXXXX";
	char path[512];
	struct ds_config config;
	char error[256];

	CHECK(mkdtemp(directory) != NULL);
	CHECK_EQ_INT(write_config(directory,
				  "unknown_key = 1\n", path, sizeof(path)),
		     0);
	CHECK(ds_config_load(&config, path, true, error, sizeof(error)) != 0);
	CHECK(strstr(error, "unknown") != NULL);

	CHECK_EQ_INT(write_config(directory,
				  "min_file = 1G\nmax_file = 128M\n", path,
				  sizeof(path)),
		     0);
	CHECK(ds_config_load(&config, path, true, error, sizeof(error)) != 0);

	CHECK_EQ_INT(write_config(directory,
				  "grow_threshold = 0.1\nshrink_threshold = 0.5\n",
				  path, sizeof(path)),
		     0);
	CHECK(ds_config_load(&config, path, true, error, sizeof(error)) != 0);

	CHECK_EQ_INT(write_config(directory,
				  "swap_dir = relative/path\n", path,
				  sizeof(path)),
		     0);
	CHECK(ds_config_load(&config, path, true, error, sizeof(error)) != 0);

	unlink(path);
	rmdir(directory);
	return 0;
}

static int check_setters(void)
{
	struct ds_config config;
	char error[256];

	ds_config_defaults(&config);
	CHECK_EQ_INT(ds_config_set(&config, "log_level", "trace", error,
				   sizeof(error)),
		     0);
	CHECK_EQ_INT(config.log_level, DS_LOG_TRACE);
	CHECK_EQ_INT(ds_config_set(&config, "discard", "pages", error,
				   sizeof(error)),
		     0);
	CHECK_EQ_INT(config.discard, DS_DISCARD_PAGES);
	CHECK_EQ_INT(ds_config_set(&config, "allocation", "fallocate", error,
				   sizeof(error)),
		     0);
	CHECK_EQ_INT(config.allocation, DS_ALLOC_FALLOCATE);
	CHECK(ds_config_set(&config, "priority", "40000", error,
			    sizeof(error)) != 0);
	CHECK(ds_config_set(&config, "max_files", "99", error,
			    sizeof(error)) != 0);
	return 0;
}

int test_config(void)
{
	if (check_defaults() != 0)
		return 1;
	if (check_parse() != 0)
		return 1;
	if (check_errors() != 0)
		return 1;
	if (check_setters() != 0)
		return 1;
	return 0;
}