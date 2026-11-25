/*
 * memload: memory-bandwidth background load that behaves the same on QNX and Linux.
 *
 * It copies between two large buffers in user space with no system calls in the
 * loop, so the load on the caches and the memory bus is identical on both OSes.
 * (dd to /dev/null is not: on QNX every write is a message to a resource manager.)
 * Pin one instance per CPU with the OS tool: `taskset -c N` (Linux) or `on -C N` (QNX).
 *
 * With -r, the copy rate is capped at the given MB/s by spinning (not sleeping)
 * between 1 MB chunks. The core stays 100% busy, and the memory-bus traffic is the
 * same on both OSes even though unthrottled copies run at different speeds
 * (DRAM writes are slower on QNX, see results/2026-11-25-membench).
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHUNK (1u << 20)

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    long mb = 64, seconds = 60;
    double rate_mbps = 0; /* 0 = unthrottled */
    int opt;
    while ((opt = getopt(argc, argv, "m:d:r:h")) != -1) {
        switch (opt) {
        case 'm': mb = atol(optarg); break;
        case 'd': seconds = atol(optarg); break;
        case 'r': rate_mbps = atof(optarg); break;
        default:
            fprintf(stderr,
                    "usage: %s [-m buffer_MB (default 64)] [-d seconds (default 60)] [-r MB/s cap (default none)]\n",
                    argv[0]);
            return 2;
        }
    }
    size_t half = (size_t)mb * 1024 * 1024 / 2;
    half -= half % CHUNK;
    char *a = malloc(half), *b = malloc(half);
    if (!a || !b || half == 0) {
        perror("malloc");
        return 1;
    }
    memset(a, 1, half);
    memset(b, 2, half);

    const double start = now_s(), end = start + seconds;
    uint64_t bytes = 0;
    size_t off = 0;
    int dir = 0;
    double now = start;
    while (now < end) {
        if (dir == 0)
            memcpy(b + off, a + off, CHUNK);
        else
            memcpy(a + off, b + off, CHUNK);
        bytes += CHUNK;
        off += CHUNK;
        if (off >= half) {
            off = 0;
            dir ^= 1;
        }
        now = now_s();
        if (rate_mbps > 0) {
            const double due = start + bytes / (rate_mbps * 1e6);
            while (now < due && now < end)
                now = now_s(); /* spin: keep the core busy, no scheduler or timer involvement */
        }
    }

    const double secs = now - start;
    printf("memload: %.1f MB/s over %.1f s%s\n", bytes / secs / 1e6, secs, rate_mbps > 0 ? " (capped)" : "");
    return a[0] == 42; /* keep the buffers live */
}
