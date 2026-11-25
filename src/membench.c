/*
 * membench: memory bandwidth by working-set size and access kernel, same source on
 * QNX and Linux. Used to explain why memload copies at different speeds on the two OSes.
 *
 * Kernels:
 *   memcpy  - the C library memcpy()
 *   neon    - hand-written copy, 64 bytes per iteration with 128-bit NEON loads/stores
 *   read    - read-only sum (4 independent 64-bit accumulators)
 *   write   - store-only loop (128-bit NEON stores)
 *   memset  - the C library memset()
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void copy_neon(void *dst, const void *src, size_t n)
{
#if defined(__aarch64__)
    const uint8_t *s = src;
    uint8_t *d = dst;
    for (size_t i = 0; i + 64 <= n; i += 64) {
        uint8x16_t a = vld1q_u8(s + i), b = vld1q_u8(s + i + 16);
        uint8x16_t c = vld1q_u8(s + i + 32), e = vld1q_u8(s + i + 48);
        vst1q_u8(d + i, a);
        vst1q_u8(d + i + 16, b);
        vst1q_u8(d + i + 32, c);
        vst1q_u8(d + i + 48, e);
    }
#else
    memcpy(dst, src, n);
#endif
}

static uint64_t read_sum(const void *src, size_t n)
{
    const uint64_t *p = src;
    uint64_t a = 0, b = 0, c = 0, e = 0;
    for (size_t i = 0; i + 4 <= n / 8; i += 4) {
        a += p[i];
        b += p[i + 1];
        c += p[i + 2];
        e += p[i + 3];
    }
    return a + b + c + e;
}

static void write_neon(void *dst, size_t n)
{
#if defined(__aarch64__)
    uint8_t *d = dst;
    uint8x16_t v = vdupq_n_u8(0x5a);
    for (size_t i = 0; i + 64 <= n; i += 64) {
        vst1q_u8(d + i, v);
        vst1q_u8(d + i + 16, v);
        vst1q_u8(d + i + 32, v);
        vst1q_u8(d + i + 48, v);
    }
#else
    memset(dst, 0x5a, n);
#endif
}

int main(int argc, char **argv)
{
    const size_t sizes[] = { 32u << 10, 256u << 10, 1u << 20, 64u << 20 };
    const char *names[] = { "32K", "256K", "1M", "64M" };
    double min_bytes = argc > 1 ? atof(argv[1]) * 1e9 : 4e9; /* bytes moved per measurement */
    volatile uint64_t sink = 0;

    char *a = aligned_alloc(4096, 64u << 20), *b = aligned_alloc(4096, 64u << 20);
    if (!a || !b) {
        perror("alloc");
        return 1;
    }
    memset(a, 1, 64u << 20);
    memset(b, 2, 64u << 20);

    printf("size,kernel,GB_per_s\n");
    for (unsigned si = 0; si < sizeof sizes / sizeof sizes[0]; si++) {
        size_t n = sizes[si];
        long reps = (long)(min_bytes / n);
        if (reps < 3)
            reps = 3;
        const char *kernels[] = { "memcpy", "neon", "read", "write", "memset" };
        for (int k = 0; k < 5; k++) {
            double t0 = now_s();
            for (long r = 0; r < reps; r++) {
                switch (k) {
                case 0: memcpy(b, a, n); break;
                case 1: copy_neon(b, a, n); break;
                case 2: sink += read_sum(a, n); break;
                case 3: write_neon(b, n); break;
                case 4: memset(b, (int)r, n); break;
                }
            }
            double dt = now_s() - t0;
            /* copies move n bytes read + n bytes written; report the copied size per second */
            printf("%s,%s,%.2f\n", names[si], kernels[k], n * (double)reps / dt / 1e9);
            fflush(stdout);
        }
    }
    return (int)(sink & 1) & 0;
}
