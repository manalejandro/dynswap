/* SPDX-License-Identifier: MIT */
#include "log.h"

#include "common.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static ds_log_level threshold = DS_LOG_INFO;
static bool use_color;

static const char *level_name(ds_log_level level)
{
	switch (level) {
	case DS_LOG_ERROR:
		return "error";
	case DS_LOG_WARN:
		return "warn";
	case DS_LOG_INFO:
		return "info";
	case DS_LOG_DEBUG:
		return "debug";
	case DS_LOG_TRACE:
		return "trace";
	}
	return "?";
}

static const char *level_color(ds_log_level level)
{
	switch (level) {
	case DS_LOG_ERROR:
		return "\033[1;31m";
	case DS_LOG_WARN:
		return "\033[1;33m";
	case DS_LOG_INFO:
		return "\033[1;32m";
	case DS_LOG_DEBUG:
		return "\033[1;36m";
	case DS_LOG_TRACE:
		return "\033[2m";
	}
	return "";
}

void ds_log_init(ds_log_level level, bool color)
{
	threshold = level;
	use_color = color && isatty(STDERR_FILENO);
}

void ds_log_set_level(ds_log_level level)
{
	threshold = level;
}

ds_log_level ds_log_level_from_string(const char *text, bool *ok)
{
	*ok = true;
	if (text == NULL || ds_streq(text, "info"))
		return DS_LOG_INFO;
	if (ds_streq(text, "error"))
		return DS_LOG_ERROR;
	if (ds_streq(text, "warn") || ds_streq(text, "warning"))
		return DS_LOG_WARN;
	if (ds_streq(text, "debug"))
		return DS_LOG_DEBUG;
	if (ds_streq(text, "trace"))
		return DS_LOG_TRACE;
	*ok = false;
	return DS_LOG_INFO;
}

static void log_prefix(ds_log_level level)
{
	struct timespec ts;
	struct tm tm;
	char stamp[32];

	clock_gettime(CLOCK_REALTIME, &ts);
	if (localtime_r(&ts.tv_sec, &tm) == NULL ||
	    strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &tm) == 0) {
		memcpy(stamp, "?", 2);
	}

	if (use_color)
		fprintf(stderr, "%s%s.%03ld %-5s\033[0m ",
			level_color(level), stamp, ts.tv_nsec / 1000000L,
			level_name(level));
	else
		fprintf(stderr, "%s.%03ld %-5s ",
			stamp, ts.tv_nsec / 1000000L, level_name(level));
}

static void vlog_message(ds_log_level level, int error, const char *format,
			 va_list args)
{
	if (level > threshold)
		return;

	flockfile(stderr);
	log_prefix(level);
	vfprintf(stderr, format, args);
	if (error != 0)
		fprintf(stderr, ": %s", strerror(error));
	fputc('\n', stderr);
	funlockfile(stderr);
}

void ds_log(ds_log_level level, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	vlog_message(level, 0, format, args);
	va_end(args);
}

void ds_log_errno(ds_log_level level, int error, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	vlog_message(level, error, format, args);
	va_end(args);
}