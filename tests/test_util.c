/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "util.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int check_sizes(void)
{
	uint64_t value;

	CHECK_EQ_INT(ds_parse_size("0", &value), 0);
	CHECK_EQ_U64(value, 0);
	CHECK_EQ_INT(ds_parse_size("12", &value), 0);
	CHECK_EQ_U64(value, 12);
	CHECK_EQ_INT(ds_parse_size("1K", &value), 0);
	CHECK_EQ_U64(value, 1024);
	CHECK_EQ_INT(ds_parse_size("1.5M", &value), 0);
	CHECK_EQ_U64(value, 1536 * 1024);
	CHECK_EQ_INT(ds_parse_size("2GiB", &value), 0);
	CHECK_EQ_U64(value, 2ULL * 1024 * 1024 * 1024);
	CHECK_EQ_INT(ds_parse_size("1T", &value), 0);
	CHECK_EQ_U64(value, 1024ULL * 1024 * 1024 * 1024);
	CHECK(ds_parse_size("-1M", &value) != 0);
	CHECK(ds_parse_size("1X", &value) != 0);
	CHECK(ds_parse_size("", &value) != 0);
	CHECK(ds_parse_size("garbage", &value) != 0);
	return 0;
}

static int check_durations(void)
{
	uint64_t value;

	CHECK_EQ_INT(ds_parse_duration_ms("5", &value), 0);
	CHECK_EQ_U64(value, 5000);
	CHECK_EQ_INT(ds_parse_duration_ms("1500ms", &value), 0);
	CHECK_EQ_U64(value, 1500);
	CHECK_EQ_INT(ds_parse_duration_ms("2m", &value), 0);
	CHECK_EQ_U64(value, 120000);
	CHECK_EQ_INT(ds_parse_duration_ms("1.5h", &value), 0);
	CHECK_EQ_U64(value, 5400000);
	CHECK(ds_parse_duration_ms("-2s", &value) != 0);
	CHECK(ds_parse_duration_ms("2 fortnights", &value) != 0);
	return 0;
}

static int check_booleans(void)
{
	bool value;

	CHECK_EQ_INT(ds_parse_bool("yes", &value), 0);
	CHECK(value);
	CHECK_EQ_INT(ds_parse_bool("off", &value), 0);
	CHECK(!value);
	CHECK(ds_parse_bool("maybe", &value) != 0);
	return 0;
}

static int check_strings(void)
{
	char buffer[8];
	unsigned char uuid[16];
	uint64_t number;

	CHECK_EQ_INT(ds_parse_u64("42", &number), 0);
	CHECK_EQ_U64(number, 42);
	CHECK(ds_parse_u64("-1", &number) != 0);
	CHECK(ds_parse_u64("4x", &number) != 0);

	CHECK(ds_path_is_absolute_safe("/var/lib/dynswap"));
	CHECK(!ds_path_is_absolute_safe("relative"));
	CHECK(!ds_path_is_absolute_safe("/tmp/with space"));
	CHECK(!ds_path_is_absolute_safe("/tmp/new\nline"));

	CHECK(ds_filename_is_safe("dynswap-0001-1048576.swap"));
	CHECK(!ds_filename_is_safe("../escape"));
	CHECK(!ds_filename_is_safe("with space"));
	CHECK(!ds_filename_is_safe(""));

	CHECK_EQ_INT(ds_strlcpy(buffer, "hello", sizeof(buffer)), 5);
	CHECK_STREQ(buffer, "hello");
	CHECK_EQ_INT(ds_strlcat(buffer, "!!", sizeof(buffer)), 7);
	CHECK_STREQ(buffer, "hello!!");
	CHECK(ds_strlcpy(buffer, "0123456789", sizeof(buffer)) < 0);

	CHECK_EQ_INT(ds_uuid_v4(uuid), 0);
	CHECK_EQ_INT(uuid[6] & 0xf0, 0x40);
	CHECK_EQ_INT(uuid[8] & 0xc0, 0x80);
	return 0;
}

static int check_files(void)
{
	char directory[] = "/tmp/dynswap-test-XXXXXX";
	char path[512];
	char buffer[32];
	struct stat st;

	CHECK(mkdtemp(directory) != NULL);
	snprintf(path, sizeof(path), "%s/sub", directory);
	CHECK_EQ_INT(ds_mkdir_p(path, 0700), 0);
	CHECK_EQ_INT(stat(path, &st), 0);
	CHECK(S_ISDIR(st.st_mode));

	snprintf(path, sizeof(path), "%s/sub/file", directory);
	CHECK_EQ_INT(ds_write_file_atomic(path, "hello\n", 6, 0600), 0);
	CHECK_EQ_INT(ds_read_file(path, buffer, sizeof(buffer), NULL), 0);
	CHECK_STREQ(buffer, "hello\n");
	CHECK_EQ_INT(stat(path, &st), 0);
	CHECK_EQ_INT(st.st_mode & 0777, 0600);

	unlink(path);
	rmdir(path);
	snprintf(path, sizeof(path), "%s/sub", directory);
	rmdir(path);
	rmdir(directory);
	return 0;
}

int test_util(void)
{
	if (check_sizes() != 0)
		return 1;
	if (check_durations() != 0)
		return 1;
	if (check_booleans() != 0)
		return 1;
	if (check_strings() != 0)
		return 1;
	if (check_files() != 0)
		return 1;
	return 0;
}