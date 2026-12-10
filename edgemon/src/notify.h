/* SPDX-License-Identifier: MIT */
/*
 * notify - minimal client for the systemd notification protocol
 * (sd_notify(3)), without linking against libsystemd.
 */
#ifndef EDGEMON_NOTIFY_H
#define EDGEMON_NOTIFY_H

#include <stdint.h>

/* Sends msg (e.g. "READY=1") to $NOTIFY_SOCKET.
 * Returns 1 if sent, 0 if not running under a notify-aware manager, -1 on error. */
int notify_send(const char *msg);

/* Watchdog interval from $WATCHDOG_USEC (checking $WATCHDOG_PID), or 0 if disabled. */
uint64_t notify_watchdog_usec(void);

#endif
