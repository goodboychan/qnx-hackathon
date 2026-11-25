/*
 * rt_loop: periodic real-time loop latency benchmark.
 *
 * The same source builds for QNX 8.0 (qcc -Vgcc_ntoaarch64le) and Linux (gcc).
 * Each iteration sleeps until an absolute deadline on CLOCK_MONOTONIC, then
 * records the wake-up latency (actual wake time - deadline). This is the
 * metric cyclictest reports, so QNX and Linux results are directly comparable.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#define _GNU_SOURCE
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#ifdef __QNX__
#include <sys/neutrino.h>
#include <sys/syspage.h>
#define OS_NAME "QNX"
#else
#include <sys/utsname.h>
#define OS_NAME "Linux"
#endif

#define NSEC_PER_SEC 1000000000LL
#define HIST_BUCKETS 10000 /* 1 us buckets, 0..9999 us; larger goes to overflow */

struct config {
    long period_us;   /* loop period */
    long duration_s;  /* run time */
    int priority;     /* SCHED_FIFO priority, 0 = keep default policy */
    int cpu;          /* CPU to pin to, -1 = no pinning */
    long work_us;     /* busy work per iteration, emulates a control step */
    long tick_us;     /* QNX only: system clock period to request, 0 = keep */
    int precise;      /* QNX only: high-resolution timer sleeps instead of tick-aligned ones */
    const char *hist_path; /* optional histogram CSV output */
};

static volatile sig_atomic_t stop_requested;

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static int64_t ts_to_ns(const struct timespec *ts)
{
    return (int64_t)ts->tv_sec * NSEC_PER_SEC + ts->tv_nsec;
}

static struct timespec ns_to_ts(int64_t ns)
{
    struct timespec ts = { .tv_sec = ns / NSEC_PER_SEC, .tv_nsec = ns % NSEC_PER_SEC };
    return ts;
}

static int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts_to_ns(&ts);
}

static void busy_work(long us)
{
    if (us <= 0)
        return;
    int64_t end = now_ns() + (int64_t)us * 1000;
    volatile uint64_t acc = 0;
    while (now_ns() < end)
        acc += 1;
}

static int pin_to_cpu(int cpu)
{
#ifdef __QNX__
    unsigned runmask = 1u << cpu;
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)runmask) == -1)
        return errno;
    return 0;
#else
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set);
#endif
}

static void print_platform(const struct config *cfg)
{
#ifdef __QNX__
    struct _clockperiod cp;
    if (cfg->tick_us > 0) {
        struct _clockperiod want = { .nsec = (unsigned long)cfg->tick_us * 1000, .fract = 0 };
        if (ClockPeriod(CLOCK_REALTIME, &want, NULL, 0) == -1)
            fprintf(stderr, "warning: ClockPeriod(%ld us) failed: %s\n", cfg->tick_us, strerror(errno));
    }
    if (ClockPeriod(CLOCK_REALTIME, NULL, &cp, 0) == 0)
        printf("# os=%s cpus=%d clock_period_ns=%lu\n", OS_NAME, _syspage_ptr->num_cpu, (unsigned long)cp.nsec);
    else
        printf("# os=%s\n", OS_NAME);
#else
    struct utsname u;
    struct timespec res;
    uname(&u);
    clock_getres(CLOCK_MONOTONIC, &res);
    printf("# os=%s kernel=%s cpus=%ld clock_res_ns=%ld\n", OS_NAME, u.release,
           sysconf(_SC_NPROCESSORS_ONLN), res.tv_nsec);
    (void)cfg;
#endif
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [-p period_us] [-d seconds] [-P prio] [-c cpu] [-w work_us]"
#ifdef __QNX__
            " [-t tick_us] [-x]"
#endif
            " [-H hist.csv]\n"
            "  -p  loop period in microseconds (default 1000)\n"
            "  -d  run time in seconds (default 60)\n"
            "  -P  SCHED_FIFO priority, 0 = default policy (default 80)\n"
            "  -c  pin to this CPU (default: no pinning)\n"
            "  -w  busy work per iteration in microseconds (default 0)\n"
#ifdef __QNX__
            "  -t  request system clock period in microseconds (default: keep)\n"
            "  -x  sleep on a high-resolution timer (TIMER_TOLERANCE < tick) instead of the tick-aligned clock_nanosleep(); needs root\n"
#endif
            "  -H  write the latency histogram (1 us buckets) as CSV\n",
            prog);
}

static int parse_args(int argc, char **argv, struct config *cfg)
{
    int opt;
    while ((opt = getopt(argc, argv, "p:d:P:c:w:t:H:xh")) != -1) {
        switch (opt) {
        case 'p': cfg->period_us = atol(optarg); break;
        case 'd': cfg->duration_s = atol(optarg); break;
        case 'P': cfg->priority = atoi(optarg); break;
        case 'c': cfg->cpu = atoi(optarg); break;
        case 'w': cfg->work_us = atol(optarg); break;
        case 't': cfg->tick_us = atol(optarg); break;
        case 'H': cfg->hist_path = optarg; break;
        case 'x': cfg->precise = 1; break;
        default: usage(argv[0]); return -1;
        }
    }
    if (cfg->period_us <= 0 || cfg->duration_s <= 0 || cfg->work_us >= cfg->period_us) {
        fprintf(stderr, "error: need period > 0, duration > 0 and work < period\n");
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    struct config cfg = { .period_us = 1000, .duration_s = 60, .priority = 80, .cpu = -1 };
    if (parse_args(argc, argv, &cfg) != 0)
        return 2;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    print_platform(&cfg);

    if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0)
        fprintf(stderr, "warning: mlockall failed: %s\n", strerror(errno));

    if (cfg.priority > 0) {
        struct sched_param sp = { .sched_priority = cfg.priority };
        int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
        if (rc != 0)
            fprintf(stderr, "warning: SCHED_FIFO %d failed: %s (run as root)\n", cfg.priority, strerror(rc));
    }

    if (cfg.cpu >= 0) {
        int rc = pin_to_cpu(cfg.cpu);
        if (rc != 0)
            fprintf(stderr, "warning: pinning to CPU %d failed: %s\n", cfg.cpu, strerror(rc));
    }

    uint64_t *hist = calloc(HIST_BUCKETS, sizeof(*hist));
    if (!hist) {
        perror("calloc");
        return 1;
    }

    const int64_t period_ns = cfg.period_us * 1000;
    const int64_t iterations = cfg.duration_s * 1000000 / cfg.period_us;
    int64_t min_ns = INT64_MAX, max_ns = 0, sum_ns = 0, overflow = 0, overruns = 0, count = 0;

#ifdef __QNX__
    /*
     * QNX 8.0 aligns ordinary timer expiry, including clock_nanosleep(), to the
     * 1 ms tick. With -x, sleep on a high-resolution timer (HRT) instead: give a
     * POSIX timer a tolerance below the tick with timer_settime(TIMER_TOLERANCE)
     * *before* arming it (QNX SDP 8.0 Programmer's Guide, "Tolerant and
     * high-resolution timers"). Needs PROCMGR_AID_HIGH_RESOLUTION_TIMER (root has it).
     * TIMER_PRECISE is documented as a no-op in 8.0 and is not used.
     */
    timer_t precise_timer;
    sigset_t precise_set;
    if (cfg.precise) {
        struct sigevent ev;
        sigemptyset(&precise_set);
        sigaddset(&precise_set, SIGRTMIN);
        pthread_sigmask(SIG_BLOCK, &precise_set, NULL);
        SIGEV_SIGNAL_INIT(&ev, SIGRTMIN);
        if (timer_create(CLOCK_MONOTONIC, &ev, &precise_timer) != 0) {
            perror("timer_create");
            return 1;
        }
        struct itimerspec tol = { .it_value = { .tv_sec = 0, .tv_nsec = 1 } };
        if (timer_settime(precise_timer, TIMER_TOLERANCE, &tol, NULL) != 0) {
            perror("timer_settime(TIMER_TOLERANCE) (needs root / PROCMGR_AID_HIGH_RESOLUTION_TIMER)");
            return 1;
        }
    }
#else
    if (cfg.precise)
        fprintf(stderr, "warning: -x is QNX-only, ignored\n");
#endif

    int64_t deadline = now_ns() + period_ns;
    for (int64_t i = 0; i < iterations && !stop_requested; i++) {
        struct timespec ts = ns_to_ts(deadline);
#ifdef __QNX__
        if (cfg.precise) {
            struct itimerspec its = { .it_value = ts };
            if (timer_settime(precise_timer, TIMER_ABSTIME, &its, NULL) != 0) {
                perror("timer_settime");
                return 1;
            }
            while (sigwaitinfo(&precise_set, NULL) == -1 && errno == EINTR && !stop_requested)
                ;
        } else
#endif
        {
            int rc;
            while ((rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL)) == EINTR && !stop_requested)
                ;
            if (rc != 0 && rc != EINTR) {
                fprintf(stderr, "error: clock_nanosleep: %s\n", strerror(rc));
                return 1;
            }
        }
        int64_t lat = now_ns() - deadline;
        if (lat < 0)
            lat = 0;

        if (lat < min_ns) min_ns = lat;
        if (lat > max_ns) max_ns = lat;
        sum_ns += lat;
        count++;
        int64_t bucket = lat / 1000;
        if (bucket < HIST_BUCKETS)
            hist[bucket]++;
        else
            overflow++;

        busy_work(cfg.work_us);

        deadline += period_ns;
        if (now_ns() > deadline) { /* missed the next deadline entirely */
            overruns++;
            while (deadline < now_ns())
                deadline += period_ns;
        }
    }

    if (count == 0) {
        fprintf(stderr, "no samples\n");
        return 1;
    }

    /* Percentiles from the histogram (1 us resolution). */
    const double pct[] = { 50.0, 99.0, 99.9, 99.99 };
    long pct_us[4] = { -1, -1, -1, -1 };
    uint64_t cum = 0;
    for (int b = 0; b < HIST_BUCKETS; b++) {
        cum += hist[b];
        for (int k = 0; k < 4; k++)
            if (pct_us[k] < 0 && (double)cum >= pct[k] / 100.0 * (double)count)
                pct_us[k] = b;
    }

    /*
     * Jitter = latency above the run's minimum. Without -x, QNX lateness includes a
     * constant tick-phase offset; jitter stays comparable either way.
     */
    const long min_us_floor = (long)(min_ns / 1000);
    printf("# period_us=%ld duration_s=%ld prio=%d cpu=%d work_us=%ld precise=%d\n", cfg.period_us,
           cfg.duration_s, cfg.priority, cfg.cpu, cfg.work_us, cfg.precise);
    printf("os,samples,min_us,avg_us,p50_us,p99_us,p999_us,p9999_us,max_us,overflow,overruns,"
           "jit_p999_us,jit_p9999_us,jit_max_us\n");
    printf("%s,%" PRId64 ",%.3f,%.3f,%ld,%ld,%ld,%ld,%.3f,%" PRId64 ",%" PRId64 ",%ld,%ld,%.3f\n", OS_NAME, count,
           min_ns / 1000.0, (double)sum_ns / count / 1000.0, pct_us[0], pct_us[1], pct_us[2], pct_us[3],
           max_ns / 1000.0, overflow, overruns, pct_us[2] - min_us_floor, pct_us[3] - min_us_floor,
           (max_ns - min_ns) / 1000.0);

    if (cfg.hist_path) {
        FILE *f = fopen(cfg.hist_path, "w");
        if (!f) {
            perror(cfg.hist_path);
        } else {
            fprintf(f, "latency_us,count\n");
            for (int b = 0; b < HIST_BUCKETS; b++)
                if (hist[b])
                    fprintf(f, "%d,%" PRIu64 "\n", b, hist[b]);
            if (overflow)
                fprintf(f, ">=%d,%" PRId64 "\n", HIST_BUCKETS, overflow);
            fclose(f);
        }
    }

    free(hist);
    return 0;
}
