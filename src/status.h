/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_STATUS_H
#define DYNSWAP_STATUS_H

#include "config.h"

#include <stdbool.h>

int ds_status_print(const struct ds_config *config, bool json, bool verbose);
int ds_plan_print(const struct ds_config *config, bool json);
int ds_files_print(const struct ds_config *config, bool json);
int ds_check_print(const struct ds_config *config, const char *config_path,
		   bool json);
int ds_cleanup(const struct ds_config *config, bool force);
int ds_reload(const struct ds_config *config);

#endif /* DYNSWAP_STATUS_H */