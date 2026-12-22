/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_LOG_H
#define DYNSWAP_LOG_H

#include <stdbool.h>

typedef enum {
	DS_LOG_ERROR = 0,
	DS_LOG_WARN = 1,
	DS_LOG_INFO = 2,
	DS_LOG_DEBUG = 3,
	DS_LOG_TRACE = 4
} ds_log_level;

void ds_log_init(ds_log_level level, bool color);
void ds_log_set_level(ds_log_level level);
ds_log_level ds_log_level_from_string(const char *text, bool *ok);

void ds_log(ds_log_level level, const char *format, ...)
	__attribute__((format(printf, 2, 3)));
void ds_log_errno(ds_log_level level, int error, const char *format, ...)
	__attribute__((format(printf, 3, 4)));

#define ds_error(...) ds_log(DS_LOG_ERROR, __VA_ARGS__)
#define ds_warn(...) ds_log(DS_LOG_WARN, __VA_ARGS__)
#define ds_info(...) ds_log(DS_LOG_INFO, __VA_ARGS__)
#define ds_debug(...) ds_log(DS_LOG_DEBUG, __VA_ARGS__)
#define ds_trace(...) ds_log(DS_LOG_TRACE, __VA_ARGS__)

#define ds_error_errno(err, ...) ds_log_errno(DS_LOG_ERROR, (err), __VA_ARGS__)
#define ds_warn_errno(err, ...) ds_log_errno(DS_LOG_WARN, (err), __VA_ARGS__)
#define ds_info_errno(err, ...) ds_log_errno(DS_LOG_INFO, (err), __VA_ARGS__)
#define ds_debug_errno(err, ...) ds_log_errno(DS_LOG_DEBUG, (err), __VA_ARGS__)

#endif /* DYNSWAP_LOG_H */