/* SPDX-License-Identifier: MIT */
#include "test.h"

#include "policy.h"

static void base_input(struct ds_policy_input *input)
{
	memset(input, 0, sizeof(*input));
	input->now_ms = 100000;
	input->mem_total = 32 * DS_GIB;
	input->mem_available = 30 * DS_GIB;
	input->swap_total = 0;
	input->swap_free = 0;
	input->disk_total = 1024 * DS_GIB;
	input->disk_free = 900 * DS_GIB;
	input->max_swap = 32 * DS_GIB;
	input->min_swap = 0;
	input->psi_available = true;
	input->managed_active_files = 0;
	input->managed_spare_files = 0;
}

static int check_idle(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_INT(decision.state, DS_STATE_IDLE);
	CHECK_EQ_U64(decision.target_bytes, 0);
	CHECK(decision.desire < 0.01);
	return 0;
}

static int check_growth(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 4 * DS_GIB;
	input.memory_some10 = 12.0;
	input.memory_full10 = 10.0;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_ADD);
	CHECK_EQ_INT(decision.state, DS_STATE_GROW);
	CHECK_EQ_U64(decision.add_bytes, config.min_file);
	CHECK(decision.target_bytes > 0);
	CHECK(decision.desire >= config.grow_threshold);
	return 0;
}

static int check_emergency(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 512 * DS_MIB;
	input.memory_full10 = 20.0;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK(decision.emergency);
	CHECK_EQ_INT(decision.action, DS_ACTION_ADD);
	CHECK_EQ_INT(decision.state, DS_STATE_EMERGENCY);
	CHECK_EQ_U64(decision.add_bytes, config.max_file);
	CHECK_EQ_U64(decision.add_bytes % DS_MIB, 0);
	return 0;
}

static int check_cooldown_and_ramp(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 4 * DS_GIB;
	input.memory_full10 = 10.0;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_ADD);
	ds_policy_record_add(&policy, input.now_ms, true);

	input.now_ms += 1000;
	input.managed_active_bytes = config.min_file;
	input.managed_active_files = 1;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_INT(decision.state, DS_STATE_COOLDOWN);

	input.now_ms += 20000;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_ADD);
	CHECK(decision.add_bytes >= config.min_file);
	CHECK_EQ_U64(decision.add_bytes % DS_MIB, 0);
	return 0;
}

static int check_shrink(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.now_ms = 1000000;
	input.managed_active_bytes = 1 * DS_GIB;
	input.managed_active_files = 1;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_REMOVE);
	CHECK_EQ_INT(decision.state, DS_STATE_SHRINK);
	return 0;
}

static int check_shrink_safety(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.now_ms = 1000000;
	input.mem_available = 30 * DS_GIB;
	input.managed_active_bytes = 4 * DS_GIB;
	input.managed_active_files = 1;
	input.managed_used_bytes = 20 * DS_GIB;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_INT(decision.state, DS_STATE_HOLD);
	CHECK(strstr(decision.reason, "refusing") != NULL);
	return 0;
}

static int check_baseline(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	config.min_swap = 1 * DS_GIB;
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.min_swap = config.min_swap;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_ADD);
	CHECK_EQ_INT(decision.state, DS_STATE_GROW);
	CHECK_EQ_U64(decision.add_bytes, 1 * DS_GIB);
	return 0;
}

static int check_disk_reserve(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 4 * DS_GIB;
	input.memory_full10 = 10.0;
	input.disk_total = 1 * DS_GIB;
	input.disk_free = 1100 * DS_MIB;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_INT(decision.state, DS_STATE_DEGRADED);
	CHECK(strstr(decision.reason, "disk space") != NULL);
	return 0;
}

static int check_max_files(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 4 * DS_GIB;
	input.memory_full10 = 10.0;
	input.managed_active_files = config.max_files;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_INT(decision.state, DS_STATE_HOLD);
	CHECK(strstr(decision.reason, "max_files") != NULL);
	return 0;
}

static int check_without_psi(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.psi_available = false;
	input.mem_available = 3 * DS_GIB;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_ADD);
	CHECK_EQ_INT(decision.state, DS_STATE_GROW);
	return 0;
}

static int check_unmanaged_swap(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 12 * DS_GIB;
	input.memory_some10 = 25.0;
	input.swap_total = 16 * DS_GIB;
	input.swap_free = 16 * DS_GIB;
	input.unmanaged_swap_bytes = 16 * DS_GIB;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_U64(decision.target_bytes, 0);
	return 0;
}

static int check_backoff(void)
{
	struct ds_config config;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;

	ds_config_defaults(&config);
	ds_policy_init(&policy, &config);
	base_input(&input);
	input.mem_available = 4 * DS_GIB;
	input.memory_full10 = 10.0;
	ds_policy_record_add(&policy, input.now_ms, false);
	input.now_ms += 1000;
	decision = ds_policy_evaluate(&policy, &input);
	CHECK_EQ_INT(decision.action, DS_ACTION_NONE);
	CHECK_EQ_INT(decision.state, DS_STATE_DEGRADED);
	CHECK(strstr(decision.reason, "backing off") != NULL);
	return 0;
}

int test_policy(void)
{
	if (check_idle() != 0)
		return 1;
	if (check_growth() != 0)
		return 1;
	if (check_emergency() != 0)
		return 1;
	if (check_cooldown_and_ramp() != 0)
		return 1;
	if (check_shrink() != 0)
		return 1;
	if (check_shrink_safety() != 0)
		return 1;
	if (check_baseline() != 0)
		return 1;
	if (check_disk_reserve() != 0)
		return 1;
	if (check_max_files() != 0)
		return 1;
	if (check_without_psi() != 0)
		return 1;
	if (check_unmanaged_swap() != 0)
		return 1;
	if (check_backoff() != 0)
		return 1;
	return 0;
}