/* SPDX-License-Identifier: MIT */
#include "config.h"

#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SET_ERROR(...)                                                          \
	do {                                                                     \
		if (error != NULL && error_size > 0)                              \
			snprintf(error, error_size, __VA_ARGS__);                  \
	} while (0)

void ds_config_defaults(struct ds_config *config)
{
	memset(config, 0, sizeof(*config));
	ds_strlcpy(config->swap_dir, DS_DEFAULT_SWAP_DIR,
		   sizeof(config->swap_dir));
	ds_strlcpy(config->run_dir, DS_DEFAULT_RUN_DIR,
		   sizeof(config->run_dir));
	ds_strlcpy(config->metrics_path, DS_DEFAULT_RUN_DIR "/metrics.prom",
		   sizeof(config->metrics_path));

	config->interval_ms = 5000;
	config->log_level = DS_LOG_INFO;

	config->min_swap = 0;
	config->max_swap = 0; /* automatic: max_swap_ratio * RAM */
	config->max_swap_ratio = 1.0;
	config->min_file = 256 * DS_MIB;
	config->max_file = 4 * DS_GIB;
	config->max_files = 8;
	config->priority = 100;
	config->discard = DS_DISCARD_NONE;
	config->allocation = DS_ALLOC_AUTO;

	config->grow_threshold = 0.30;
	config->shrink_threshold = 0.08;
	config->low_watermark = 0.15;
	config->psi_some_high = 20.0;
	config->psi_full_high = 5.0;
	config->psi_full_critical = 15.0;
	config->pswpout_high_mib = 16.0;
	config->io_caution = 25.0;

	config->grow_cooldown_ms = 15000;
	config->shrink_cooldown_ms = 60000;
	config->settle_ms = 120000;
	config->lookahead_ms = 45000;
	config->ewma_alpha = 0.30;
	config->growth_factor = 2.0;

	config->disk_reserve = 1 * DS_GIB;
	config->disk_reserve_percent = 5.0;

	config->warm_pool = true;
	config->spare_pool = 1 * DS_GIB;
	config->spare_files = 1;
	config->spare_ttl_ms = 0; /* a warm spare does not expire by default */

	config->max_swapoff_used_ratio = 0.50;

	config->metrics = true;
	config->notify = true;
	config->dry_run = false;
}

const char *ds_discard_mode_name(ds_discard_mode mode)
{
	switch (mode) {
	case DS_DISCARD_NONE:
		return "none";
	case DS_DISCARD_ONCE:
		return "once";
	case DS_DISCARD_PAGES:
		return "pages";
	}
	return "none";
}

const char *ds_alloc_mode_name(ds_alloc_mode mode)
{
	switch (mode) {
	case DS_ALLOC_AUTO:
		return "auto";
	case DS_ALLOC_FALLOCATE:
		return "fallocate";
	case DS_ALLOC_ZERO:
		return "zero";
	}
	return "auto";
}

static int set_size(const char *value, uint64_t *field, const char *name,
		    char *error, size_t error_size)
{
	if (ds_parse_size(value, field) != 0) {
		SET_ERROR("invalid size for %s: '%s'", name, value);
		return -1;
	}
	return 0;
}

static int set_duration(const char *value, uint64_t *field, const char *name,
			char *error, size_t error_size)
{
	if (ds_parse_duration_ms(value, field) != 0) {
		SET_ERROR("invalid duration for %s: '%s'", name, value);
		return -1;
	}
	return 0;
}

static int set_ratio(const char *value, double *field, const char *name,
		     char *error, size_t error_size)
{
	char *end = NULL;
	double parsed;

	errno = 0;
	parsed = strtod(value, &end);
	if (errno != 0 || end == value || *end != '\0') {
		SET_ERROR("invalid number for %s: '%s'", name, value);
		return -1;
	}
	*field = parsed;
	return 0;
}

static int set_bool(const char *value, bool *field, const char *name,
		    char *error, size_t error_size)
{
	if (ds_parse_bool(value, field) != 0) {
		SET_ERROR("invalid boolean for %s: '%s'", name, value);
		return -1;
	}
	return 0;
}

static int parse_enum(const char *value, const char *const *names,
		      unsigned count)
{
	unsigned index;

	for (index = 0; index < count; index++) {
		if (strcasecmp(value, names[index]) == 0)
			return (int)index;
	}
	return -1;
}

int ds_config_set(struct ds_config *config, const char *key, const char *value,
		  char *error, size_t error_size)
{
	if (ds_streq(key, "swap_dir")) {
		if (ds_strlcpy(config->swap_dir, value,
			       sizeof(config->swap_dir)) < 0) {
			SET_ERROR("swap_dir is too long");
			return -1;
		}
	} else if (ds_streq(key, "run_dir")) {
		if (ds_strlcpy(config->run_dir, value,
			       sizeof(config->run_dir)) < 0) {
			SET_ERROR("run_dir is too long");
			return -1;
		}
	} else if (ds_streq(key, "metrics_path")) {
		if (ds_strlcpy(config->metrics_path, value,
			       sizeof(config->metrics_path)) < 0) {
			SET_ERROR("metrics_path is too long");
			return -1;
		}
	} else if (ds_streq(key, "interval")) {
		if (set_duration(value, &config->interval_ms, key, error,
				 error_size) != 0)
			return -1;
	} else if (ds_streq(key, "log_level")) {
		bool ok;
		config->log_level = ds_log_level_from_string(value, &ok);
		if (!ok) {
			SET_ERROR("invalid log_level: '%s'", value);
			return -1;
		}
	} else if (ds_streq(key, "min_swap")) {
		if (set_size(value, &config->min_swap, key, error, error_size) !=
		    0)
			return -1;
	} else if (ds_streq(key, "max_swap")) {
		if (strcasecmp(value, "auto") == 0) {
			config->max_swap = 0;
		} else if (set_size(value, &config->max_swap, key, error,
				    error_size) != 0) {
			return -1;
		}
	} else if (ds_streq(key, "max_swap_ratio")) {
		if (set_ratio(value, &config->max_swap_ratio, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "min_file")) {
		if (set_size(value, &config->min_file, key, error, error_size) !=
		    0)
			return -1;
	} else if (ds_streq(key, "max_file")) {
		if (set_size(value, &config->max_file, key, error, error_size) !=
		    0)
			return -1;
	} else if (ds_streq(key, "max_files")) {
		uint64_t parsed;
		if (ds_parse_u64(value, &parsed) != 0 || parsed > 32) {
			SET_ERROR("invalid max_files: '%s'", value);
			return -1;
		}
		config->max_files = (unsigned)parsed;
	} else if (ds_streq(key, "priority")) {
		uint64_t parsed;
		if (ds_parse_u64(value, &parsed) != 0 || parsed > 32767) {
			SET_ERROR("invalid priority: '%s'", value);
			return -1;
		}
		config->priority = (int)parsed;
	} else if (ds_streq(key, "discard")) {
		static const char *const names[] = { "none", "once", "pages" };
		int parsed = parse_enum(value, names, DS_ARRAY_SIZE(names));
		if (parsed < 0) {
			SET_ERROR("invalid discard mode: '%s'", value);
			return -1;
		}
		config->discard = (ds_discard_mode)parsed;
	} else if (ds_streq(key, "allocation")) {
		static const char *const names[] = { "auto", "fallocate",
						     "zero" };
		int parsed = parse_enum(value, names, DS_ARRAY_SIZE(names));
		if (parsed < 0) {
			SET_ERROR("invalid allocation mode: '%s'", value);
			return -1;
		}
		config->allocation = (ds_alloc_mode)parsed;
	} else if (ds_streq(key, "grow_threshold")) {
		if (set_ratio(value, &config->grow_threshold, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "shrink_threshold")) {
		if (set_ratio(value, &config->shrink_threshold, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "low_watermark")) {
		if (set_ratio(value, &config->low_watermark, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "psi_some_high")) {
		if (set_ratio(value, &config->psi_some_high, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "psi_full_high")) {
		if (set_ratio(value, &config->psi_full_high, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "psi_full_critical")) {
		if (set_ratio(value, &config->psi_full_critical, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "pswpout_high")) {
		if (set_ratio(value, &config->pswpout_high_mib, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "io_caution")) {
		if (set_ratio(value, &config->io_caution, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "grow_cooldown")) {
		if (set_duration(value, &config->grow_cooldown_ms, key, error,
				 error_size) != 0)
			return -1;
	} else if (ds_streq(key, "shrink_cooldown")) {
		if (set_duration(value, &config->shrink_cooldown_ms, key, error,
				 error_size) != 0)
			return -1;
	} else if (ds_streq(key, "settle_time")) {
		if (set_duration(value, &config->settle_ms, key, error,
				 error_size) != 0)
			return -1;
	} else if (ds_streq(key, "lookahead")) {
		if (set_duration(value, &config->lookahead_ms, key, error,
				 error_size) != 0)
			return -1;
	} else if (ds_streq(key, "ewma_alpha")) {
		if (set_ratio(value, &config->ewma_alpha, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "growth_factor")) {
		if (set_ratio(value, &config->growth_factor, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "disk_reserve")) {
		if (set_size(value, &config->disk_reserve, key, error,
			     error_size) != 0)
			return -1;
	} else if (ds_streq(key, "disk_reserve_percent")) {
		if (set_ratio(value, &config->disk_reserve_percent, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "warm_pool")) {
		if (set_bool(value, &config->warm_pool, key, error,
			     error_size) != 0)
			return -1;
	} else if (ds_streq(key, "spare_pool")) {
		if (set_size(value, &config->spare_pool, key, error, error_size) !=
		    0)
			return -1;
	} else if (ds_streq(key, "spare_files")) {
		uint64_t parsed;
		if (ds_parse_u64(value, &parsed) != 0 || parsed > 32) {
			SET_ERROR("invalid spare_files: '%s'", value);
			return -1;
		}
		config->spare_files = (unsigned)parsed;
	} else if (ds_streq(key, "spare_ttl")) {
		if (set_duration(value, &config->spare_ttl_ms, key, error,
				 error_size) != 0)
			return -1;
	} else if (ds_streq(key, "max_swapoff_used_ratio")) {
		if (set_ratio(value, &config->max_swapoff_used_ratio, key, error,
			      error_size) != 0)
			return -1;
	} else if (ds_streq(key, "metrics")) {
		if (set_bool(value, &config->metrics, key, error, error_size) != 0)
			return -1;
	} else if (ds_streq(key, "notify")) {
		if (set_bool(value, &config->notify, key, error, error_size) != 0)
			return -1;
	} else if (ds_streq(key, "dry_run")) {
		if (set_bool(value, &config->dry_run, key, error, error_size) != 0)
			return -1;
	} else {
		SET_ERROR("unknown configuration key: '%s'", key);
		return -1;
	}
	return 0;
}

static int validate_ratio(const char *name, double value, double low,
			  double high, char *error, size_t error_size)
{
	if (value < low || value > high) {
		SET_ERROR("%s must be between %.2f and %.2f", name, low, high);
		return -1;
	}
	return 0;
}

int ds_config_validate(const struct ds_config *config, char *error,
		       size_t error_size)
{
	if (!ds_path_is_absolute_safe(config->swap_dir)) {
		SET_ERROR("swap_dir must be an absolute path without whitespace");
		return -1;
	}
	if (!ds_path_is_absolute_safe(config->run_dir)) {
		SET_ERROR("run_dir must be an absolute path without whitespace");
		return -1;
	}
	if (strcmp(config->swap_dir, "/") == 0 ||
	    strcmp(config->run_dir, "/") == 0) {
		SET_ERROR("swap_dir and run_dir must not be the filesystem root");
		return -1;
	}
	if (!ds_path_is_absolute_safe(config->metrics_path)) {
		SET_ERROR("metrics_path must be an absolute path");
		return -1;
	}
	if (strstr(config->swap_dir, "/../") != NULL ||
	    strstr(config->swap_dir, "/./") != NULL) {
		SET_ERROR("swap_dir must not contain '.' or '..' components");
		return -1;
	}
	if (config->interval_ms < 1000 || config->interval_ms > 3600000) {
		SET_ERROR("interval must be between 1s and 1h");
		return -1;
	}
	if (config->min_file < 4 * DS_MIB) {
		SET_ERROR("min_file must be at least 4 MiB");
		return -1;
	}
	if (config->max_file < config->min_file) {
		SET_ERROR("max_file must be greater than or equal to min_file");
		return -1;
	}
	if (config->max_files == 0 || config->max_files > 32) {
		SET_ERROR("max_files must be between 1 and 32");
		return -1;
	}
	if (config->min_swap > 0 && config->max_swap > 0 &&
	    config->min_swap > config->max_swap) {
		SET_ERROR("min_swap must be <= max_swap");
		return -1;
	}
	if (config->max_swap > 0 && config->max_swap < config->min_file) {
		SET_ERROR("max_swap must be at least min_file");
		return -1;
	}
	if (validate_ratio("max_swap_ratio", config->max_swap_ratio, 0.05, 64.0,
			   error, error_size) != 0)
		return -1;
	if (validate_ratio("grow_threshold", config->grow_threshold, 0.0, 1.0,
			   error, error_size) != 0)
		return -1;
	if (validate_ratio("shrink_threshold", config->shrink_threshold, 0.0,
			   1.0, error, error_size) != 0)
		return -1;
	if (config->shrink_threshold > config->grow_threshold) {
		SET_ERROR("shrink_threshold must be <= grow_threshold");
		return -1;
	}
	if (validate_ratio("low_watermark", config->low_watermark, 0.01, 0.90,
			   error, error_size) != 0)
		return -1;
	if (validate_ratio("psi_some_high", config->psi_some_high, 0.0, 99.0,
			   error, error_size) != 0)
		return -1;
	if (validate_ratio("psi_full_high", config->psi_full_high, 0.0, 100.0,
			   error, error_size) != 0)
		return -1;
	if (validate_ratio("psi_full_critical", config->psi_full_critical, 0.0,
			   100.0, error, error_size) != 0)
		return -1;
	if (config->psi_full_critical < config->psi_full_high) {
		SET_ERROR("psi_full_critical must be >= psi_full_high");
		return -1;
	}
	if (validate_ratio("pswpout_high", config->pswpout_high_mib, 0.01,
			   65536.0, error, error_size) != 0)
		return -1;
	if (validate_ratio("io_caution", config->io_caution, 0.0, 100.0, error,
			   error_size) != 0)
		return -1;
	if (config->grow_cooldown_ms > 3600000 ||
	    config->shrink_cooldown_ms > 86400000 ||
	    config->settle_ms > 86400000) {
		SET_ERROR("cooldown or settle time is too large");
		return -1;
	}
	if (config->lookahead_ms > 3600000) {
		SET_ERROR("lookahead must be at most 1h");
		return -1;
	}
	if (validate_ratio("ewma_alpha", config->ewma_alpha, 0.01, 1.0, error,
			   error_size) != 0)
		return -1;
	if (validate_ratio("growth_factor", config->growth_factor, 1.0, 16.0,
			   error, error_size) != 0)
		return -1;
	if (validate_ratio("disk_reserve_percent",
			   config->disk_reserve_percent, 0.0, 50.0, error,
			   error_size) != 0)
		return -1;
	if (config->spare_files > config->max_files) {
		SET_ERROR("spare_files must be <= max_files");
		return -1;
	}
	if (config->spare_ttl_ms > 30ULL * 86400000ULL) {
		SET_ERROR("spare_ttl must be at most 30 days");
		return -1;
	}
	if (validate_ratio("max_swapoff_used_ratio",
			   config->max_swapoff_used_ratio, 0.0, 1.0, error,
			   error_size) != 0)
		return -1;
	if (config->priority < 0 || config->priority > 32767) {
		SET_ERROR("priority must be between 0 and 32767");
		return -1;
	}
	return 0;
}

int ds_config_load(struct ds_config *config, const char *path, bool required,
		   char *error, size_t error_size)
{
	FILE *file;
	char *line = NULL;
	size_t capacity = 0;
	ssize_t length;
	unsigned line_number = 0;
	int result = 0;

	ds_config_defaults(config);
	file = fopen(path, "r");
	if (file == NULL) {
		if (errno == ENOENT && !required)
			return 0;
		SET_ERROR("cannot open %s: %s", path, strerror(errno));
		return -1;
	}

	while ((length = getline(&line, &capacity, file)) >= 0) {
		char *text;
		char *value;
		char *separator;
		(void)length;
		line_number++;

		text = ds_trim(line);
		if (*text == '\0' || *text == '#')
			continue;
		{
			char *comment = strchr(text, '#');
			if (comment != NULL &&
			    (comment == text || isspace((unsigned char)comment[-1])))
				*comment = '\0';
		}
		text = ds_trim(text);
		if (*text == '\0')
			continue;

		separator = strchr(text, '=');
		if (separator != NULL) {
			*separator = '\0';
			value = ds_trim(separator + 1);
		} else {
			separator = text;
			while (*separator != '\0' &&
			       !isspace((unsigned char)*separator))
				separator++;
			if (*separator == '\0') {
				SET_ERROR("%s:%u: missing value", path,
					  line_number);
				result = -1;
				break;
			}
			*separator = '\0';
			value = ds_trim(separator + 1);
		}
		text = ds_trim(text);
		if (*text == '\0' || *value == '\0') {
			SET_ERROR("%s:%u: empty key or value", path, line_number);
			result = -1;
			break;
		}
		{
			char detail[256];
			if (ds_config_set(config, text, value, detail,
					  sizeof(detail)) != 0) {
				SET_ERROR("%s:%u: %s", path, line_number, detail);
				result = -1;
				break;
			}
		}
	}
	if (ferror(file) != 0 && result == 0) {
		SET_ERROR("error reading %s: %s", path, strerror(errno));
		result = -1;
	}
	free(line);
	fclose(file);
	if (result != 0)
		return -1;
	if (ds_config_validate(config, error, error_size) != 0)
		return -1;
	return 0;
}

uint64_t ds_config_resolved_max_swap(const struct ds_config *config,
				     uint64_t mem_total)
{
	long double automatic;
	uint64_t result;

	if (config->max_swap != 0)
		return config->max_swap;
	automatic = (long double)mem_total * (long double)config->max_swap_ratio;
	if (automatic >= (long double)UINT64_MAX)
		result = UINT64_MAX;
	else
		result = (uint64_t)automatic;
	if (result < config->min_swap)
		result = config->min_swap;
	if (result < config->min_file)
		result = config->min_file;
	return result;
}