/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "config.h"
#include "metrics.h"
#include "pool.h"
#include "proc.h"
#include "util.h"

#include <unistd.h>

int test_metrics(void)
{
	char directory[] = "/tmp/dynswap-metrics-XXXXXX";
	struct ds_config config;
	struct ds_sample sample;
	struct ds_pool pool;
	struct ds_policy_input input;
	struct ds_policy_decision decision;
	struct ds_metrics_state state;
	char output[8192];
	char error[256];

	CHECK(mkdtemp(directory) != NULL);
	ds_config_defaults(&config);
	snprintf(config.metrics_path, sizeof(config.metrics_path),
		 "%s/metrics.prom", directory);
	memset(&sample, 0, sizeof(sample));
	sample.meminfo.total = 8 * DS_GIB;
	sample.meminfo.available = 6 * DS_GIB;
	sample.meminfo.swap_total = 2 * DS_GIB;
	sample.meminfo.swap_free = 1 * DS_GIB;
	sample.memory_pressure.available = true;
	sample.memory_pressure.some10 = 4.5;
	sample.memory_pressure.full10 = 1.5;
	memset(&pool, 0, sizeof(pool));
	pool.dirfd = -1;
	pool.active_bytes = 512 * DS_MIB;
	pool.used_bytes = 64 * DS_MIB;
	pool.spare_bytes = 256 * DS_MIB;
	pool.active_count = 1;
	pool.spare_count = 1;
	memset(&input, 0, sizeof(input));
	input.mem_total = sample.meminfo.total;
	input.mem_available = sample.meminfo.available;
	input.swap_total = sample.meminfo.swap_total;
	input.swap_free = sample.meminfo.swap_free;
	input.disk_total = 100 * DS_GIB;
	input.disk_free = 90 * DS_GIB;
	input.max_swap = 8 * DS_GIB;
	memset(&decision, 0, sizeof(decision));
	decision.state = DS_STATE_WATCH;
	decision.desire = 0.25;
	decision.pressure = 12.0;
	decision.target_bytes = 1 * DS_GIB;
	memset(&state, 0, sizeof(state));
	state.started_ms = ds_now_ms();
	state.add_actions = 2;
	state.last_action_realtime = 123;

	CHECK_EQ_INT(ds_metrics_write(&config, &sample, &input, &decision,
				      &pool, &state, error, sizeof(error)),
		     0);
	CHECK_EQ_INT(ds_read_file(config.metrics_path, output, sizeof(output),
				  NULL),
		     0);
	CHECK(strstr(output, "dynswap_info{version=\"") != NULL);
	CHECK(strstr(output, "dynswap_memory_available_bytes 6442450944") != NULL);
	CHECK(strstr(output, "dynswap_managed_active_bytes 536870912") != NULL);
	CHECK(strstr(output, "dynswap_policy_state{state=\"watch\"} 1") != NULL);
	CHECK(strstr(output, "dynswap_actions_total{action=\"add\",result=\"ok\"} 2") != NULL);
	CHECK(strstr(output, "dynswap_filesystem_reserve_bytes") != NULL);

	unlink(config.metrics_path);
	rmdir(directory);
	return 0;
}