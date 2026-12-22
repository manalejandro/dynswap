/* SPDX-License-Identifier: MIT */
#include "policy.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static uint64_t reserve_bytes(const struct ds_config *config,
			      const struct ds_policy_input *input)
{
	uint64_t percentage =
		(uint64_t)((long double)input->disk_total *
			   (long double)config->disk_reserve_percent / 100.0L);

	return DS_MAX(config->disk_reserve, percentage);
}

static void set_reason(struct ds_policy_decision *decision, const char *format,
		       ...)
{
	va_list args;

	va_start(args, format);
	vsnprintf(decision->reason, sizeof(decision->reason), format, args);
	va_end(args);
}

static void update_trend(struct ds_policy *policy,
			 const struct ds_policy_input *input)
{
	double available_ratio;

	if (input->mem_total == 0)
		return;
	available_ratio =
		(double)input->mem_available / (double)input->mem_total;

	if (policy->have_previous && input->now_ms > policy->previous_sample_ms) {
		double seconds =
			(double)(input->now_ms - policy->previous_sample_ms) /
			1000.0;
		if (seconds >= 0.5 && seconds <= 300.0) {
			double instant =
				(available_ratio - policy->previous_available_ratio) /
				seconds;
			policy->trend_per_sec =
				policy->config->ewma_alpha * instant +
				(1.0 - policy->config->ewma_alpha) *
					policy->trend_per_sec;
			policy->trend_valid = true;
		}
	}

	policy->previous_available_ratio = available_ratio;
	policy->previous_sample_ms = input->now_ms;
	policy->have_previous = true;
}

static void record_failure(struct ds_policy *policy, uint64_t now_ms)
{
	uint64_t backoff_ms;

	policy->failures++;
	if (policy->failures > 8)
		policy->failures = 8;
	backoff_ms = 15000ULL << (policy->failures - 1);
	if (backoff_ms > 900000ULL)
		backoff_ms = 900000ULL;
	policy->retry_after_ms = now_ms + backoff_ms;
	policy->state = DS_STATE_DEGRADED;
}

void ds_policy_init(struct ds_policy *policy, const struct ds_config *config)
{
	memset(policy, 0, sizeof(*policy));
	policy->config = config;
	policy->state = DS_STATE_IDLE;
}

struct ds_policy_decision
ds_policy_evaluate(struct ds_policy *policy, const struct ds_policy_input *input)
{
	const struct ds_config *config = policy->config;
	struct ds_policy_decision decision;
	double available_ratio = 0.0;
	double swap_used_ratio = 0.0;
	double psi_some;
	double psi_full;
	double pressure_points;
	double pressure_norm;
	double pswpout_mib;
	double pswpout_score;
	double majfault_score;
	double desire;
	double target_ratio;
	double time_to_floor = 0.0;
	bool prediction = false;
	uint64_t target;
	uint64_t reserve;
	uint64_t max_alloc;
	uint64_t size;

	memset(&decision, 0, sizeof(decision));
	decision.state = DS_STATE_IDLE;
	set_reason(&decision, "steady state");

	if (input->mem_total > 0)
		available_ratio =
			(double)input->mem_available / (double)input->mem_total;
	if (input->swap_total > 0)
		swap_used_ratio =
			(double)(input->swap_total - input->swap_free) /
			(double)input->swap_total;

	update_trend(policy, input);

	psi_some = input->psi_available
			   ? DS_MAX(input->memory_some10,
				    input->memory_some60 * 0.8)
			   : 0.0;
	psi_full = input->psi_available
			   ? DS_MAX(input->memory_full10,
				    input->memory_full60 * 0.8)
			   : 0.0;
	pressure_points = DS_MAX(psi_some, psi_full * 4.0);
	pressure_norm =
		(pressure_points - config->psi_some_high) /
		(100.0 - config->psi_some_high);
	pressure_norm = ds_clamp_double(pressure_norm, 0.0, 1.0);

	pswpout_mib = input->rates.pswpout_bytes_per_sec / (double)DS_MIB;
	pswpout_score =
		ds_clamp_double(pswpout_mib / config->pswpout_high_mib, 0.0, 1.0);
	majfault_score = ds_clamp_double(
		input->rates.majfault_per_sec / 2000.0, 0.0, 1.0);

	desire = 0.0;
	desire += pressure_norm * 0.60;
	if (input->psi_available && psi_full > config->psi_full_high)
		desire += 0.15;

	if (available_ratio < config->low_watermark) {
		double deficit =
			(config->low_watermark - available_ratio) /
			config->low_watermark;
		desire += ds_clamp_double(deficit, 0.0, 1.0) * 0.80;
	}

	if (swap_used_ratio > 0.75) {
		double excess = (swap_used_ratio - 0.75) / 0.25;
		desire += ds_clamp_double(excess, 0.0, 1.0) * 0.15;
	}
	desire += pswpout_score * 0.15;
	desire += majfault_score * 0.10;

	if (policy->trend_valid && policy->trend_per_sec < -0.0001) {
		double horizon =
			(double)config->lookahead_ms / 1000.0;
		time_to_floor =
			(available_ratio - config->low_watermark) /
			(-policy->trend_per_sec);
		if (time_to_floor < 0.0)
			time_to_floor = 0.0;
		if (time_to_floor < horizon) {
			prediction = true;
			desire += 0.20 * (1.0 - time_to_floor / horizon);
		}
	}

	if (input->psi_available && input->io_full10 > config->io_caution) {
		double caution =
			(input->io_full10 - config->io_caution) / 100.0;
		desire -= ds_clamp_double(caution, 0.0, 1.0) * 0.10;
	}

	if (!input->psi_available && available_ratio < 0.10)
		desire += 0.25;

	decision.emergency = false;
	if (available_ratio <= 0.02 ||
	    (input->psi_available &&
	     psi_full >= config->psi_full_critical)) {
		decision.emergency = true;
		desire = 1.0;
	} else if (input->swap_total > 0 && input->swap_free == 0) {
		desire += 0.15;
	}

	desire = ds_clamp_double(desire, 0.0, 1.0);
	decision.desire = desire;
	decision.pressure = ds_clamp_double(
		DS_MAX(DS_MAX(psi_some, psi_full * 4.0),
		       DS_MAX(swap_used_ratio * 100.0, pswpout_score * 100.0)),
		0.0, 100.0);

	target_ratio = desire * desire;
	target = input->min_swap;
	if (desire >= config->grow_threshold) {
		uint64_t expansion;
		if (input->max_swap <= input->min_swap)
			expansion = 0;
		else
			expansion = (uint64_t)((long double)(input->max_swap -
							      input->min_swap) *
					       target_ratio);
		target += expansion;
	}
	if (target > input->max_swap)
		target = input->max_swap;
	/*
	 * Static swap, zram and zswap-backed areas already cover part of the
	 * target.  dynswap only needs to provide the remainder.
	 */
	if (target > input->unmanaged_swap_bytes)
		target -= input->unmanaged_swap_bytes;
	else
		target = 0;
	if (target < input->min_swap)
		target = input->min_swap;
	if (desire >= config->grow_threshold &&
	    target < input->managed_active_bytes)
		target = input->managed_active_bytes;
	if (target > input->max_swap)
		target = input->max_swap;
	decision.target_bytes = target;

	if (desire >= config->grow_threshold)
		policy->last_pressure_ms = input->now_ms;

	if (input->now_ms < policy->retry_after_ms) {
		uint64_t remaining = policy->retry_after_ms - input->now_ms;
		decision.state = DS_STATE_DEGRADED;
		set_reason(&decision,
			   "backing off after a failed action (%llu ms left)",
			   (unsigned long long)remaining);
		return decision;
	}

	reserve = reserve_bytes(config, input);
	max_alloc = input->disk_free > reserve ? input->disk_free - reserve : 0;

	if (decision.emergency) {
		decision.state = DS_STATE_EMERGENCY;
		if (input->managed_active_bytes >= input->max_swap) {
			set_reason(&decision,
				   "emergency: max_swap reached, cannot grow further");
			return decision;
		}
		if (input->managed_active_files >= config->max_files) {
			set_reason(&decision,
				   "emergency: max_files reached, cannot add a swap file");
			return decision;
		}
		if (max_alloc < config->min_file) {
			set_reason(&decision,
				   "emergency: only %llu MiB of disk space is available",
				   (unsigned long long)(max_alloc / DS_MIB));
			return decision;
		}
		size = input->max_swap - input->managed_active_bytes;
		if (size > config->max_file)
			size = config->max_file;
		if (size > max_alloc)
			size = max_alloc;
		size = ds_align_down(size, DS_MIB);
		if (size < config->min_file) {
			set_reason(&decision,
				   "emergency: not enough disk space for a %llu MiB file",
				   (unsigned long long)(config->min_file /
							DS_MIB));
			return decision;
		}
		decision.action = DS_ACTION_ADD;
		decision.add_bytes = size;
		set_reason(&decision,
			   "emergency: memory pressure is critical (%.1f%% full, %.1f%% some)",
			   psi_full, psi_some);
		return decision;
	}

	if (input->managed_active_bytes < input->min_swap) {
		uint64_t need = input->min_swap - input->managed_active_bytes;

		if (input->managed_active_files >= config->max_files) {
			decision.state = DS_STATE_HOLD;
			set_reason(&decision,
				   "min_swap is configured, but max_files has been reached");
			return decision;
		}
		if (policy->last_add_ms != 0 &&
		    input->now_ms - policy->last_add_ms <
			    config->grow_cooldown_ms) {
			decision.state = DS_STATE_COOLDOWN;
			set_reason(&decision,
				   "waiting to reach the configured min_swap");
			return decision;
		}
		size = DS_MIN(need, config->max_file);
		if (size > max_alloc)
			size = max_alloc;
		size = ds_align_down(size, DS_MIB);
		if (size < config->min_file || max_alloc < config->min_file) {
			decision.state = DS_STATE_DEGRADED;
			set_reason(&decision,
				   "cannot maintain min_swap: not enough disk space");
			return decision;
		}
		decision.action = DS_ACTION_ADD;
		decision.add_bytes = size;
		decision.state = DS_STATE_GROW;
		set_reason(&decision,
			   "maintaining the configured min_swap baseline");
		return decision;
	}

	if (desire >= config->grow_threshold) {
		uint64_t need;

		if (input->managed_active_files >= config->max_files) {
			decision.state = DS_STATE_HOLD;
			set_reason(&decision,
				   "pressure is high, but max_files has been reached");
			return decision;
		}
		if (target <= input->managed_active_bytes ||
		    target - input->managed_active_bytes < config->min_file) {
			decision.state = DS_STATE_HOLD;
			set_reason(&decision, "target swap size is already reached");
			return decision;
		}
		if (policy->last_add_ms != 0 &&
		    input->now_ms - policy->last_add_ms <
			    config->grow_cooldown_ms) {
			decision.state = DS_STATE_COOLDOWN;
			set_reason(&decision, "waiting for the growth cooldown");
			return decision;
		}

		need = target - input->managed_active_bytes;
		if (input->managed_active_bytes == 0) {
			size = DS_MIN(need, config->min_file);
		} else {
			double factor = config->growth_factor - 1.0;
			uint64_t growth =
				(uint64_t)((long double)input->managed_active_bytes *
					   factor);
			if (growth < config->min_file)
				growth = config->min_file;
			size = DS_MIN(need, growth);
		}
		if (size > config->max_file)
			size = config->max_file;
		if (size > max_alloc)
			size = max_alloc;
		size = ds_align_down(size, DS_MIB);

		if (max_alloc < config->min_file || size < config->min_file) {
			decision.state = DS_STATE_DEGRADED;
			set_reason(&decision,
				   "high pressure, but only %llu MiB of disk space is available",
				   (unsigned long long)(max_alloc / DS_MIB));
			return decision;
		}

		decision.action = DS_ACTION_ADD;
		decision.add_bytes = size;
		decision.state = DS_STATE_GROW;
		if (prediction)
			set_reason(&decision,
				   "memory pressure rising; available memory may reach the low watermark in %.0f s",
				   time_to_floor);
		else
			set_reason(&decision,
				   "memory pressure (%.1f%% full, %.1f%% some) calls for more swap",
				   psi_full, psi_some);
		return decision;
	}

	if (desire <= config->shrink_threshold) {
		if (input->managed_active_files == 0) {
			decision.state = DS_STATE_IDLE;
			set_reason(&decision, "no managed swap is active");
			return decision;
		}
		if (input->managed_active_bytes <= target) {
			decision.state = DS_STATE_IDLE;
			set_reason(&decision, "managed swap is at its baseline");
			return decision;
		}
		if (target > 0 &&
		    input->managed_active_bytes - target < config->min_file) {
			decision.state = DS_STATE_HOLD;
			set_reason(&decision,
				   "removing a file would undershoot the target");
			return decision;
		}
		if (policy->last_add_ms != 0 &&
		    input->now_ms - policy->last_add_ms < config->settle_ms) {
			decision.state = DS_STATE_HOLD;
			set_reason(&decision, "letting the recent growth settle");
			return decision;
		}
		{
			double allowed =
				(double)input->mem_available *
				config->max_swapoff_used_ratio;
			if ((double)input->managed_used_bytes > allowed) {
				decision.state = DS_STATE_HOLD;
				set_reason(&decision,
					   "swap still holds %llu MiB; refusing to drain it",
					   (unsigned long long)(input->managed_used_bytes /
								DS_MIB));
				return decision;
			}
		}
		if (policy->last_remove_ms != 0 &&
		    input->now_ms - policy->last_remove_ms <
			    config->shrink_cooldown_ms) {
			decision.state = DS_STATE_COOLDOWN;
			set_reason(&decision, "waiting for the shrink cooldown");
			return decision;
		}
		decision.action = DS_ACTION_REMOVE;
		decision.state = DS_STATE_SHRINK;
		set_reason(&decision,
			   "memory pressure is low; releasing one managed swap file");
		return decision;
	}

	decision.state = DS_STATE_WATCH;
	set_reason(&decision, "watching memory pressure");
	return decision;
}

void ds_policy_record_add(struct ds_policy *policy, uint64_t now_ms, bool success)
{
	if (success) {
		policy->last_add_ms = now_ms;
		policy->grow_events++;
		policy->failures = 0;
		policy->retry_after_ms = 0;
		policy->state = DS_STATE_GROW;
	} else {
		record_failure(policy, now_ms);
	}
}

void ds_policy_record_remove(struct ds_policy *policy, uint64_t now_ms,
			     bool success)
{
	if (success) {
		policy->last_remove_ms = now_ms;
		policy->failures = 0;
		policy->retry_after_ms = 0;
		policy->state = DS_STATE_SHRINK;
	} else {
		record_failure(policy, now_ms);
	}
}

const char *ds_policy_state_name(enum ds_policy_state state)
{
	switch (state) {
	case DS_STATE_IDLE:
		return "idle";
	case DS_STATE_WATCH:
		return "watch";
	case DS_STATE_GROW:
		return "grow";
	case DS_STATE_EMERGENCY:
		return "emergency";
	case DS_STATE_HOLD:
		return "hold";
	case DS_STATE_SHRINK:
		return "shrink";
	case DS_STATE_COOLDOWN:
		return "cooldown";
	case DS_STATE_DEGRADED:
		return "degraded";
	}
	return "unknown";
}

const char *ds_policy_action_name(enum ds_policy_action action)
{
	switch (action) {
	case DS_ACTION_NONE:
		return "none";
	case DS_ACTION_ADD:
		return "add";
	case DS_ACTION_REMOVE:
		return "remove";
	}
	return "unknown";
}