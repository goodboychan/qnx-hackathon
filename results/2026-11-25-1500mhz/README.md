# QNX 8.0 vs Linux at a fixed 1.5 GHz (2026-11-25)

> **Superseded by [`2026-11-25-capped`](../2026-11-25-capped/).** Uncapped `memload` put about half as much memory traffic on QNX as on Linux, and Linux booted from NVMe with the M.2 HAT attached.

All three OS conditions on the same Raspberry Pi 5 with the same clock, load and command. **Still preliminary**: 30 s runs (30 000 samples), one run per condition, no active cooler (SoC stayed at or below 62 °C, `get_throttled` 0x0).

![Tail latency of a 1 ms SCHED_FIFO loop: Linux stock, Linux PREEMPT_RT, QNX 8.0](tail-latency.svg)

With the other three cores copying memory, the worst wake-up is 144 µs on stock Linux, 81 µs on PREEMPT_RT and 60 µs on QNX. PREEMPT_RT has the lowest median under load, QNX the shortest tail. Idle, QNX stays under 5 µs while both Linux kernels reach 22 to 48 µs.

| OS | Load | min µs | avg µs | p99 µs | p99.9 µs | p99.99 µs | max µs |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Linux 6.18.60 stock | idle | 2.0 | 2.7 | 7 | 15 | 24 | 47.5 |
| Linux 6.18.65 PREEMPT_RT | idle | 2.0 | 2.9 | 8 | 14 | 17 | 21.6 |
| QNX 8.0 | idle | 2.2 | 2.6 | 3 | 3 | 4 | 4.7 |
| Linux 6.18.60 stock | 3 cores memload | 13.2 | 25.3 | 83 | 101 | 114 | 143.6 |
| Linux 6.18.65 PREEMPT_RT | 3 cores memload | 9.5 | 19.2 | 29 | 59 | 76 | 80.6 |
| QNX 8.0 | 3 cores memload | 12.2 | 23.0 | 46 | 52 | 57 | 60.0 |

## Setup

- Raspberry Pi 5 8 GB (rev d04170), 5 V / 4 A supply, bootloader 2026-05-26.
- CPU fixed at 1.5 GHz on both OSes: QNX has no cpufreq driver and stays at the firmware's 1.5 GHz; Linux uses `arm_freq=1500` (checked with `vcgencmd measure_clock arm` under load).
- Linux: Raspberry Pi OS trixie on NVMe (M.2 HAT+ attached). QNX: QSTI 20260902 on microSD (no HAT).
- Loop: `rt_loop -p 1000 -d 30 -P 80 -c 3` (1 ms period, `SCHED_FIFO` 80, CPU 3); QNX adds `-x` (high-resolution timer).
- Load: `memload -m 64` pinned to CPUs 0, 1 and 2 (`taskset -c` / `on -C`).

## Caveats

- **The same load is not equally heavy.** `memload` reached about 1.35 GB/s per core on Linux but about 0.63 GB/s per core on QNX at the same clock. QNX's loop therefore ran under less memory-bus traffic. Why QNX copies slower is not yet known (memcpy implementation, cache or page attributes). Until that is explained, the loaded comparison favours QNX.
- Linux booted from NVMe with the M.2 HAT+ on PCIe; QNX from microSD without it. The next set moves Linux to microSD so the hardware is identical.
- Linux idle runs started about two minutes after boot.
- 30 000 samples are too few for stable p99.99 and max values. Final runs: at least 10 minutes, three repeats, with an active cooler.
