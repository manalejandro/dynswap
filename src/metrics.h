/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_METRICS_H
#define DYNSWAP_METRICS_H

#include "config.h"
#include "policy.h"
#include "pool.h"
#include "proc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ds_metrics_state {
	uint64_t started_ms;
	uint64_t last_action_realtime;
	uint64_t add_actions;
	uint64_t remove_actions;
	uint64_t failed_actions;
	uint64_t spare_created;
};

int ds_metrics_write(const struct ds_config *config,
		     const struct ds_sample *sample,
		     const struct ds_policy_input *input,
		     const struct ds_policy_decision *decision,
		     const struct ds_pool *pool,
		     const struct ds_metrics_state *state, char *error,
		     size_t error_size);

#endif /* DYNSWAP_METRICS_H */