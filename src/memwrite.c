/*
 * memwrite: why DRAM writes are slower on QNX than on Linux on the same Pi 5.
 *
 *   memwrite [-m MB per thread (64)] [-t threads (1)] [-d seconds per kernel (2)] [-a ALLOC]
 *
 * Each thread is pinned to CPU i (0, 1, ...), owns one buffer, and all threads run each
 * kernel at the same time (a barrier between kernels). Kernels, 64 bytes per step:
 *   str     - ordinary 128-bit stores (STP q)
 *   stnp    - non-temporal stores (STNP q): a hint not to allocate the line in the cache
 *   zva     - DC ZVA: zero a whole cache line without reading it first
 *   copy    - LDP q + STP q (like memcpy)
 *   copynt  - LDP q + STNP q
 * An ordinary store to a line that is not in the cache normally reads the line from DRAM
 * first (write-allocate), so the bus carries the data twice. Cortex-A76 cores detect long
 * runs of full-line writes and stop doing that (write streaming); STNP and DC ZVA avoid the
 * read by construction. If str is slow but stnp/zva are fast, the read-for-write is the
 * difference.
 *
 * ALLOC is where the buffers come from:
 *   heap        aligned_alloc(), the default on both OSes
 *   phys        (QNX) physically contiguous memory, mmap(MAP_PHYS|MAP_ANON)
 *   ATTR-SH     (QNX) anonymous shared memory whose mapping has the given memory type and
 *               shareability, set with shm_ctl_special(): ATTR is wbwa (write-back,
 *               write-allocate: MAIR 0xff, what Linux uses for normal memory), wbnwa
 *               (write-back, no write-allocate: 0xee), wt (write-through: 0xaa) or nc
 *               (non-cacheable: 0x44); SH is ish (inner), osh (outer) or nsh (non-shareable)
 *   tymem:NAME  (QNX) physically contiguous memory from one typed-memory region, e.g.
 *               tymem:/memory/ram/sysram (above 4 GB) or
 *               tymem:/memory/below4G/ram/below1G/sysram (`pidin syspage=asinfo` lists them)
 * On QNX the program also reports how many physically contiguous pieces each buffer is
 * made of and the physical address range it covers.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <arm_neon.h>
#if defined(__QNX__)
#include <aarch64/mmu.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#endif
#if !defined(__aarch64__)
#error "memwrite uses AArch64 instructions"
#endif

enum { K_STR, K_STNP, K_ZVA, K_COPY, K_COPYNT, K_COUNT };
static const char *kname[K_COUNT] = { "str", "stnp", "zva", "copy", "copynt" };

static size_t buf_bytes = 64u << 20;
static double secs = 2.0;
static const char *alloc_mode = "heap";
static int nthreads = 1;
static size_t zva_block;
static pthread_barrier_t bar;
static double result[64][K_COUNT];

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void k_str(uint8_t *d, size_t n)
{
    uint8x16_t v = vdupq_n_u8(0x5a);
    for (size_t i = 0; i < n; i += 64)
        __asm__ volatile("stp %q1, %q1, [%0]\n\tstp %q1, %q1, [%0, #32]" ::"r"(d + i), "w"(v) : "memory");
}

static void k_stnp(uint8_t *d, size_t n)
{
    uint8x16_t v = vdupq_n_u8(0x5a);
    for (size_t i = 0; i < n; i += 64)
        __asm__ volatile("stnp %q1, %q1, [%0]\n\tstnp %q1, %q1, [%0, #32]" ::"r"(d + i), "w"(v) : "memory");
}

static void k_zva(uint8_t *d, size_t n)
{
    for (size_t i = 0; i < n; i += zva_block)
        __asm__ volatile("dc zva, %0" ::"r"(d + i) : "memory");
}

static void k_copy(uint8_t *d, const uint8_t *s, size_t n)
{
    for (size_t i = 0; i < n; i += 64)
        __asm__ volatile("ldp q0, q1, [%1]\n\tldp q2, q3, [%1, #32]\n\t"
                         "stp q0, q1, [%0]\n\tstp q2, q3, [%0, #32]" ::"r"(d + i), "r"(s + i)
                         : "memory", "v0", "v1", "v2", "v3");
}

static void k_copynt(uint8_t *d, const uint8_t *s, size_t n)
{
    for (size_t i = 0; i < n; i += 64)
        __asm__ volatile("ldp q0, q1, [%1]\n\tldp q2, q3, [%1, #32]\n\t"
                         "stnp q0, q1, [%0]\n\tstnp q2, q3, [%0, #32]" ::"r"(d + i), "r"(s + i)
                         : "memory", "v0", "v1", "v2", "v3");
}

#if defined(__QNX__)
/* "wbwa-ish" and friends -> shm_ctl_special() flags, 0 if the name is not one of them */
static unsigned shm_special(const char *mode)
{
    static const struct { const char *name; unsigned bits; } attrs[] = {
        { "wbwa", AARCH64_PTE_WBWA }, { "wbnwa", AARCH64_PTE_WBnWA },
        { "wt", AARCH64_PTE_WTnWA }, { "nc", AARCH64_PTE_NC },
    }, shs[] = { { "ish", AARCH64_PTE_ISH }, { "osh", AARCH64_PTE_OSH }, { "nsh", AARCH64_PTE_NSH } };
    for (size_t a = 0; a < sizeof attrs / sizeof attrs[0]; a++)
        for (size_t h = 0; h < sizeof shs / sizeof shs[0]; h++) {
            char name[16];
            snprintf(name, sizeof name, "%s-%s", attrs[a].name, shs[h].name);
            if (strcmp(mode, name) == 0)
                return AARCH64_SHMCTL | attrs[a].bits | shs[h].bits;
        }
    return 0;
}
#endif

static uint8_t *alloc_buf(size_t n)
{
    void *p;
#if defined(__QNX__)
    if (strcmp(alloc_mode, "phys") == 0) {
        p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PHYS | MAP_ANON | MAP_PRIVATE, NOFD, 0);
        if (p == MAP_FAILED) {
            perror("mmap MAP_PHYS|MAP_ANON");
            exit(1);
        }
        return p;
    }
    if (strncmp(alloc_mode, "tymem:", 6) == 0) {
        int fd = posix_typed_mem_open(alloc_mode + 6, O_RDWR, POSIX_TYPED_MEM_ALLOCATE_CONTIG);
        if (fd == -1) {
            perror(alloc_mode);
            exit(1);
        }
        p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (p == MAP_FAILED) {
            perror("mmap typed memory");
            exit(1);
        }
        return p;
    }
    unsigned special = shm_special(alloc_mode);
    if (special) {
        int fd = shm_open(SHM_ANON, O_RDWR | O_CREAT, 0600);
        if (fd == -1 || shm_ctl_special(fd, SHMCTL_ANON, 0, n, special) == -1) {
            perror("shm_open/shm_ctl_special");
            exit(1);
        }
        p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (p == MAP_FAILED) {
            perror("mmap shm");
            exit(1);
        }
        return p;
    }
#endif
    if (strcmp(alloc_mode, "heap") != 0) {
        fprintf(stderr, "unknown or unsupported -a %s\n", alloc_mode);
        exit(2);
    }
    p = aligned_alloc(4096, n);
    if (!p) {
        perror("aligned_alloc");
        exit(1);
    }
    return p;
}

/* How many physically contiguous pieces back [p, p+n), and the largest one. */
static void describe_phys(int id, const uint8_t *p, size_t n)
{
#if defined(__QNX__)
    size_t done = 0, largest = 0;
    uint64_t lo = UINT64_MAX, hi = 0;
    int pieces = 0;
    while (done < n) {
        off64_t off;
        size_t contig;
        if (mem_offset64(p + done, NOFD, n - done, &off, &contig) != 0) {
            if (id == 0)
                perror("mem_offset64 (run as root to see physical layout)");
            return;
        }
        if (contig > n - done)
            contig = n - done;
        if (contig > largest)
            largest = contig;
        if ((uint64_t)off < lo)
            lo = (uint64_t)off;
        if ((uint64_t)off + contig > hi)
            hi = (uint64_t)off + contig;
        pieces++;
        done += contig;
    }
    printf("# thread %d buffer: %d physically contiguous pieces, largest %zu KB, physical %#llx-%#llx\n", id, pieces,
           largest >> 10, (unsigned long long)lo, (unsigned long long)hi);
#else
    (void)id, (void)p, (void)n;
#endif
}

static void pin(int cpu)
{
#if defined(__QNX__)
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << cpu)) == -1)
        perror("ThreadCtl RUNMASK");
#else
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof set, &set) != 0)
        perror("pthread_setaffinity_np");
#endif
}

static void *worker(void *arg)
{
    int id = (int)(intptr_t)arg;
    pin(id);
    size_t half = buf_bytes / 2; /* copies go from the first half to the second */
    uint8_t *buf = alloc_buf(buf_bytes);
    memset(buf, 1, buf_bytes); /* fault every page in before timing */
    describe_phys(id, buf, buf_bytes);

    for (int k = 0; k < K_COUNT; k++) {
        pthread_barrier_wait(&bar);
        double t0 = now_s(), t;
        size_t bytes = 0;
        do {
            switch (k) {
            case K_STR: k_str(buf, buf_bytes); bytes += buf_bytes; break;
            case K_STNP: k_stnp(buf, buf_bytes); bytes += buf_bytes; break;
            case K_ZVA: k_zva(buf, buf_bytes); bytes += buf_bytes; break;
            case K_COPY: k_copy(buf + half, buf, half); bytes += half; break;
            case K_COPYNT: k_copynt(buf + half, buf, half); bytes += half; break;
            }
            t = now_s();
        } while (t - t0 < secs);
        result[id][k] = bytes / (t - t0) / 1e9;
    }
    pthread_barrier_wait(&bar);
    return NULL;
}

int main(int argc, char **argv)
{
    int c;
    while ((c = getopt(argc, argv, "m:t:d:a:")) != -1) {
        switch (c) {
        case 'm': buf_bytes = (size_t)atoi(optarg) << 20; break;
        case 't': nthreads = atoi(optarg); break;
        case 'd': secs = atof(optarg); break;
        case 'a': alloc_mode = optarg; break;
        default:
            fprintf(stderr, "usage: %s [-m MB per thread] [-t threads] [-d seconds per kernel] [-a ALLOC]\n",
                    argv[0]);
            return 2;
        }
    }
    if (nthreads < 1 || nthreads > 64 || buf_bytes < (1u << 20))
        return 2;
    uint64_t dczid;
    __asm__ volatile("mrs %0, dczid_el0" : "=r"(dczid));
    zva_block = (size_t)4 << (dczid & 0xf);
    if (dczid & 0x10) {
        fprintf(stderr, "DC ZVA is prohibited here (DCZID_EL0 = %#llx)\n", (unsigned long long)dczid);
        return 1;
    }
    printf("# memwrite: %d thread(s), %zu MB each, -a %s, %.1f s per kernel, DC ZVA block %zu B, page %ld B\n",
           nthreads, buf_bytes >> 20, alloc_mode, secs, zva_block,
           sysconf(_SC_PAGESIZE));

    pthread_barrier_init(&bar, NULL, nthreads);
    pthread_t th[64];
    for (int i = 0; i < nthreads; i++)
        pthread_create(&th[i], NULL, worker, (void *)(intptr_t)i);
    for (int i = 0; i < nthreads; i++)
        pthread_join(th[i], NULL);

    printf("kernel,GB/s per thread,GB/s total\n");
    for (int k = 0; k < K_COUNT; k++) {
        double sum = 0;
        for (int i = 0; i < nthreads; i++)
            sum += result[i][k];
        printf("%s,%.2f,%.2f\n", kname[k], sum / nthreads, sum);
    }
    return 0;
}
