/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "config.h"
#include "pool.h"
#include "proc.h"
#include "swapfile.h"
#include "util.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int test_pool(void)
{
	char directory[] = "/tmp/dynswap-pool-XXXXXX";
	char swap_dir[512];
	char first[512];
	char second[512];
	struct ds_config config;
	struct ds_pool pool;
	struct ds_swap_list swaps;
	char error[256];
	int fd;

	CHECK(mkdtemp(directory) != NULL);
	snprintf(swap_dir, sizeof(swap_dir), "%s/swap", directory);
	CHECK_EQ_INT(ds_mkdir_p(swap_dir, 0700), 0);

	ds_config_defaults(&config);
	snprintf(config.swap_dir, sizeof(config.swap_dir), "%s", swap_dir);

	CHECK_EQ_INT(ds_path_join(first, sizeof(first), swap_dir,
				  "dynswap-0001-4194304.swap"),
		     0);
	CHECK_EQ_INT(ds_path_join(second, sizeof(second), swap_dir,
				  "dynswap-0002-8388608.swap"),
		     0);
	fd = open(first, O_CREAT | O_RDWR | O_EXCL, 0600);
	CHECK(fd >= 0);
	CHECK_EQ_INT(ftruncate(fd, 4 * DS_MIB), 0);
	close(fd);
	fd = open(second, O_CREAT | O_RDWR | O_EXCL, 0600);
	CHECK(fd >= 0);
	CHECK_EQ_INT(ftruncate(fd, 8 * DS_MIB), 0);
	close(fd);

	memset(&pool, 0, sizeof(pool));
	pool.dirfd = -1;
	CHECK_EQ_INT(ds_pool_open(&pool, &config, false, error, sizeof(error)),
		     0);
	CHECK(pool.available);
	CHECK_EQ_INT(ds_pool_scan(&pool, error, sizeof(error)), 0);
	CHECK_EQ_U64(pool.count, 2);
	CHECK_EQ_U64(pool.files[0].serial, 1);
	CHECK_EQ_U64(pool.files[0].size, 4 * DS_MIB);
	CHECK_EQ_U64(pool.files[1].serial, 2);
	CHECK_EQ_U64(pool.files[1].size, 8 * DS_MIB);
	CHECK_EQ_U64(pool.spare_bytes, 12 * DS_MIB);
	CHECK_EQ_U64(pool.spare_count, 2);

	ds_swap_list_init(&swaps);
	{
		swaps.items = calloc(1, sizeof(swaps.items[0]));
		CHECK(swaps.items != NULL);
		ds_strlcpy(swaps.items[0].path, second,
			   sizeof(swaps.items[0].path));
		ds_strlcpy(swaps.items[0].type, "file",
			   sizeof(swaps.items[0].type));
		swaps.items[0].size_kb = 8 * 1024;
		swaps.items[0].used_kb = 128;
		swaps.items[0].priority = 100;
		swaps.count = 1;
		swaps.capacity = 1;
	}
	CHECK_EQ_INT(ds_pool_refresh_active(&pool, &swaps, error, sizeof(error)), 0);
	CHECK_EQ_U64(pool.active_count, 1);
	CHECK_EQ_U64(pool.spare_count, 1);
	CHECK_EQ_U64(pool.active_bytes, 8 * DS_MIB);
	CHECK_EQ_U64(pool.used_bytes, 128 * 1024);
	CHECK(ds_pool_find_victim(&pool) != NULL);
	CHECK_EQ_U64(ds_pool_find_victim(&pool)->size, 8 * DS_MIB);

	ds_swap_list_free(&swaps);
	ds_pool_close(&pool);
	unlink(first);
	unlink(second);
	rmdir(swap_dir);
	rmdir(directory);
	return 0;
}