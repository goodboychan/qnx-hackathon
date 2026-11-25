/*
 * memload: memory-bandwidth background load that behaves the same on QNX and Linux.
 *
 * It copies between two large buffers in user space with no system calls in the
 * loop, so the load on the caches and the memory bus is identical on both OSes.
 * (dd to /dev/null is not: on QNX every write is a message to a resource manager.)
 * Pin one instance per CPU with the OS tool: `taskset -c N` (Linux) or `on -C N` (QNX).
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

int main(int argc, char **argv)
{
    long mb = 64, seconds = 60;
    int opt;
    while ((opt = getopt(argc, argv, "m:d:h")) != -1) {
        switch (opt) {
        case 'm': mb = atol(optarg); break;
        case 'd': seconds = atol(optarg); break;
        default:
            fprintf(stderr, "usage: %s [-m buffer_MB (default 64)] [-d seconds (default 60)]\n", argv[0]);
            return 2;
        }
    }
    size_t half = (size_t)mb * 1024 * 1024 / 2;
    char *a = malloc(half), *b = malloc(half);
    if (!a || !b) {
        perror("malloc");
        return 1;
    }
    memset(a, 1, half);
    memset(b, 2, half);

    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    uint64_t bytes = 0;
    do {
        memcpy(b, a, half);
        memcpy(a, b, half);
        bytes += 2 * half;
        clock_gettime(CLOCK_MONOTONIC, &now);
    } while (now.tv_sec - start.tv_sec < seconds);

    double secs = (double)(now.tv_sec - start.tv_sec) + (now.tv_nsec - start.tv_nsec) / 1e9;
    printf("memload: %.1f MB/s over %.1f s\n", bytes / secs / 1e6, secs);
    return a[0] == 42; /* keep the buffers live */
}
