/*
 * kernload: kernel-heavy background load, same source on QNX and Linux.
 *
 *   kernload pipe [-r round_trips_per_s] [-d seconds] [-c cpuA,cpuB]
 *       Two processes bounce a 1-byte message over a pair of pipes. Every round
 *       trip is two writes, two reads and two context switches. On QNX each pipe
 *       operation is a message to the pipe resource manager; on Linux it stays in
 *       the kernel. The rate cap (spin-wait between round trips) keeps the amount of
 *       work equal on both OSes. -c pins the two ends to two CPUs (cross-CPU wake-ups).
 *
 *   kernload udp [-p port] [-d seconds]
 *       Receive UDP datagrams (sent by tools/udpblast from another machine) and
 *       report the rate. The network driver, interrupts and the IP stack do the work.
 *
 * Pin the whole process with `taskset -c N` / `on -C N` if -c is not used.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/neutrino.h>
#endif

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void pin(int cpu)
{
    if (cpu < 0)
        return;
#ifdef __QNX__
    ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << cpu));
#else
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    sched_setaffinity(0, sizeof set, &set);
#endif
}

static int run_pipe(double rate, double seconds, int cpu_a, int cpu_b)
{
    int ping[2], pong[2];
    if (pipe(ping) || pipe(pong)) {
        perror("pipe");
        return 1;
    }
    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        return 1;
    }
    char c = 'x';
    if (child == 0) { /* echo side */
        pin(cpu_b);
        close(ping[1]);
        close(pong[0]);
        while (read(ping[0], &c, 1) == 1)
            if (write(pong[1], &c, 1) != 1)
                break;
        _exit(0);
    }
    pin(cpu_a);
    close(ping[0]);
    close(pong[1]);
    const double start = now_s(), end = start + seconds;
    uint64_t trips = 0;
    double now = start;
    while (now < end) {
        if (write(ping[1], &c, 1) != 1 || read(pong[0], &c, 1) != 1) {
            perror("pipe io");
            break;
        }
        trips++;
        now = now_s();
        if (rate > 0) {
            const double due = start + trips / rate;
            while (now < due && now < end)
                now = now_s();
        }
    }
    close(ping[1]);
    waitpid(child, NULL, 0);
    printf("kernload pipe: %.0f round trips/s over %.1f s%s\n", trips / (now - start), now - start,
           rate > 0 ? " (capped)" : "");
    return 0;
}

static int run_udp(int port, double seconds)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        perror("socket");
        return 1;
    }
    int rcvbuf = 4 << 20;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof rcvbuf);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
        perror("bind");
        return 1;
    }
    struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char buf[2048];
    const double start = now_s(), end = start + seconds;
    double first = 0, last = 0;
    uint64_t pkts = 0, bytes = 0;
    while (now_s() < end) {
        ssize_t n = recv(s, buf, sizeof buf, 0);
        if (n > 0) {
            if (!pkts)
                first = now_s();
            last = now_s();
            pkts++;
            bytes += (uint64_t)n;
        }
    }
    double span = last > first ? last - first : 1;
    printf("kernload udp: %llu packets, %.0f packets/s, %.2f MB/s while receiving (%.1f s)\n",
           (unsigned long long)pkts, pkts / span, bytes / span / 1e6, span);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || (strcmp(argv[1], "pipe") && strcmp(argv[1], "udp"))) {
        fprintf(stderr, "usage: %s pipe [-r trips/s] [-d s] [-c cpuA,cpuB] | udp [-p port] [-d s]\n", argv[0]);
        return 2;
    }
    const char *mode = argv[1];
    double rate = 0, seconds = 60;
    int port = 5005, cpu_a = -1, cpu_b = -1, opt;
    optind = 2;
    while ((opt = getopt(argc, argv, "r:d:p:c:")) != -1) {
        switch (opt) {
        case 'r': rate = atof(optarg); break;
        case 'd': seconds = atof(optarg); break;
        case 'p': port = atoi(optarg); break;
        case 'c': sscanf(optarg, "%d,%d", &cpu_a, &cpu_b); break;
        default: return 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    return strcmp(mode, "pipe") == 0 ? run_pipe(rate, seconds, cpu_a, cpu_b) : run_udp(port, seconds);
}
