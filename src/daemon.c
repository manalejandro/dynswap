/* SPDX-License-Identifier: MIT */
#include "daemon.h"

#include "log.h"
#include "metrics.h"
#include "monitor.h"
#include "notify.h"
#include "policy.h"
#include "pool.h"
#include "proc.h"
#include "runtime.h"
#include "util.h"
#include "version.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>



static int acquire_instance_lock(const struct ds_config *config, int *lock_fd,
				 char *error, size_t error_size)
{
	char lock_path[PATH_MAX];
	int fd;

	if (ds_path_join(lock_path, sizeof(lock_path), config->run_dir,
			 "dynswap.lock") != 0) {
		snprintf(error, error_size, "lock path is too long");
		return -1;
	}
	fd = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	if (fd < 0) {
		snprintf(error, error_size, "cannot open %.200s: %s", lock_path,
			 strerror(errno));
		return -1;
	}
	if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
		char pid_path[PATH_MAX];
		pid_t pid = 0;
		if (ds_path_join(pid_path, sizeof(pid_path), config->run_dir,
				 "dynswap.pid") == 0)
			(void)ds_read_pid_file(pid_path, &pid);
		if (pid > 0)
			snprintf(error, error_size,
				 "another dynswap instance is already running (pid %ld)",
				 (long)pid);
		else
			snprintf(error, error_size,
				 "another dynswap instance holds %.200s", lock_path);
		close(fd);
		return -1;
	}
	if (ftruncate(fd, 0) != 0)
		ds_debug_errno(errno, "cannot truncate %s", lock_path);
	*lock_fd = fd;
	return 0;
}

static void log_status(const struct ds_policy *policy,
		       const struct ds_policy_decision *decision,
		       const struct ds_pool *pool,
		       const struct ds_policy_input *input)
{
	char active[32];
	char target[32];
	char available[32];

	ds_format_size(pool->active_bytes, active, sizeof(active));
	ds_format_size(decision->target_bytes, target, sizeof(target));
	ds_format_size(input->mem_available, available, sizeof(available));
	ds_info("state=%s desire=%.2f pressure=%.1f%% active=%s target=%s available=%s reason=%s",
		ds_policy_state_name(decision->state), decision->desire,
		decision->pressure, active, target, available,
		decision->reason);
	(void)policy;
}

static int apply_add(struct ds_config *config, struct ds_pool *pool,
		     struct ds_policy *policy,
		     const struct ds_policy_input *input,
		     const struct ds_policy_decision *decision,
		     struct ds_metrics_state *metrics, uint64_t now_ms)
{
	char size[32];
	char error[256];
	struct ds_pool_file *file = NULL;
	uint64_t reserve;

	ds_format_size(decision->add_bytes, size, sizeof(size));
	if (config->dry_run) {
		ds_info("dry-run: would add %s of swap (%s)", size,
			decision->reason);
		ds_policy_record_add(policy, now_ms, true);
		metrics->add_actions++;
		metrics->last_action_realtime = ds_realtime_sec();
		return 0;
	}

	reserve = ds_pool_disk_reserve(config, input->disk_total);
	if (ds_pool_grow(pool, decision->add_bytes, config, input->disk_free,
			 reserve, &file, error, sizeof(error)) != 0) {
		ds_error("cannot add swap: %s", error);
		ds_policy_record_add(policy, now_ms, false);
		metrics->failed_actions++;
		return -1;
	}
	ds_format_size(file->size, size, sizeof(size));
	ds_info("added %s swap file %s (%s)", size, file->name,
		decision->reason);
	ds_policy_record_add(policy, now_ms, true);
	metrics->add_actions++;
	metrics->last_action_realtime = ds_realtime_sec();
	return 0;
}

static int apply_remove(struct ds_config *config, struct ds_pool *pool,
			struct ds_policy *policy,
			const struct ds_policy_input *input,
			struct ds_metrics_state *metrics, uint64_t now_ms)
{
	struct ds_pool_file *victim;
	char used[32];
	char error[256];
	double allowed;

	if (config->dry_run) {
		victim = ds_pool_find_victim(pool);
		if (victim == NULL) {
			ds_debug("dry-run: no managed swap file is active");
			return 0;
		}
		ds_info("dry-run: would release %s (%llu KiB used)", victim->name,
			(unsigned long long)(victim->used / 1024));
		ds_policy_record_remove(policy, now_ms, true);
		metrics->remove_actions++;
		metrics->last_action_realtime = ds_realtime_sec();
		return 0;
	}

	victim = ds_pool_find_victim(pool);
	if (victim == NULL) {
		ds_debug("no managed swap file is active");
		return 0;
	}
	allowed = (double)input->mem_available *
		  config->max_swapoff_used_ratio;
	if ((double)victim->used > allowed) {
		ds_format_size(victim->used, used, sizeof(used));
		ds_warn("not draining %s: it holds %s, more than the safety limit",
			victim->name, used);
		return 0;
	}
	if (ds_pool_deactivate(pool, victim, error, sizeof(error)) != 0) {
		ds_error("cannot release %s: %s", victim->name, error);
		ds_policy_record_remove(policy, now_ms, false);
		metrics->failed_actions++;
		return -1;
	}
	ds_info("released %s back into the warm pool", victim->name);
	ds_policy_record_remove(policy, now_ms, true);
	metrics->remove_actions++;
	metrics->last_action_realtime = ds_realtime_sec();
	return 0;
}

static void reload_configuration(struct ds_config *config,
				 const char *config_path,
				 bool startup_dry_run)
{
	struct ds_config updated;
	char error[256];

	if (ds_config_load(&updated, config_path, true, error,
			   sizeof(error)) != 0) {
		ds_error("configuration reload failed: %s", error);
		return;
	}
	if (strcmp(updated.swap_dir, config->swap_dir) != 0) {
		ds_warn("swap_dir cannot be changed at runtime; keeping %s",
			config->swap_dir);
		ds_strlcpy(updated.swap_dir, config->swap_dir,
			   sizeof(updated.swap_dir));
	}
	if (strcmp(updated.run_dir, config->run_dir) != 0) {
		ds_warn("run_dir cannot be changed at runtime; keeping %s",
			config->run_dir);
		ds_strlcpy(updated.run_dir, config->run_dir,
			   sizeof(updated.run_dir));
	}
	updated.dry_run = startup_dry_run;
	*config = updated;
	ds_log_set_level(config->log_level);
	ds_info("configuration reloaded from %s", config_path);
}

int ds_daemon_run(struct ds_config *config, const char *config_path)
{
	struct ds_pool pool;
	struct ds_policy policy;
	struct ds_policy_input input;
	struct ds_policy_decision decision;
	struct ds_monitor monitor;
	struct ds_rates rates;
	struct ds_metrics_state metrics;
	struct ds_sample sample;
	struct sigaction action;
	sigset_t mask;
	int signal_fd = -1;
	int lock_fd = -1;
	char pid_path[PATH_MAX] = "";
	char error[256] = "";
	uint64_t last_status_ms = 0;
	enum ds_policy_state last_state = DS_STATE_IDLE;
	unsigned failures = 0;
	int result = -1;

	if (geteuid() != 0) {
		ds_error("dynswap must run as root to manage swap");
		return -1;
	}
	if (ds_prepare_directory(config->run_dir, 0755, true) != 0) {
		ds_error_errno(errno, "cannot prepare %s", config->run_dir);
		return -1;
	}
	if (acquire_instance_lock(config, &lock_fd, error, sizeof(error)) != 0) {
		ds_error("%s", error);
		return -1;
	}
	if (ds_path_join(pid_path, sizeof(pid_path), config->run_dir,
			 "dynswap.pid") != 0 ||
	    ds_write_pid_file(pid_path, getpid()) != 0)
		ds_warn_errno(errno, "cannot write pid file");

	ds_notify_init(config->notify);
	ds_policy_init(&policy, config);
	ds_monitor_init(&monitor);
	memset(&metrics, 0, sizeof(metrics));
	metrics.started_ms = ds_now_ms();
	memset(&sample, 0, sizeof(sample));
	ds_swap_list_init(&sample.swaps);
	memset(&input, 0, sizeof(input));
	memset(&decision, 0, sizeof(decision));
	decision.state = DS_STATE_IDLE;
	strcpy(decision.reason, "no sample collected yet");

	if (ds_pool_open(&pool, config, !config->dry_run, error,
			 sizeof(error)) != 0) {
		ds_error("%s", error);
		goto out;
	}
	if (pool.available) {
		if (ds_pool_scan(&pool, error, sizeof(error)) != 0) {
			ds_error("%s", error);
			goto out_pool;
		}
		/*
		 * Files adopted from a previous run have not just been added by
		 * this process.  Give the system one settle window before the
		 * shrink policy may drain them.
		 */
		if (pool.active_count > 0)
			policy.last_add_ms = ds_now_ms();
		ds_info("managing %zu swap files in %s (%s)", pool.count,
			pool.directory, pool.fs_name);
	} else if (config->dry_run) {
		ds_info("dry-run: swap directory %s does not exist yet",
			config->swap_dir);
	}

	memset(&action, 0, sizeof(action));
	action.sa_handler = SIG_IGN;
	sigaction(SIGPIPE, &action, NULL);
	sigemptyset(&mask);
	sigaddset(&mask, SIGTERM);
	sigaddset(&mask, SIGINT);
	sigaddset(&mask, SIGHUP);
	sigaddset(&mask, SIGUSR1);
	if (sigprocmask(SIG_BLOCK, &mask, NULL) != 0) {
		ds_error_errno(errno, "cannot block signals");
		goto out_pool;
	}
	signal_fd = signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
	if (signal_fd < 0) {
		ds_error_errno(errno, "cannot create a signal fd");
		goto out_pool;
	}

	{
		char status[256];
		snprintf(status, sizeof(status),
			 "managing %u active and %u spare swap files in %s",
			 pool.active_count, pool.spare_count,
			 pool.available ? pool.fs_name : "no swap directory");
		ds_notify_ready(status);
		ds_info("dynswap %s started (dry_run=%s, interval=%llu ms)",
			DYNSWAP_VERSION, config->dry_run ? "yes" : "no",
			(unsigned long long)config->interval_ms);
	}

	for (;;) {
		bool stop = false;
		bool reload = false;
		struct pollfd poll_fd;
		int poll_result;

		ds_sample_free(&sample);
		if (ds_sample_read(&sample, error, sizeof(error)) != 0) {
			ds_error("cannot sample the system: %s", error);
			failures++;
			if (failures > 5) {
				ds_error("too many sampling failures, exiting");
				break;
			}
			goto wait_for_signal;
		}
		failures = 0;
		ds_monitor_update(&monitor, &sample, &rates);
		if (pool.available) {
			if (ds_pool_refresh_active(&pool, &sample.swaps, error,
						   sizeof(error)) != 0)
				ds_warn("cannot refresh active swap state: %s",
					error);
		}
		ds_fill_policy_input(config, &sample, &pool, &rates, &input);
		decision = ds_policy_evaluate(&policy, &input);

		if (decision.state != last_state ||
		    decision.action != DS_ACTION_NONE) {
			log_status(&policy, &decision, &pool, &input);
			last_state = decision.state;
		}

		switch (decision.action) {
		case DS_ACTION_ADD:
			(void)apply_add(config, &pool, &policy, &input,
					&decision, &metrics, input.now_ms);
			break;
		case DS_ACTION_REMOVE:
			(void)apply_remove(config, &pool, &policy, &input,
					   &metrics, input.now_ms);
			break;
		case DS_ACTION_NONE:
			break;
		}

		if (pool.available && !config->dry_run) {
			uint64_t disk_total;
			uint64_t disk_free;
			uint64_t reserve;

			ds_disk_space(&pool, config, &disk_total, &disk_free);
			reserve = ds_pool_disk_reserve(config, disk_total);
			if (ds_pool_trim(&pool, config, disk_free, reserve, error,
					 sizeof(error)) != 0)
				ds_warn("cannot trim spare pool: %s", error);
			if (decision.action == DS_ACTION_NONE &&
			    decision.desire < config->grow_threshold &&
			    pool.spare_count < config->spare_files) {
				error[0] = '\0';
				if (ds_pool_ensure_spare(&pool, config, disk_free,
							 reserve, error,
							 sizeof(error)) > 0)
					metrics.spare_created++;
				else if (error[0] != '\0')
					ds_debug("spare pool: %s", error);
			}
			ds_pool_recalculate(&pool);
		}

		if (config->metrics) {
			if (ds_metrics_write(config, &sample, &input, &decision,
					     &pool, &metrics, error,
					     sizeof(error)) != 0)
				ds_debug("metrics: %s", error);
		}

		if (ds_now_ms() - last_status_ms > 30000) {
			char status[512];
			char target[32];
			char active[32];
			ds_format_size(decision.target_bytes, target,
				       sizeof(target));
			ds_format_size(pool.active_bytes, active,
				       sizeof(active));
			snprintf(status, sizeof(status),
				 "state=%s desire=%.2f target=%s active=%s pressure=%.1f%%",
				 ds_policy_state_name(decision.state),
				 decision.desire, target, active,
				 decision.pressure);
			ds_notify_status(status);
			last_status_ms = ds_now_ms();
		}

wait_for_signal:
		poll_fd.fd = signal_fd;
		poll_fd.events = POLLIN;
		poll_fd.revents = 0;
		poll_result = poll(&poll_fd, 1, (int)config->interval_ms);
		if (poll_result < 0) {
			if (errno == EINTR)
				continue;
			ds_error_errno(errno, "poll failed");
			break;
		}
		if (poll_result == 0)
			continue;

		for (;;) {
			struct signalfd_siginfo info;
			ssize_t bytes = read(signal_fd, &info, sizeof(info));
			if (bytes < 0) {
				if (errno == EAGAIN || errno == EWOULDBLOCK)
					break;
				if (errno == EINTR)
					continue;
				ds_error_errno(errno, "cannot read signal");
				stop = true;
				break;
			}
			if (bytes != (ssize_t)sizeof(info))
				break;
			switch (info.ssi_signo) {
			case SIGTERM:
			case SIGINT:
				stop = true;
				break;
			case SIGHUP:
				reload = true;
				break;
			case SIGUSR1:
				log_status(&policy, &decision, &pool, &input);
				break;
			default:
				break;
			}
		}
		if (stop)
			break;
		if (reload) {
			reload_configuration(config, config_path,
					     config->dry_run);
			reload = false;
		}
	}

	result = 0;

out_pool:
	ds_notify_stopping();
	if (pool.available && pool.active_count > 0)
		ds_info("leaving %u active swap file(s) in place",
			pool.active_count);
	ds_pool_close(&pool);
out:
	if (signal_fd >= 0)
		close(signal_fd);
	if (pid_path[0] != '\0')
		unlink(pid_path);
	if (lock_fd >= 0) {
		flock(lock_fd, LOCK_UN);
		close(lock_fd);
	}
	ds_sample_free(&sample);
	return result;
}