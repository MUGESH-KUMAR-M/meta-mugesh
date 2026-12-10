// SPDX-License-Identifier: MIT
/*
 * Unit tests for the /proc parsers. Run from the tests/ directory (fixtures are
 * looked up relative to it). Prints one "PASS: name" / "FAIL: name" line per
 * test, the format Yocto ptest expects, and exits non-zero on any failure.
 */
#define _POSIX_C_SOURCE 200809L

#include "procstat.h"

#include <math.h>
#include <stdio.h>

static int failures;

#define CHECK(name, cond)                                                     \
    do {                                                                      \
        if (cond) {                                                           \
            printf("PASS: %s\n", name);                                       \
        } else {                                                              \
            printf("FAIL: %s (%s:%d: %s)\n", name, __FILE__, __LINE__, #cond); \
            failures++;                                                       \
        }                                                                     \
    } while (0)

static int near(double a, double b)
{
    return fabs(a - b) < 1e-6;
}

static void test_meminfo(void)
{
    struct mem_info m;

    CHECK("meminfo_normal_reads", ps_read_meminfo("fixtures/normal", &m) == 0);
    CHECK("meminfo_normal_total", m.total_kb == 1048576);
    CHECK("meminfo_normal_available", m.available_kb == 786432);
    CHECK("meminfo_normal_percent", near(ps_mem_used_percent(&m), 25.0));

    CHECK("meminfo_legacy_reads", ps_read_meminfo("fixtures/legacy", &m) == 0);
    CHECK("meminfo_legacy_fallback_estimate", m.available_kb == 524288 + 32768 + 196608);

    CHECK("meminfo_highmem_reads", ps_read_meminfo("fixtures/highmem", &m) == 0);
    CHECK("meminfo_highmem_percent", fabs(ps_mem_used_percent(&m) - 95.0) < 0.01);

    CHECK("meminfo_broken_rejected", ps_read_meminfo("fixtures/broken", &m) == -1);
    CHECK("meminfo_missing_dir_rejected", ps_read_meminfo("fixtures/does-not-exist", &m) == -1);

    struct mem_info zero = {0, 0};
    CHECK("meminfo_zero_total_percent", near(ps_mem_used_percent(&zero), 0.0));
}

static void test_cpu(void)
{
    struct cpu_times t;

    CHECK("cpu_normal_reads", ps_read_cpu("fixtures/normal", &t) == 0);
    /* user 1000 + system 500 busy; idle 8000 + iowait 500 */
    CHECK("cpu_normal_total", t.total == 10000);
    CHECK("cpu_normal_busy", t.busy == 1500);
    CHECK("cpu_broken_rejected", ps_read_cpu("fixtures/broken", &t) == -1);

    struct cpu_times a = {1500, 10000}, b = {1750, 10500};
    CHECK("cpu_percent_delta", near(ps_cpu_percent(&a, &b), 50.0));
    CHECK("cpu_percent_no_time_passed", near(ps_cpu_percent(&a, &a), 0.0));

    struct cpu_times backwards = {1000, 9000};
    CHECK("cpu_percent_counters_backwards", near(ps_cpu_percent(&a, &backwards), 0.0));

    struct cpu_times all_busy = {2500, 11000};
    CHECK("cpu_percent_fully_busy", near(ps_cpu_percent(&a, &all_busy), 100.0));
}

static void test_loadavg_uptime(void)
{
    double load[3], up;

    CHECK("loadavg_normal_reads", ps_read_loadavg("fixtures/normal", load) == 0);
    CHECK("loadavg_normal_values", near(load[0], 0.15) && near(load[1], 0.10) && near(load[2], 0.05));
    CHECK("loadavg_broken_rejected", ps_read_loadavg("fixtures/broken", load) == -1);

    CHECK("uptime_normal_reads", ps_read_uptime("fixtures/normal", &up) == 0);
    CHECK("uptime_normal_value", near(up, 3600.5));
    CHECK("uptime_negative_rejected", ps_read_uptime("fixtures/broken", &up) == -1);
}

int main(void)
{
    test_meminfo();
    test_cpu();
    test_loadavg_uptime();
    return failures ? 1 : 0;
}
