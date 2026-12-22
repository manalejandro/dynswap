/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_RUNTIME_H
#define DYNSWAP_RUNTIME_H

#include "config.h"
#include "monitor.h"
#include "policy.h"
#include "pool.h"
#include "proc.h"

#include <stdint.h>

void ds_disk_space(const struct ds_pool *pool, const struct ds_config *config,
		   uint64_t *total, uint64_t *free_bytes);
void ds_fill_policy_input(const struct ds_config *config,
			  const struct ds_sample *sample,
			  const struct ds_pool *pool,
			  const struct ds_rates *rates,
			  struct ds_policy_input *input);

#endif /* DYNSWAP_RUNTIME_H */