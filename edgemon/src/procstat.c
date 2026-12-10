// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L

#include "procstat.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *open_proc(const char *procdir, const char *name)
{
    char path[512];
    int n = snprintf(path, sizeof path, "%s/%s", procdir, name);
    if (n < 0 || (size_t)n >= sizeof path) {
        errno = ENAMETOOLONG;
        return NULL;
    }
    return fopen(path, "re");
}

/* Parses "Key:   1234 kB" lines; returns 1 and stores the value if the line has this key. */
static int match_kb(const char *line, const char *key, uint64_t *value)
{
    size_t len = strlen(key);
    if (strncmp(line, key, len) != 0 || line[len] != ':')
        return 0;
    char *end;
    errno = 0;
    unsigned long long v = strtoull(line + len + 1, &end, 10);
    if (errno != 0 || end == line + len + 1)
        return 0;
    *value = (uint64_t)v;
    return 1;
}

int ps_read_meminfo(const char *procdir, struct mem_info *out)
{
    FILE *f = open_proc(procdir, "meminfo");
    if (!f)
        return -1;

    uint64_t total = 0, avail = 0, free_kb = 0, buffers = 0, cached = 0;
    int have_total = 0, have_avail = 0, have_free = 0;
    char line[256];

    while (fgets(line, sizeof line, f)) {
        if (match_kb(line, "MemTotal", &total))
            have_total = 1;
        else if (match_kb(line, "MemAvailable", &avail))
            have_avail = 1;
        else if (match_kb(line, "MemFree", &free_kb))
            have_free = 1;
        else
            (void)(match_kb(line, "Buffers", &buffers) || match_kb(line, "Cached", &cached));
    }
    fclose(f);

    if (!have_total || total == 0) {
        errno = EINVAL;
        return -1;
    }
    if (!have_avail) {
        /* Kernels before 3.14 have no MemAvailable: use the classic estimate. */
        if (!have_free) {
            errno = EINVAL;
            return -1;
        }
        avail = free_kb + buffers + cached;
    }
    if (avail > total)
        avail = total;

    out->total_kb = total;
    out->available_kb = avail;
    return 0;
}

int ps_read_cpu(const char *procdir, struct cpu_times *out)
{
    FILE *f = open_proc(procdir, "stat");
    if (!f)
        return -1;

    char line[512];
    int ok = 0;
    /* The first line is the aggregate: "cpu  user nice system idle iowait irq softirq steal ..." */
    if (fgets(line, sizeof line, f) && strncmp(line, "cpu ", 4) == 0) {
        uint64_t v[8] = {0};
        int n = sscanf(line + 4, "%" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64
                                 " %" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64,
                       &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
        if (n >= 4) {
            uint64_t idle = v[3] + v[4]; /* idle + iowait */
            uint64_t total = 0;
            for (int i = 0; i < n; i++)
                total += v[i];
            out->total = total;
            out->busy = total - idle;
            ok = 1;
        }
    }
    fclose(f);
    if (!ok) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int ps_read_loadavg(const char *procdir, double load[3])
{
    FILE *f = open_proc(procdir, "loadavg");
    if (!f)
        return -1;
    int n = fscanf(f, "%lf %lf %lf", &load[0], &load[1], &load[2]);
    fclose(f);
    if (n != 3) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int ps_read_uptime(const char *procdir, double *seconds)
{
    FILE *f = open_proc(procdir, "uptime");
    if (!f)
        return -1;
    int n = fscanf(f, "%lf", seconds);
    fclose(f);
    if (n != 1 || *seconds < 0) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

double ps_mem_used_percent(const struct mem_info *m)
{
    if (m->total_kb == 0)
        return 0.0;
    return 100.0 * (double)(m->total_kb - m->available_kb) / (double)m->total_kb;
}

double ps_cpu_percent(const struct cpu_times *prev, const struct cpu_times *cur)
{
    if (cur->total <= prev->total || cur->busy < prev->busy)
        return 0.0;
    double pct = 100.0 * (double)(cur->busy - prev->busy) / (double)(cur->total - prev->total);
    return pct > 100.0 ? 100.0 : pct;
}
