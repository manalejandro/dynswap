/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "config.h"
#include "swapfile.h"
#include "util.h"

#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static int check_header(void)
{
	const size_t page_size = 4096;
	unsigned char *page = calloc(1, page_size);
	unsigned char uuid[16];
	uint32_t value;
	int result;

	CHECK(page != NULL);
	for (size_t i = 0; i < sizeof(uuid); i++)
		uuid[i] = (unsigned char)i;
	result = ds_swapfile_build_header(page, page_size, 4 * DS_MIB, uuid);
	CHECK_EQ_INT(result, 0);
	memcpy(&value, page + 1024, sizeof(value));
	CHECK_EQ_U64(value, 1);
	memcpy(&value, page + 1028, sizeof(value));
	CHECK_EQ_U64(value, (4 * DS_MIB) / page_size - 1);
	memcpy(&value, page + 1032, sizeof(value));
	CHECK_EQ_U64(value, 0);
	CHECK(memcmp(page + 1036, uuid, sizeof(uuid)) == 0);
	CHECK(memcmp(page + 1052, "dynswap", 7) == 0);
	CHECK(memcmp(page + page_size - 10, "SWAPSPACE2", 10) == 0);

	free(page);
	page = calloc(1, 65536);
	CHECK(page != NULL);
	CHECK_EQ_INT(ds_swapfile_build_header(page, 65536, DS_GIB, NULL), 0);
	memcpy(&value, page + 1028, sizeof(value));
	CHECK_EQ_U64(value, DS_GIB / 65536 - 1);
	CHECK(memcmp(page + 65536 - 10, "SWAPSPACE2", 10) == 0);
	free(page);

	page = calloc(1, page_size);
	CHECK(page != NULL);
	CHECK(ds_swapfile_build_header(page, page_size, 9 * page_size, uuid) != 0);
	CHECK(ds_swapfile_build_header(page, page_size, 10 * page_size + 1, uuid) != 0);
	CHECK(ds_swapfile_build_header(page, 1024, 10 * page_size, uuid) != 0);
	free(page);
	return 0;
}

static int check_names(void)
{
	unsigned serial;
	uint64_t size;
	char name[128];

	CHECK_EQ_INT(ds_swapfile_parse_name("dynswap-0001-268435456.swap",
					    &serial, &size),
		     0);
	CHECK_EQ_U64(serial, 1);
	CHECK_EQ_U64(size, 268435456);
	CHECK_EQ_INT(ds_swapfile_parse_name("dynswap-999999-1048576.swap",
					    &serial, &size),
		     0);
	CHECK_EQ_U64(serial, 999999);
	CHECK(ds_swapfile_parse_name("dynswap-1-0.swap", &serial, &size) != 0);
	CHECK(ds_swapfile_parse_name("dynswap-1-10", &serial, &size) != 0);
	CHECK(ds_swapfile_parse_name("other-1-10.swap", &serial, &size) != 0);
	CHECK(ds_swapfile_parse_name("dynswap--10.swap", &serial, &size) != 0);
	CHECK(ds_swapfile_parse_name("dynswap-1-10.swapx", &serial, &size) != 0);

	CHECK_EQ_INT(ds_swapfile_make_name(name, sizeof(name), 7, 1048576), 0);
	CHECK_STREQ(name, "dynswap-0007-1048576.swap");
	CHECK(ds_swapfile_make_name(name, 8, 7, 1048576) != 0);
	return 0;
}

static int check_create(void)
{
	char directory[] = "/tmp/dynswap-swapfile-XXXXXX";
	char path[512];
	char page[4096];
	struct ds_config config;
	char error[256];
	int dirfd;
	int fd;
	struct stat st;
	uint32_t value;

	CHECK(mkdtemp(directory) != NULL);
	dirfd = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	CHECK(dirfd >= 0);
	ds_config_defaults(&config);
	config.allocation = DS_ALLOC_AUTO;
	CHECK_EQ_INT(ds_swapfile_create(dirfd, directory,
					"dynswap-0001-4194304.swap", 4 * DS_MIB,
					&config, false, error, sizeof(error)),
		     0);
	CHECK_EQ_INT(ds_path_join(path, sizeof(path), directory,
				  "dynswap-0001-4194304.swap"),
		     0);
	CHECK_EQ_INT(stat(path, &st), 0);
	CHECK_EQ_INT(st.st_size, 4 * DS_MIB);
	CHECK_EQ_INT(st.st_mode & 0777, 0600);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	CHECK(fd >= 0);
	CHECK_EQ_INT(read(fd, page, sizeof(page)), (int)sizeof(page));
	close(fd);
	memcpy(&value, page + 1024, sizeof(value));
	CHECK_EQ_U64(value, 1);
	memcpy(&value, page + 1028, sizeof(value));
	CHECK_EQ_U64(value, (4 * DS_MIB) / sizeof(page) - 1);
	CHECK(memcmp(page + sizeof(page) - 10, "SWAPSPACE2", 10) == 0);

	unlink(path);
	close(dirfd);
	rmdir(directory);
	return 0;
}

int test_swapfile(void)
{
	if (check_header() != 0)
		return 1;
	if (check_names() != 0)
		return 1;
	if (check_create() != 0)
		return 1;
	return 0;
}