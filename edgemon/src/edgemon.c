// SPDX-License-Identifier: MIT
/*
 * edgemon - lightweight system health monitor for embedded Linux.
 *
 * Samples CPU usage, memory, load average and uptime from /proc at a fixed
 * interval and prints one line per sample. Under systemd it uses the
 * notification protocol (READY/STATUS/WATCHDOG/STOPPING) and journald log
 * levels, so `systemctl status edgemon` shows the latest sample and the
 * service is restarted if the main loop ever hangs.
 */
#define _GNU_SOURCE

#include "notify.h"
#include "procstat.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#ifndef EDGEMON_VERSION
#define EDGEMON_VERSION "1.0.0"
#endif

#define CPU_PRIME_MS 250 /* gap between the two /proc/stat reads of the first sample */

/* syslog priorities, as understood by journald on a service's stdout */
enum { LVL_ERR = 3, LVL_WARNING = 4, LVL_INFO = 6 };

struct options {
    long interval_s;
    long count;          /* samples to take; 0 = run until stopped */
    double cpu_warn;     /* percent */
    double mem_warn;     /* percent */
    const char *procdir;
};

static volatile sig_atomic_t stop_requested;
static int to_journal;

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

/* True if stdout is the journal stream systemd connected us to (see systemd.exec(5)). */
static int stdout_is_journal(void)
{
    const char *js = getenv("JOURNAL_STREAM");
    unsigned long long dev, ino;
    struct stat st;
    if (!js || sscanf(js, "%llu:%llu", &dev, &ino) != 2 || fstat(STDOUT_FILENO, &st) != 0)
        return 0;
    return (unsigned long long)st.st_dev == dev && (unsigned long long)st.st_ino == ino;
}

static void emit(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void emit(int level, const char *fmt, ...)
{
    va_list ap;
    FILE *out = (level <= LVL_ERR && !to_journal) ? stderr : stdout;
    if (to_journal)
        fprintf(out, "<%d>", level);
    else if (level == LVL_WARNING)
        fputs("WARNING: ", out);
    va_start(ap, fmt);
    vfprintf(out, fmt, ap);
    va_end(ap);
    fputc('\n', out);
    fflush(out);
}

/* Sleeps up to ms milliseconds; returns early when a signal sets stop_requested. */
static void sleep_ms(long ms)
{
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    while (!stop_requested && nanosleep(&ts, &ts) != 0 && errno == EINTR)
        ;
}

/* Waits interval_ms, pinging the systemd watchdog at least twice per watchdog period. */
static void wait_interval(long interval_ms, long wd_tick_ms)
{
    long left = interval_ms;
    while (left > 0 && !stop_requested) {
        long step = (wd_tick_ms > 0 && wd_tick_ms < left) ? wd_tick_ms : left;
        sleep_ms(step);
        left -= step;
        if (wd_tick_ms > 0)
            notify_send("WATCHDOG=1");
    }
}

/* Takes one sample and prints it. Returns 0 on success, -1 if /proc could not be read. */
static int sample(const struct options *o, struct cpu_times *prev_cpu)
{
    struct mem_info mem;
    struct cpu_times cpu;
    double load[3], uptime;

    if (ps_read_cpu(o->procdir, &cpu) != 0 || ps_read_meminfo(o->procdir, &mem) != 0 ||
        ps_read_loadavg(o->procdir, load) != 0 || ps_read_uptime(o->procdir, &uptime) != 0) {
        emit(LVL_ERR, "failed to read %s: %s", o->procdir, strerror(errno));
        return -1;
    }

    double cpu_pct = ps_cpu_percent(prev_cpu, &cpu);
    double mem_pct = ps_mem_used_percent(&mem);
    *prev_cpu = cpu;

    char line[256];
    snprintf(line, sizeof line,
             "cpu=%.1f%% mem=%lluMiB/%lluMiB (%.1f%%) load=%.2f,%.2f,%.2f uptime=%.0fs",
             cpu_pct, (unsigned long long)((mem.total_kb - mem.available_kb) / 1024),
             (unsigned long long)(mem.total_kb / 1024), mem_pct, load[0], load[1], load[2],
             uptime);

    int warn = cpu_pct >= o->cpu_warn || mem_pct >= o->mem_warn;
    emit(warn ? LVL_WARNING : LVL_INFO, "%s%s", line,
         warn ? (cpu_pct >= o->cpu_warn && mem_pct >= o->mem_warn ? " [cpu+mem high]"
                 : cpu_pct >= o->cpu_warn                         ? " [cpu high]"
                                                                  : " [mem high]")
              : "");

    char status[300];
    snprintf(status, sizeof status, "STATUS=%s", line);
    notify_send(status);
    return 0;
}

static void usage(FILE *out, const char *prog)
{
    fprintf(out,
            "usage: %s [options]\n"
            "  -i SEC   sample interval in seconds, 1..3600 (default 10)\n"
            "  -n N     take N samples, then exit (default: run until stopped)\n"
            "  -1       same as -n 1\n"
            "  -c PCT   warn when CPU usage >= PCT (default 90)\n"
            "  -m PCT   warn when memory usage >= PCT (default 90)\n"
            "  -P DIR   read proc files from DIR instead of /proc (testing)\n"
            "  -V       print version and exit\n"
            "  -h       show this help\n",
            prog);
}

static int parse_long(const char *s, long min, long max, long *out)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < min || v > max)
        return -1;
    *out = v;
    return 0;
}

static int parse_pct(const char *s, double *out)
{
    char *end;
    errno = 0;
    double v = strtod(s, &end);
    if (errno != 0 || end == s || *end != '\0' || !(v > 0.0 && v <= 100.0))
        return -1;
    *out = v;
    return 0;
}

int main(int argc, char **argv)
{
    struct options o = {10, 0, 90.0, 90.0, "/proc"};
    int opt;

    while ((opt = getopt(argc, argv, "i:n:1c:m:P:Vh")) != -1) {
        switch (opt) {
        case 'i':
            if (parse_long(optarg, 1, 3600, &o.interval_s) != 0) {
                fprintf(stderr, "edgemon: -i must be 1..3600 seconds\n");
                return EXIT_FAILURE;
            }
            break;
        case 'n':
            if (parse_long(optarg, 1, 1000000, &o.count) != 0) {
                fprintf(stderr, "edgemon: -n must be a positive number\n");
                return EXIT_FAILURE;
            }
            break;
        case '1':
            o.count = 1;
            break;
        case 'c':
        case 'm':
            if (parse_pct(optarg, opt == 'c' ? &o.cpu_warn : &o.mem_warn) != 0) {
                fprintf(stderr, "edgemon: -%c must be a percentage in (0, 100]\n", opt);
                return EXIT_FAILURE;
            }
            break;
        case 'P':
            o.procdir = optarg;
            break;
        case 'V':
            printf("edgemon %s\n", EDGEMON_VERSION);
            return EXIT_SUCCESS;
        case 'h':
            usage(stdout, argv[0]);
            return EXIT_SUCCESS;
        default:
            usage(stderr, argv[0]);
            return EXIT_FAILURE;
        }
    }
    if (optind < argc) {
        fprintf(stderr, "edgemon: unexpected argument '%s'\n", argv[optind]);
        return EXIT_FAILURE;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal; /* no SA_RESTART: a signal ends the current sleep at once */
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    to_journal = stdout_is_journal();

    uint64_t wd_usec = notify_watchdog_usec();
    long wd_tick_ms = wd_usec ? (long)(wd_usec / 2000) : 0; /* ping at half the timeout */
    if (wd_usec && wd_tick_ms < 1)
        wd_tick_ms = 1;

    struct utsname u;
    if (uname(&u) == 0)
        emit(LVL_INFO, "edgemon %s started on %s %s (%s), interval %lds%s", EDGEMON_VERSION,
             u.sysname, u.release, u.machine, o.interval_s, wd_usec ? ", watchdog on" : "");

    struct cpu_times prev_cpu = {0, 0};
    if (ps_read_cpu(o.procdir, &prev_cpu) != 0) {
        emit(LVL_ERR, "cannot read %s/stat: %s", o.procdir, strerror(errno));
        notify_send("STATUS=cannot read /proc");
        return 2;
    }
    sleep_ms(CPU_PRIME_MS);

    int failures = 0, ready_sent = 0;
    for (long taken = 0; !stop_requested;) {
        if (sample(&o, &prev_cpu) != 0)
            failures++;
        if (!ready_sent) {
            notify_send("READY=1");
            ready_sent = 1;
        }
        if (o.count && ++taken >= o.count)
            break;
        wait_interval(o.interval_s * 1000L, wd_tick_ms);
    }

    notify_send("STOPPING=1");
    if (o.count == 0)
        emit(LVL_INFO, "edgemon stopping");
    return failures ? 2 : EXIT_SUCCESS;
}
