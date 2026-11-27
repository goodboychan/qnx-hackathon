# Why `memload` copies slower on QNX (2026-11-25)

`memload` reached about 1.35 GB/s per core on Linux but 0.63 GB/s on QNX with three copies running. `membench` (same source on both OSes) narrows it down. All numbers at a measured 1.5 GHz on both OSes (`cpufreq`, dependent-add loop), single run each, GB/s of data copied/read/written.

| Size | Kernel | Linux 1 core | QNX 1 core | QNX 1 core, `LIBC_STRINGS=aarch64_neon` | Linux 3 cores (per core) | QNX 3 cores (per core) |
| --- | --- | --- | --- | --- | --- | --- |
| 32K | memcpy | 23.27 | 23.59 | 23.46 | 22.83 | 22.74 |
| 32K | neon copy | 23.82 | 23.61 | 23.63 | 23.84 | 23.43 |
| 32K | read | 18.22 | 17.85 | 17.87 | 18.21 | 17.85 |
| 32K | write | 23.98 | 23.92 | 23.92 | 23.98 | 23.91 |
| 32K | memset | 23.96 | **2.99** | 23.85 | 23.94 | **2.98** |
| 64M | memcpy | 5.56 | **3.39** | 3.31 | 1.37 | **0.64** |
| 64M | neon copy | 5.56 | **3.50** | 3.42 | 1.42 | **0.66** |
| 64M | read | 10.32 | 10.27 | 10.28 | 2.95 | 2.09 |
| 64M | write | 7.38 | **5.50** | 5.51 | 3.01 | **1.48** |
| 64M | memset | 7.48 | 2.99 | 5.52 | 3.33 | 1.71 |

Full tables (incl. 256K and 1M): `linux_1core.csv`, `qnx_1core.csv`, `qnx_1core_libc_neon.csv`, `linux_3core_cpu0.csv`, `qnx_3core_cpu0.csv`.

## Findings

1. **CPU and caches are identical.** In L1/L2 every kernel runs at the same speed on both OSes, so clock, compiler output and the libc `memcpy` are not the cause. (QNX libc has no NEON `memcpy`, only `__generic_memcpy` with 64-bit `ldp`/`stp`, but it matches the hand-written NEON loop.)
2. **DRAM writes are slower on QNX.** Reads from DRAM match (10.3 GB/s single core), but writes reach 5.5 vs 7.4 GB/s, and with three cores writing, QNX gets half of Linux's write bandwidth. `memload` is copy-bound, so it inherits this. The cause is below the C library. Follow-up in [`2026-11-27-memwrite`](../2026-11-27-memwrite/): memory type, page layout, write streaming, physical region and firmware turbo are ruled out; QNX's always-on display scan-out accounts for about 0.5 GB/s; the rest is unexplained.
3. **QNX's default `memset` is slow: 3 GB/s even in L1**, 8x slower than Linux. The NEON version exists in the same libc and is selected with `LIBC_STRINGS=aarch64_neon` (23.9 GB/s in L1). The default picks the generic one.
4. **The QNX CPU clock is not fixed by QNX.** QNX has no cpufreq driver; the firmware runs the cores at 2.4 GHz for the first 60 s after boot (`initial_turbo`), then at 1.5 GHz. A run started right after boot measured everything 1.6x faster. Wait at least a minute after boot before measuring, or set `initial_turbo=0` and `arm_freq=1500` in the QNX SD card's `config.txt`.

## Consequence for the latency comparison

The latency runs were all taken long after boot, so the clock was 1.5 GHz on both OSes. But the same `memload` puts about half as much write traffic on the memory bus under QNX, so the loaded comparison in `2026-11-25-1500mhz` is easier on QNX. Next step: rate-limit `memload` to the same bandwidth on both OSes (for example 600 MB/s per core, which QNX reaches) and re-run Linux.
