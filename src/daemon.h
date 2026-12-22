/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_DAEMON_H
#define DYNSWAP_DAEMON_H

#include "config.h"

int ds_daemon_run(struct ds_config *config, const char *config_path);

#endif /* DYNSWAP_DAEMON_H */