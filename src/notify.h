/* SPDX-License-Identifier: MIT */
#ifndef DYNSWAP_NOTIFY_H
#define DYNSWAP_NOTIFY_H

#include <stdbool.h>

void ds_notify_init(bool enabled);
bool ds_notify_available(void);
void ds_notify_ready(const char *status);
void ds_notify_status(const char *status);
void ds_notify_stopping(void);

#endif /* DYNSWAP_NOTIFY_H */