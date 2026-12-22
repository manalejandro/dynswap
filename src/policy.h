/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_POLICY_H
#define DYNSWAP_POLICY_H

#include "common.h"
#include "config.h"
#include "monitor.h"

#include <stdbool.h>
#include <stdint.h>

enum ds_policy_state {
	DS_STATE_IDLE = 0,
	DS_STATE_WATCH,
	DS_STATE_GROW,
	DS_STATE_EMERGENCY,
	DS_STATE_HOLD,
	DS_STATE_SHRINK,
	DS_STATE_COOLDOWN,
	DS_STATE_DEGRADED
};

enum ds_policy_action {
	DS_ACTION_NONE = 0,
	DS_ACTION_ADD,
	DS_ACTION_REMOVE
};

struct ds_policy_input {
	uint64_t now_ms;
	uint64_t mem_total;
	uint64_t mem_available;
	uint64_t swap_total;
	uint64_t swap_free;
	uint64_t managed_active_bytes;
	uint64_t managed_used_bytes;
	uint64_t unmanaged_swap_bytes;
	unsigned managed_active_files;
	unsigned managed_spare_files;
	uint64_t disk_total;
	uint64_t disk_free;
	uint64_t max_swap;
	uint64_t min_swap;

	bool psi_available;
	double memory_some10;
	double memory_some60;
	double memory_full10;
	double memory_full60;
	double io_some10;
	double io_full10;

	struct ds_rates rates;
};

struct ds_policy_decision {
	enum ds_policy_action action;
	enum ds_policy_state state;
	uint64_t target_bytes;
	uint64_t add_bytes;
	double desire;
	double pressure;
	bool emergency;
	char reason[192];
};

struct ds_policy {
	const struct ds_config *config;

	uint64_t last_add_ms;
	uint64_t last_remove_ms;
	uint64_t last_pressure_ms;
	unsigned grow_events;
	unsigned failures;
	uint64_t retry_after_ms;

	double trend_per_sec;
	double previous_available_ratio;
	uint64_t previous_sample_ms;
	bool have_previous;
	bool trend_valid;

	enum ds_policy_state state;
};

void ds_policy_init(struct ds_policy *policy, const struct ds_config *config);
struct ds_policy_decision
ds_policy_evaluate(struct ds_policy *policy, const struct ds_policy_input *input);
void ds_policy_record_add(struct ds_policy *policy, uint64_t now_ms, bool success);
void ds_policy_record_remove(struct ds_policy *policy, uint64_t now_ms,
			     bool success);

const char *ds_policy_state_name(enum ds_policy_state state);
const char *ds_policy_action_name(enum ds_policy_action action);

#endif /* DYNSWAP_POLICY_H */