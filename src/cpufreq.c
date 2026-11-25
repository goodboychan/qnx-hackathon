/*
 * cpufreq: estimate the real CPU clock from a chain of dependent 1-cycle adds.
 * On Cortex-A76 an integer add has 1-cycle latency, so a dependent chain retires
 * one add per cycle: adds per second ~= core clock. Works the same on QNX and Linux
 * (the QNX syspage cpu_freq only reports what startup read from the firmware at boot).
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdio.h>
#include <time.h>

int main(void)
{
    const uint64_t iters = 200000000ULL; /* x 10 adds per iteration */
    for (int run = 0; run < 3; run++) {
        struct timespec t0, t1;
        uint64_t x = 0;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (uint64_t i = 0; i < iters; i++) {
#if defined(__aarch64__)
            __asm__ volatile(
                "add %0, %0, #1\n\tadd %0, %0, #1\n\tadd %0, %0, #1\n\tadd %0, %0, #1\n\tadd %0, %0, #1\n\t"
                "add %0, %0, #1\n\tadd %0, %0, #1\n\tadd %0, %0, #1\n\tadd %0, %0, #1\n\tadd %0, %0, #1"
                : "+r"(x));
#else
            __asm__ volatile("add $10, %0" : "+r"(x));
#endif
        }
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double s = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
        printf("run %d: %.0f MHz (approx, dependent-add rate)\n", run, iters * 10.0 / s / 1e6);
    }
    return 0;
}
