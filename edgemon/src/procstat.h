/* SPDX-License-Identifier: MIT */
/*
 * procstat - parsers for the few /proc files edgemon needs.
 *
 * Every reader takes the directory that holds the files ("/proc" on a real
 * system) so the parsers can be tested against fixture directories.
 * All readers return 0 on success and -1 on failure (errno is set).
 */
#ifndef EDGEMON_PROCSTAT_H
#define EDGEMON_PROCSTAT_H

#include <stdint.h>

struct mem_info {
    uint64_t total_kb;
    uint64_t available_kb;
};

/* Aggregate "cpu" line of /proc/stat, in USER_HZ ticks. */
struct cpu_times {
    uint64_t busy;
    uint64_t total;
};

int ps_read_meminfo(const char *procdir, struct mem_info *out);
int ps_read_cpu(const char *procdir, struct cpu_times *out);
int ps_read_loadavg(const char *procdir, double load[3]);
int ps_read_uptime(const char *procdir, double *seconds);

/* Used memory in percent (0..100); 0 when total is 0. */
double ps_mem_used_percent(const struct mem_info *m);

/* CPU busy percent between two samples (0..100); 0 when no time passed
 * or the counters went backwards (e.g. CPU hot-unplug). */
double ps_cpu_percent(const struct cpu_times *prev, const struct cpu_times *cur);

#endif
